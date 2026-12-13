#pragma once

#include "GPlatform/Timeline/TimelineEngine.hpp"

#include <filesystem>

namespace GPlatform::Timeline
{
    class TimelineSerializer final
    {
    public:
        [[nodiscard]] static bool Save(const TimelineEngine& timeline,
            const std::filesystem::path& path) noexcept;
        [[nodiscard]] static bool Load(TimelineEngine& timeline,
            const std::filesystem::path& path) noexcept;
    };
}
