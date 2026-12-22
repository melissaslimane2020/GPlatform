#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace GPlatform::Audio {

// Canonical PCM contract shared by the Level 7 engine, capture and device boundaries.
// All engine/DSP/mixer buffers use float32 interleaved PCM at 48 kHz.
inline constexpr std::uint32_t CanonicalAudioPcmSampleRate = 48000;
inline constexpr std::uint32_t MinAudioPcmSampleRate = 8000;
inline constexpr std::uint32_t MaxAudioPcmSampleRate = 192000;
inline constexpr std::uint32_t MaxAudioPcmChannels = 8;

enum class AudioPcmSampleType : std::uint8_t {
    Float32
};

enum class AudioPcmInterleaving : std::uint8_t {
    Interleaved
};

// Channel order is part of the format contract, not inferred from channel count.
// Speaker abbreviations: FL/FR front left/right, FC front center, LFE low-frequency
// effects, BL/BR back left/right, SL/SR side left/right.
enum class AudioPcmChannelLayout : std::uint8_t {
    Unknown = 0,
    Mono,       // FC
    Stereo,     // FL, FR
    Quad,       // FL, FR, BL, BR
    Surround51, // FL, FR, FC, LFE, BL, BR
    Surround71  // FL, FR, FC, LFE, BL, BR, SL, SR
};

[[nodiscard]] constexpr bool IsSupportedAudioPcmSampleRate(std::uint32_t rate) noexcept {
    return rate >= MinAudioPcmSampleRate && rate <= MaxAudioPcmSampleRate;
}

[[nodiscard]] constexpr bool IsSupportedAudioPcmChannelCount(std::uint32_t channels) noexcept {
    return channels >= 1 && channels <= MaxAudioPcmChannels;
}

struct AudioPcmFormat final {
    std::uint32_t sampleRate = CanonicalAudioPcmSampleRate;
    AudioPcmChannelLayout channelLayout = AudioPcmChannelLayout::Stereo;
    AudioPcmSampleType sampleType = AudioPcmSampleType::Float32;
    AudioPcmInterleaving interleaving = AudioPcmInterleaving::Interleaved;

    [[nodiscard]] static constexpr std::uint32_t ChannelCount(
        AudioPcmChannelLayout layout) noexcept {
        switch (layout) {
        case AudioPcmChannelLayout::Mono: return 1;
        case AudioPcmChannelLayout::Stereo: return 2;
        case AudioPcmChannelLayout::Quad: return 4;
        case AudioPcmChannelLayout::Surround51: return 6;
        case AudioPcmChannelLayout::Surround71: return 8;
        case AudioPcmChannelLayout::Unknown: default: return 0;
        }
    }

    [[nodiscard]] static constexpr bool ChannelCountMatches(
        std::uint32_t channels, AudioPcmChannelLayout layout) noexcept {
        return channels == ChannelCount(layout) && channels != 0;
    }

    // Valid transport formats can retain a supported native rate. They must still
    // use the canonical sample representation and a fully specified channel layout.
    [[nodiscard]] constexpr bool IsValid() const noexcept {
        return IsSupportedAudioPcmSampleRate(sampleRate) &&
            ChannelCount(channelLayout) != 0 &&
            sampleType == AudioPcmSampleType::Float32 &&
            interleaving == AudioPcmInterleaving::Interleaved;
    }

    // This predicate is required before data enters the engine's internal mix/DSP path.
    [[nodiscard]] constexpr bool IsCanonical() const noexcept {
        return IsValid() && sampleRate == CanonicalAudioPcmSampleRate;
    }

    [[nodiscard]] static constexpr bool RequiresResampling(std::uint32_t sourceRate) noexcept {
        return IsSupportedAudioPcmSampleRate(sourceRate) &&
            sourceRate != CanonicalAudioPcmSampleRate;
    }
};

// A hard, allocator-independent ceiling protects every PCM allocation boundary.
inline constexpr std::size_t MaxAudioPcmBufferFrames = 1'048'576;
inline constexpr std::size_t MaxAudioPcmBufferBytes = 64u * 1024u * 1024u;

[[nodiscard]] constexpr bool TryGetAudioPcmBufferSize(
    std::uint32_t sampleRate, std::uint32_t channels, std::size_t frameCount,
    std::size_t& sampleCount, std::size_t& byteCount) noexcept {
    sampleCount = 0;
    byteCount = 0;
    if (!IsSupportedAudioPcmSampleRate(sampleRate) ||
        !IsSupportedAudioPcmChannelCount(channels) || frameCount == 0 ||
        frameCount > MaxAudioPcmBufferFrames ||
        frameCount > (std::numeric_limits<std::size_t>::max)() / channels) {
        return false;
    }
    const std::size_t samples = frameCount * channels;
    if (samples > (std::numeric_limits<std::size_t>::max)() / sizeof(float)) return false;
    const std::size_t bytes = samples * sizeof(float);
    if (bytes > MaxAudioPcmBufferBytes) return false;
    sampleCount = samples;
    byteCount = bytes;
    return true;
}

[[nodiscard]] constexpr bool TryGetAudioPcmBufferSize(
    const AudioPcmFormat& format, std::size_t frameCount,
    std::size_t& sampleCount, std::size_t& byteCount) noexcept {
    sampleCount = 0;
    byteCount = 0;
    if (!format.IsValid()) return false;
    return TryGetAudioPcmBufferSize(format.sampleRate,
        AudioPcmFormat::ChannelCount(format.channelLayout), frameCount,
        sampleCount, byteCount);
}

} // namespace GPlatform::Audio
