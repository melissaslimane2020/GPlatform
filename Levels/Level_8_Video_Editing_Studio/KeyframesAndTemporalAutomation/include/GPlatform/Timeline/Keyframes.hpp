#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace GPlatform::Timeline
{
    // Authoritative media-time unit shared by keyframe automation consumers.
    using Tick = std::int64_t;
    inline constexpr Tick TicksPerSecond = 10'000'000;

    enum class Interpolation : std::uint8_t { Constant, Linear, EaseIn, EaseOut, EaseInOut };
    enum class ClipProperty : std::uint8_t {
        Opacity, Volume, Pan, PositionX, PositionY, ScaleX, ScaleY, Rotation,
        AudioFadeIn, AudioFadeOut
    };

    struct Keyframe
    {
        Tick position = 0; // Local ticks relative to the animated object/clip.
        double value = 0.0;
        Interpolation interpolation = Interpolation::Linear;
    };

    struct AutomationLane
    {
        ClipProperty property = ClipProperty::Opacity;
        std::vector<Keyframe> keys;

        [[nodiscard]] bool NormalizeAndValidate() noexcept
        {
            for (const auto& key : keys)
                if (key.position < 0 || !std::isfinite(key.value) ||
                    static_cast<std::uint8_t>(key.interpolation) >
                        static_cast<std::uint8_t>(Interpolation::EaseInOut))
                    return false;
            std::stable_sort(keys.begin(), keys.end(),
                [](const Keyframe& a, const Keyframe& b) { return a.position < b.position; });
            for (std::size_t i = 1; i < keys.size(); ++i)
                if (keys[i - 1].position == keys[i].position) return false;
            return true;
        }

        // Inserts or replaces the key at an exact local time, preserving sorted order.
        [[nodiscard]] bool SetKey(Keyframe key) noexcept
        {
            if (key.position < 0 || !std::isfinite(key.value) ||
                static_cast<std::uint8_t>(key.interpolation) >
                    static_cast<std::uint8_t>(Interpolation::EaseInOut)) return false;
            const auto it = std::lower_bound(keys.begin(), keys.end(), key.position,
                [](const Keyframe& current, Tick position) { return current.position < position; });
            if (it != keys.end() && it->position == key.position) *it = key;
            else keys.insert(it, key);
            return true;
        }

        [[nodiscard]] bool RemoveKey(Tick position) noexcept
        {
            const auto it = std::lower_bound(keys.begin(), keys.end(), position,
                [](const Keyframe& current, Tick value) { return current.position < value; });
            if (it == keys.end() || it->position != position) return false;
            keys.erase(it);
            return true;
        }

        [[nodiscard]] std::optional<double> Evaluate(Tick position) const noexcept
        {
            if (keys.empty() || position < 0) return std::nullopt;
            if (position <= keys.front().position) return keys.front().value;
            if (position >= keys.back().position) return keys.back().value;
            const auto right = std::upper_bound(keys.begin(), keys.end(), position,
                [](Tick value, const Keyframe& key) { return value < key.position; });
            const auto& b = *right;
            const auto& a = *(right - 1);
            double t = static_cast<double>(position - a.position) /
                static_cast<double>(b.position - a.position);
            switch (a.interpolation)
            {
            case Interpolation::Constant: t = 0.0; break;
            case Interpolation::EaseIn: t *= t; break;
            case Interpolation::EaseOut: t = 1.0 - (1.0 - t) * (1.0 - t); break;
            case Interpolation::EaseInOut: t = t * t * (3.0 - 2.0 * t); break;
            case Interpolation::Linear: break;
            }
            return a.value + (b.value - a.value) * t;
        }
    };

    // Independent automation container for transform, compositing and audio properties.
    class TemporalAutomation final
    {
    public:
        [[nodiscard]] bool SetLane(AutomationLane lane) noexcept
        {
            if (!lane.NormalizeAndValidate()) return false;
            const auto it = std::find_if(m_lanes.begin(), m_lanes.end(),
                [&](const AutomationLane& current) { return current.property == lane.property; });
            if (it == m_lanes.end()) m_lanes.push_back(std::move(lane));
            else *it = std::move(lane);
            return true;
        }

        [[nodiscard]] bool RemoveLane(ClipProperty property) noexcept
        {
            const auto it = std::find_if(m_lanes.begin(), m_lanes.end(),
                [&](const AutomationLane& lane) { return lane.property == property; });
            if (it == m_lanes.end()) return false;
            m_lanes.erase(it);
            return true;
        }

        [[nodiscard]] std::optional<double> Evaluate(ClipProperty property, Tick position) const noexcept
        {
            const auto it = std::find_if(m_lanes.begin(), m_lanes.end(),
                [&](const AutomationLane& lane) { return lane.property == property; });
            return it == m_lanes.end() ? std::nullopt : it->Evaluate(position);
        }

        [[nodiscard]] const std::vector<AutomationLane>& Lanes() const noexcept { return m_lanes; }
        void Clear() noexcept { m_lanes.clear(); }

    private:
        std::vector<AutomationLane> m_lanes;
    };
}
