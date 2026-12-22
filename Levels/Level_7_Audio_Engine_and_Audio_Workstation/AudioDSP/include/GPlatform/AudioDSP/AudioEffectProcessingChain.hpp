#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

#include "GPlatform/AudioDSP/AudioDspChain.hpp"

namespace GPlatform::Audio {

// Fixed-capacity, frame-oriented effect rack. Configure it on a control thread,
// then keep it immutable while ProcessBlock/ProcessFrame is running.
class AudioEffectProcessingChain final {
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "Audio DSP counters must be lock-free");
public:
    static constexpr std::size_t MaxEffects = 8;
    static constexpr std::size_t MaxChannels = 8;
    static constexpr std::size_t MaxLatencyFrames = 8192;
    static constexpr std::size_t DelayCapacity = MaxLatencyFrames + 1;

    enum class Position : std::uint8_t { PreFader, PostFader };

    using ProcessFunction = bool (*)(void* userData, float* channels,
        std::size_t channelCount) noexcept;

    struct EffectConfig {
        ProcessFunction process = nullptr;
        void* userData = nullptr;
        Position position = Position::PostFader;
        bool bypassed = false;
        float dryGain = 0.0f;
        float wetGain = 1.0f;
        std::uint32_t latencyFrames = 0;
        std::uint8_t processingChannels = 0; // zero means the rack channel count
        std::array<float, MaxChannels * MaxChannels> inputMatrix{};
        std::array<float, MaxChannels * MaxChannels> outputMatrix{};

        EffectConfig() noexcept {
            for (std::size_t channel = 0; channel < MaxChannels; ++channel) {
                inputMatrix[channel * MaxChannels + channel] = 1.0f;
                outputMatrix[channel * MaxChannels + channel] = 1.0f;
            }
        }
    };

    struct ProcessingStats {
        std::uint64_t processedFrames = 0;
        std::uint64_t processedBlocks = 0;
        std::uint64_t failedEffectFrames = 0;
        std::uint64_t nonFiniteSamples = 0;
    };

    explicit AudioEffectProcessingChain(std::uint32_t channels = 2) noexcept
        : m_channels(channels) {}

    [[nodiscard]] bool IsValid() const noexcept {
        return m_channels > 0 && m_channels <= MaxChannels;
    }

    [[nodiscard]] std::size_t EffectCount() const noexcept { return m_count; }

    [[nodiscard]] bool GetEffectConfig(std::size_t index, EffectConfig& config) const noexcept {
        if (index >= m_count) return false;
        config = m_slots[index]->config;
        return true;
    }

    [[nodiscard]] bool AddEffect(const EffectConfig& config, std::size_t& index) noexcept {
        if (!IsValid() || m_count == MaxEffects || !Valid(config)) return false;
        try {
            auto slot = std::make_unique<Slot>();
            slot->config = config;
            index = m_count;
            m_slots[m_count++] = std::move(slot);
            return true;
        } catch (...) {
            return false;
        }
    }

    [[nodiscard]] bool SetEffect(std::size_t index, const EffectConfig& config) noexcept {
        if (index >= m_count || !Valid(config)) return false;
        Slot& slot = *m_slots[index];
        slot.config = config;
        slot.delayWritePosition = 0;
        for (auto& frame : slot.dryDelay) frame.fill(0.0f);
        return true;
    }

    [[nodiscard]] bool SetBypassed(std::size_t index, bool bypassed) noexcept {
        if (index >= m_count) return false;
        m_slots[index]->config.bypassed = bypassed;
        return true;
    }

    [[nodiscard]] bool MoveEffect(std::size_t from, std::size_t to) noexcept {
        if (from >= m_count || to >= m_count) return false;
        if (from == to) return true;
        auto moving = std::move(m_slots[from]);
        if (from < to) {
            for (std::size_t i = from; i < to; ++i) m_slots[i] = std::move(m_slots[i + 1]);
        } else {
            for (std::size_t i = from; i > to; --i) m_slots[i] = std::move(m_slots[i - 1]);
        }
        m_slots[to] = std::move(moving);
        return true;
    }

    [[nodiscard]] bool RemoveEffect(std::size_t index) noexcept {
        if (index >= m_count) return false;
        for (std::size_t i = index + 1; i < m_count; ++i)
            m_slots[i - 1] = std::move(m_slots[i]);
        m_slots[--m_count].reset();
        return true;
    }

    [[nodiscard]] std::uint64_t TotalLatencyFrames() const noexcept {
        std::uint64_t total = 0;
        for (std::size_t i = 0; i < m_count; ++i)
            total += m_slots[i]->config.latencyFrames;
        return total;
    }

    [[nodiscard]] ProcessingStats GetProcessingStats() const noexcept {
        return {m_processedFrames.load(std::memory_order_relaxed),
            m_processedBlocks.load(std::memory_order_relaxed),
            m_failedEffectFrames.load(std::memory_order_relaxed),
            m_nonFiniteSamples.load(std::memory_order_relaxed)};
    }

    // Fader gain is applied exactly once between the pre- and post-fader racks.
    // Intermediate samples retain floating-point headroom; clipping belongs to
    // the downstream bus/master output boundary.
    [[nodiscard]] bool ProcessFrame(float* frame, float faderGain = 1.0f) noexcept {
        if (frame == nullptr || !IsValid() || !std::isfinite(faderGain)) return false;
        std::uint64_t invalid = 0;
        for (std::size_t channel = 0; channel < m_channels; ++channel) {
            if (!std::isfinite(frame[channel])) {
                frame[channel] = 0.0f;
                ++invalid;
            }
        }

        ProcessPosition(frame, Position::PreFader, invalid);
        for (std::size_t channel = 0; channel < m_channels; ++channel)
            frame[channel] *= faderGain;
        ProcessPosition(frame, Position::PostFader, invalid);

        for (std::size_t channel = 0; channel < m_channels; ++channel) {
            if (!std::isfinite(frame[channel])) {
                frame[channel] = 0.0f;
                ++invalid;
            }
        }
        m_processedFrames.fetch_add(1, std::memory_order_relaxed);
        m_nonFiniteSamples.fetch_add(invalid, std::memory_order_relaxed);
        return true;
    }

    [[nodiscard]] bool ProcessBlock(float* interleaved, std::size_t frameCount,
        float faderGain = 1.0f) noexcept {
        if (interleaved == nullptr || !IsValid() || !std::isfinite(faderGain)) return false;
        for (std::size_t frame = 0; frame < frameCount; ++frame) {
            if (!ProcessFrame(interleaved + frame * m_channels, faderGain)) return false;
        }
        m_processedBlocks.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

private:
    struct Slot {
        EffectConfig config{};
        std::array<std::array<float, MaxChannels>, DelayCapacity> dryDelay{};
        std::size_t delayWritePosition = 0;
    };

    [[nodiscard]] bool Valid(const EffectConfig& config) const noexcept {
        if (config.process == nullptr ||
            (config.position != Position::PreFader && config.position != Position::PostFader) ||
            !std::isfinite(config.dryGain) || !std::isfinite(config.wetGain) ||
            config.dryGain < 0.0f || config.dryGain > 2.0f ||
            config.wetGain < 0.0f || config.wetGain > 2.0f ||
            config.latencyFrames > MaxLatencyFrames) return false;
        const std::size_t effectChannels = config.processingChannels == 0
            ? m_channels : config.processingChannels;
        if (effectChannels == 0 || effectChannels > MaxChannels) return false;
        for (float value : config.inputMatrix) if (!std::isfinite(value)) return false;
        for (float value : config.outputMatrix) if (!std::isfinite(value)) return false;
        return true;
    }

    void ProcessPosition(float* frame, Position position, std::uint64_t& invalid) noexcept {
        for (std::size_t index = 0; index < m_count; ++index) {
            Slot& slot = *m_slots[index];
            EffectConfig& config = slot.config;
            if (config.position != position) continue;

            std::array<float, MaxChannels> dry{};
            std::array<float, MaxChannels> effectInput{};
            std::array<float, MaxChannels> mappedWet{};
            for (std::size_t channel = 0; channel < m_channels; ++channel) {
                dry[channel] = frame[channel];
                slot.dryDelay[slot.delayWritePosition][channel] = dry[channel];
            }

            const std::size_t effectChannels = config.processingChannels == 0
                ? m_channels : config.processingChannels;
            for (std::size_t output = 0; output < effectChannels; ++output) {
                float value = 0.0f;
                for (std::size_t input = 0; input < m_channels; ++input)
                    value += config.inputMatrix[output * MaxChannels + input] * dry[input];
                effectInput[output] = value;
            }

            bool succeeded = true;
            if (!config.bypassed)
                succeeded = config.process(config.userData, effectInput.data(), effectChannels);

            for (std::size_t channel = 0; channel < m_channels; ++channel) {
                float wet = 0.0f;
                for (std::size_t input = 0; input < effectChannels; ++input)
                    wet += config.outputMatrix[channel * MaxChannels + input] * effectInput[input];
                if (!std::isfinite(wet)) {
                    wet = 0.0f;
                    ++invalid;
                    succeeded = false;
                }
                mappedWet[channel] = wet;
            }

            const std::size_t readPosition = (slot.delayWritePosition + DelayCapacity -
                config.latencyFrames) % DelayCapacity;
            for (std::size_t channel = 0; channel < m_channels; ++channel) {
                const float alignedDry = slot.dryDelay[readPosition][channel];
                if (config.bypassed || !succeeded) {
                    frame[channel] = alignedDry;
                } else {
                    frame[channel] = alignedDry * config.dryGain +
                        mappedWet[channel] * config.wetGain;
                }
            }
            if (!succeeded && !config.bypassed)
                m_failedEffectFrames.fetch_add(1, std::memory_order_relaxed);
            slot.delayWritePosition = (slot.delayWritePosition + 1) % DelayCapacity;
        }
    }

    std::uint32_t m_channels = 2;
    std::array<std::unique_ptr<Slot>, MaxEffects> m_slots{};
    std::size_t m_count = 0;
    std::atomic<std::uint64_t> m_processedFrames{0};
    std::atomic<std::uint64_t> m_processedBlocks{0};
    std::atomic<std::uint64_t> m_failedEffectFrames{0};
    std::atomic<std::uint64_t> m_nonFiniteSamples{0};
};

// Move built-in effects that expose their own wet/dry controls to a fully-wet
// state before putting their chain behind the rack's generic per-slot mix.
[[nodiscard]] inline bool PrepareAudioDspChainForRackMix(AudioDspChain& chain) noexcept {
    if (!chain.IsValid()) return false;
    for (std::size_t index = 0; index < chain.EffectCount(); ++index) {
        AudioDspChain::EffectConfig config;
        if (!chain.GetEffectConfig(index, config)) return false;
        switch (config.type) {
        case AudioDspChain::EffectType::Reverb:
        case AudioDspChain::EffectType::Delay:
        case AudioDspChain::EffectType::RoomReverb:
            config.dry = 0.0f;
            config.wet = 1.0f;
            break;
        case AudioDspChain::EffectType::Saturation:
            config.wet = 1.0f;
            break;
        default:
            break;
        }
        if (!chain.SetEffect(index, config)) return false;
    }
    return true;
}

// Adapter for the existing built-in AudioDspChain implementation. The wrapped
// chain must outlive the rack and have exactly the declared processing channel
// count. It lets each rack slot host the existing DSP algorithms without
// duplicating their state or processing implementation.
[[nodiscard]] inline bool ProcessAudioDspChainAdapter(void* userData, float* channels,
    std::size_t channelCount) noexcept {
    auto* chain = static_cast<AudioDspChain*>(userData);
    if (chain == nullptr || channels == nullptr ||
        chain->ChannelCount() != channelCount || !chain->IsValid()) return false;
    chain->ProcessFrame(channels);
    return true;
}

} // namespace GPlatform::Audio
