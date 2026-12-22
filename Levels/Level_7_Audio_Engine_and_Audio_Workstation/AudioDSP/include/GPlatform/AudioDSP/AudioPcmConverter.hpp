#pragma once

#include "GPlatform/AudioDSP/AudioPcmFormat.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>

namespace GPlatform::Audio {

enum class AudioPcmNativeSampleType : std::uint8_t {
    Unsigned8, Signed16, Signed24, Signed32, Float32, Float64
};

// Prepared, allocation-free block converter for non-real-time source/device
// boundaries. Resampling uses a 32-tap Blackman-windowed sinc low-pass filter;
// downsampling lowers the cutoff before decimation to suppress aliasing.
class AudioPcmConverter final {
public:
    static constexpr std::size_t FilterHalfWidth = 16;
    static constexpr std::size_t FilterTaps = FilterHalfWidth * 2;

    AudioPcmConverter(AudioPcmFormat source, AudioPcmFormat destination) noexcept
        : m_source(source), m_destination(destination) {
        m_valid = source.IsValid() && destination.IsValid();
        if (!m_valid) return;
        m_sourceChannels = AudioPcmFormat::ChannelCount(source.channelLayout);
        m_destinationChannels = AudioPcmFormat::ChannelCount(destination.channelLayout);
        m_cutoff = 0.94 * (std::min)(1.0,
            static_cast<double>(destination.sampleRate) / source.sampleRate);
        m_valid = m_sourceChannels != 0 && m_destinationChannels != 0 &&
            std::isfinite(m_cutoff) && m_cutoff > 0.0;
    }

    [[nodiscard]] bool IsValid() const noexcept { return m_valid; }
    [[nodiscard]] const AudioPcmFormat& SourceFormat() const noexcept { return m_source; }
    [[nodiscard]] const AudioPcmFormat& DestinationFormat() const noexcept { return m_destination; }

    [[nodiscard]] std::size_t RequiredDestinationFrames(std::size_t sourceFrames) const noexcept {
        if (!m_valid || sourceFrames == 0 ||
            sourceFrames > MaxAudioPcmBufferFrames) return 0;
        const long double exact = static_cast<long double>(sourceFrames) *
            m_destination.sampleRate / m_source.sampleRate;
        if (!std::isfinite(exact) || exact < 1.0L ||
            exact > static_cast<long double>(MaxAudioPcmBufferFrames)) return 0;
        const auto frames = static_cast<std::size_t>(std::ceil(exact));
        std::size_t samples = 0, bytes = 0;
        return TryGetAudioPcmBufferSize(m_destination, frames, samples, bytes) ? frames : 0;
    }

    // Converts a complete contiguous block. Input/output spans are interleaved
    // float32 frames. Output must hold RequiredDestinationFrames(sourceFrames)
    // multiplied by the destination channel count. No allocation or locking.
    [[nodiscard]] bool Convert(std::span<const float> source,
        std::size_t sourceFrames, std::span<float> destination,
        std::size_t& destinationFrames) const noexcept {
        destinationFrames = 0;
        if (!m_valid) return false;
        if (sourceFrames == 0) return true;
        std::size_t sourceSamples = 0, sourceBytes = 0;
        if (!TryGetAudioPcmBufferSize(m_source, sourceFrames, sourceSamples, sourceBytes) ||
            sourceSamples > source.size()) return false;
        const std::size_t outputFrames = RequiredDestinationFrames(sourceFrames);
        std::size_t destinationSamples = 0, destinationBytes = 0;
        if (outputFrames == 0 ||
            !TryGetAudioPcmBufferSize(m_destination, outputFrames,
                destinationSamples, destinationBytes) ||
            destinationSamples > destination.size()) return false;

        for (std::size_t outFrame = 0; outFrame < outputFrames; ++outFrame) {
            const double sourcePosition =
                (static_cast<double>(outFrame) + 0.5) * m_source.sampleRate /
                m_destination.sampleRate - 0.5;
            const auto center = static_cast<std::int64_t>(std::floor(sourcePosition));
            for (std::uint32_t outChannel = 0; outChannel < m_destinationChannels; ++outChannel) {
                double mixed = 0.0;
                for (std::uint32_t inChannel = 0; inChannel < m_sourceChannels; ++inChannel) {
                    const double coefficient = ChannelCoefficient(
                        m_source.channelLayout, inChannel,
                        m_destination.channelLayout, outChannel);
                    if (coefficient == 0.0) continue;
                    double filtered = 0.0;
                    double weightSum = 0.0;
                    for (std::int64_t tap = center - static_cast<std::int64_t>(FilterHalfWidth) + 1;
                         tap <= center + static_cast<std::int64_t>(FilterHalfWidth); ++tap) {
                        const auto clamped = static_cast<std::size_t>(
                            (std::clamp)(tap, std::int64_t{0},
                                static_cast<std::int64_t>(sourceFrames - 1)));
                        const double distance = sourcePosition - static_cast<double>(tap);
                        const double normalized = distance / static_cast<double>(FilterHalfWidth);
                        if (std::abs(normalized) >= 1.0) continue;
                        const double window = 0.42 + 0.5 * std::cos(
                            3.14159265358979323846 * normalized) +
                            0.08 * std::cos(2.0 * 3.14159265358979323846 * normalized);
                        const double x = 3.14159265358979323846 * distance * m_cutoff;
                        const double sinc = std::abs(x) < 1.0e-12 ? 1.0 : std::sin(x) / x;
                        const double weight = m_cutoff * sinc * window;
                        filtered += static_cast<double>(
                            source[clamped * m_sourceChannels + inChannel]) * weight;
                        weightSum += weight;
                    }
                    if (std::abs(weightSum) > 1.0e-15) filtered /= weightSum;
                    mixed += filtered * coefficient;
                }
                destination[outFrame * m_destinationChannels + outChannel] =
                    std::isfinite(mixed) ? static_cast<float>(mixed) : 0.0f;
            }
        }
        destinationFrames = outputFrames;
        return true;
    }

    // Explicit native sample conversion helpers. Values are normalized to [-1,1];
    // signed integer minimum is mapped exactly to -1 and positive maximum to +1.
    [[nodiscard]] static float DecodeSample(const void* bytes,
        AudioPcmNativeSampleType type) noexcept {
        if (bytes == nullptr) return 0.0f;
        switch (type) {
        case AudioPcmNativeSampleType::Unsigned8: {
            const auto value = *static_cast<const std::uint8_t*>(bytes);
            return value < 128 ? (static_cast<float>(value) - 128.0f) / 128.0f :
                (static_cast<float>(value) - 128.0f) / 127.0f;
        }
        case AudioPcmNativeSampleType::Signed16:
            { std::int16_t value{}; std::memcpy(&value, bytes, sizeof(value)); return static_cast<float>(value) / 32768.0f; }
        case AudioPcmNativeSampleType::Signed24: {
            const auto* b = static_cast<const std::uint8_t*>(bytes);
            std::int32_t v = static_cast<std::int32_t>(b[0]) |
                (static_cast<std::int32_t>(b[1]) << 8) |
                (static_cast<std::int32_t>(b[2]) << 16);
            if ((v & 0x00800000) != 0) v |= static_cast<std::int32_t>(0xFF000000u);
            return static_cast<float>(v) / 8388608.0f;
        }
        case AudioPcmNativeSampleType::Signed32:
            { std::int32_t value{}; std::memcpy(&value, bytes, sizeof(value)); return static_cast<float>(static_cast<double>(value) / 2147483648.0); }
        case AudioPcmNativeSampleType::Float32: {
            float value{}; std::memcpy(&value, bytes, sizeof(value));
            return std::isfinite(value) ? value : 0.0f;
        }
        case AudioPcmNativeSampleType::Float64: {
            double value{}; std::memcpy(&value, bytes, sizeof(value));
            return std::isfinite(value) ? static_cast<float>(value) : 0.0f;
        }
        }
        return 0.0f;
    }

    static void EncodeSample(float input, void* bytes,
        AudioPcmNativeSampleType type) noexcept {
        if (bytes == nullptr) return;
        const float value = std::isfinite(input) ? (std::clamp)(input, -1.0f, 1.0f) : 0.0f;
        switch (type) {
        case AudioPcmNativeSampleType::Unsigned8:
            *static_cast<std::uint8_t*>(bytes) = static_cast<std::uint8_t>(
                (std::clamp)(static_cast<int>(std::lrint(128.0f + value * (value < 0.0f ? 128.0f : 127.0f))), 0, 255));
            break;
        case AudioPcmNativeSampleType::Signed16:
            { const auto encoded = static_cast<std::int16_t>(
                (std::clamp)(std::lrint(value * (value < 0.0f ? 32768.0f : 32767.0f)), -32768l, 32767l));
              std::memcpy(bytes, &encoded, sizeof(encoded)); }
            break;
        case AudioPcmNativeSampleType::Signed24: {
            const auto v = static_cast<std::int32_t>(
                (std::clamp)(std::llround(static_cast<double>(value) * (value < 0.0f ? 8388608.0 : 8388607.0)),
                    -8388608ll, 8388607ll));
            auto* b = static_cast<std::uint8_t*>(bytes);
            b[0] = static_cast<std::uint8_t>(v & 0xff);
            b[1] = static_cast<std::uint8_t>((v >> 8) & 0xff);
            b[2] = static_cast<std::uint8_t>((v >> 16) & 0xff);
            break;
        }
        case AudioPcmNativeSampleType::Signed32:
            { const auto encoded = static_cast<std::int32_t>(
                (std::clamp)(std::llround(static_cast<double>(value) * (value < 0.0f ? 2147483648.0 : 2147483647.0)),
                    -2147483648ll, 2147483647ll));
              std::memcpy(bytes, &encoded, sizeof(encoded)); }
            break;
        case AudioPcmNativeSampleType::Float32:
            std::memcpy(bytes, &value, sizeof(value));
            break;
        case AudioPcmNativeSampleType::Float64:
            { const double encoded = static_cast<double>(value); std::memcpy(bytes, &encoded, sizeof(encoded)); }
            break;
        }
    }

private:
    [[nodiscard]] static constexpr int Speaker(AudioPcmChannelLayout layout,
        std::uint32_t channel) noexcept {
        // FL=1 FR=2 FC=3 LFE=4 BL=5 BR=6 SL=7 SR=8.
        switch (layout) {
        case AudioPcmChannelLayout::Mono: return channel == 0 ? 3 : 0;
        case AudioPcmChannelLayout::Stereo: return channel == 0 ? 1 : channel == 1 ? 2 : 0;
        case AudioPcmChannelLayout::Quad:
            return channel == 0 ? 1 : channel == 1 ? 2 : channel == 2 ? 5 : channel == 3 ? 6 : 0;
        case AudioPcmChannelLayout::Surround51:
            return channel == 0 ? 1 : channel == 1 ? 2 : channel == 2 ? 3 :
                channel == 3 ? 4 : channel == 4 ? 5 : channel == 5 ? 6 : 0;
        case AudioPcmChannelLayout::Surround71:
            return channel == 0 ? 1 : channel == 1 ? 2 : channel == 2 ? 3 :
                channel == 3 ? 4 : channel == 4 ? 5 : channel == 5 ? 6 :
                channel == 6 ? 7 : channel == 7 ? 8 : 0;
        default: return 0;
        }
    }

    [[nodiscard]] static double ChannelCoefficient(AudioPcmChannelLayout source,
        std::uint32_t sourceChannel, AudioPcmChannelLayout destination,
        std::uint32_t destinationChannel) noexcept {
        const int in = Speaker(source, sourceChannel);
        const int out = Speaker(destination, destinationChannel);
        if (in == 0 || out == 0 || in == 4) return 0.0; // LFE is never folded into full-range channels.
        if (in == out) return 1.0;
        constexpr double minus3dB = 0.7071067811865476;
        if (out == 3) { // Mono/center downmix.
            if (in == 1 || in == 2) return 0.5;
            if (in == 5 || in == 6 || in == 7 || in == 8) return 0.3535533905932738;
        }
        if (out == 1 || out == 2) {
            if (in == 3) return minus3dB;
            if ((out == 1 && (in == 5 || in == 7)) ||
                (out == 2 && (in == 6 || in == 8))) return minus3dB;
        }
        if (in == 3 && (out == 1 || out == 2)) return minus3dB; // Center to stereo.
        return 0.0;
    }

    AudioPcmFormat m_source{};
    AudioPcmFormat m_destination{};
    std::uint32_t m_sourceChannels = 0;
    std::uint32_t m_destinationChannels = 0;
    double m_cutoff = 0.0;
    bool m_valid = false;
};

} // namespace GPlatform::Audio
