#pragma once

#include "GPlatform/Timeline/TimelineEngine.hpp"

#include <chrono>
#include <filesystem>
#include <cstdint>

namespace GPlatform::Project
{
    class AutoSaveService final
    {
    public:
        [[nodiscard]] bool SaveIfChanged(const std::filesystem::path& projectRoot,
            const Timeline::TimelineEngine& timeline) noexcept;
        void Reset() noexcept { m_lastRevision = 0; }
    private:
        std::uint64_t m_lastRevision = 0;
    };

    class ProjectRecoveryService final
    {
    public:
        [[nodiscard]] static std::filesystem::path RecoveryPath(
            const std::filesystem::path& projectRoot);
        [[nodiscard]] static bool HasRecovery(const std::filesystem::path& projectRoot) noexcept;
        [[nodiscard]] static bool Restore(const std::filesystem::path& projectRoot,
            Timeline::TimelineEngine& timeline) noexcept;
        static void Discard(const std::filesystem::path& projectRoot) noexcept;
    };
}
