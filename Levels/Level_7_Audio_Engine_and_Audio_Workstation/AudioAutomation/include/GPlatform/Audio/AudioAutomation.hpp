#pragma once

#include "GPlatform/Audio/AudioFrameQuantization.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <utility>
#include <span>
#include <vector>
#include <string>

namespace GPlatform::Audio
{
    struct AudioAutomationKey
    {
        std::uint64_t frame = 0;
        float value = 1.0f;
    };

    // Control-thread automation lane. Values are interpolated linearly between
    // frame-accurate keys; evaluated values are applied to the bound live audio destination.
    class AudioAutomationLane final
    {
    public:
        [[nodiscard]] bool Insert(std::uint64_t frame, float value, float minimum = 0.0f,
            float maximum = 4.0f)
        {
            if (!std::isfinite(value) || !std::isfinite(minimum) || !std::isfinite(maximum) ||
                minimum > maximum || value < minimum || value > maximum) return false;
            const auto it = std::lower_bound(m_keys.begin(), m_keys.end(), frame,
                [](const AudioAutomationKey& key, std::uint64_t f) { return key.frame < f; });
            if (it != m_keys.end() && it->frame == frame) it->value = value;
            else m_keys.insert(it, AudioAutomationKey{frame, value});
            return true;
        }

        // Time-based authoring is quantized once to an absolute frame using
        // the shared nearest-ties-up policy. Stored keys remain integer frames.
        [[nodiscard]] bool InsertAtTime(std::uint64_t timeUnits, std::uint32_t unitsPerSecond,
            std::uint32_t sampleRate, float value, float minimum = 0.0f, float maximum = 4.0f)
        {
            std::uint64_t frame = 0;
            if (!AudioTimeToFrame(timeUnits, unitsPerSecond, sampleRate, frame,
                    AudioFrameRounding::NearestTiesUp)) return false;
            return Insert(frame, value, minimum, maximum);
        }

        [[nodiscard]] bool Erase(std::uint64_t frame) noexcept
        {
            const auto it = std::lower_bound(m_keys.begin(), m_keys.end(), frame,
                [](const AudioAutomationKey& key, std::uint64_t f) { return key.frame < f; });
            if (it == m_keys.end() || it->frame != frame) return false;
            m_keys.erase(it);
            return true;
        }

        void Clear() noexcept { m_keys.clear(); }
        [[nodiscard]] bool Empty() const noexcept { return m_keys.empty(); }
        [[nodiscard]] std::size_t Size() const noexcept { return m_keys.size(); }
        [[nodiscard]] std::span<const AudioAutomationKey> Keys() const noexcept { return m_keys; }

        [[nodiscard]] float Evaluate(std::uint64_t frame, float fallback = 1.0f) const noexcept
        {
            if (m_keys.empty()) return fallback;
            if (frame <= m_keys.front().frame) return m_keys.front().value;
            if (frame >= m_keys.back().frame) return m_keys.back().value;
            const auto right = std::upper_bound(m_keys.begin(), m_keys.end(), frame,
                [](std::uint64_t f, const AudioAutomationKey& key) { return f < key.frame; });
            const auto& b = *right;
            const auto& a = *(right - 1);
            const double t = static_cast<double>(frame - a.frame) /
                static_cast<double>(b.frame - a.frame);
            return static_cast<float>(static_cast<double>(a.value) +
                (static_cast<double>(b.value) - a.value) * t);
        }

        [[nodiscard]] bool Assign(std::span<const AudioAutomationKey> keys,
            float minimum = 0.0f, float maximum = 4.0f)
        {
            AudioAutomationLane candidate;
            std::uint64_t previous = 0;
            bool first = true;
            for (const auto& key : keys) {
                if ((!first && key.frame <= previous) ||
                    !candidate.Insert(key.frame, key.value, minimum, maximum)) return false;
                previous = key.frame;
                first = false;
            }
            m_keys = std::move(candidate.m_keys);
            return true;
        }

    private:
        std::vector<AudioAutomationKey> m_keys;
    };

    enum class AudioAutomationTargetKind : std::uint8_t { Bus, DspEffect, AudioSource, AudioVoice };
    enum class AudioAutomationParameter : std::uint8_t {
        Volume, Pitch, SpatialBlend, Priority, DopplerFactor,
        FrequencyHz, GainDb, Wet, Dry, ThresholdDb, Ratio, CeilingDb,
        DelaySeconds, Feedback, Drive, Pan, ModulationRateHz, ModulationDepth, BitDepth
    };

    // Stable, serializable identity for a live automation destination.
    struct AudioAutomationBinding {
        AudioAutomationTargetKind targetKind = AudioAutomationTargetKind::Bus;
        std::string targetId;
        std::uint32_t effectIndex = 0;
        AudioAutomationParameter parameter = AudioAutomationParameter::Volume;

        [[nodiscard]] bool IsValid() const noexcept {
            if (targetId.empty() || targetId.size() > 1024) return false;
            if (targetKind == AudioAutomationTargetKind::DspEffect)
                return parameter >= AudioAutomationParameter::FrequencyHz &&
                    parameter <= AudioAutomationParameter::BitDepth;
            if (targetKind == AudioAutomationTargetKind::AudioSource ||
                targetKind == AudioAutomationTargetKind::AudioVoice)
                return parameter == AudioAutomationParameter::Volume ||
                    parameter == AudioAutomationParameter::Pitch ||
                    parameter == AudioAutomationParameter::SpatialBlend ||
                    parameter == AudioAutomationParameter::Priority ||
                    parameter == AudioAutomationParameter::DopplerFactor;
            return targetKind == AudioAutomationTargetKind::Bus &&
                parameter == AudioAutomationParameter::Volume;
        }
    };

    struct AudioAutomationTrack {
        AudioAutomationBinding binding;
        AudioAutomationLane lane;
        [[nodiscard]] bool IsValid() const noexcept {
            return binding.IsValid() && !lane.Empty();
        }
    };

}
