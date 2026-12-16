#pragma once

#include "GPlatform/Timeline/TimelineEngine.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"

#include <chrono>
#include <filesystem>
#include <cstdint>
#include <limits>

namespace GPlatform::Project
{
    class AutoSaveService final
    {
    public:
        [[nodiscard]] bool SaveIfChanged(const std::filesystem::path& projectRoot,
            const Timeline::TimelineEngine& timeline) noexcept;
        void Reset() noexcept { m_lastRevision = (std::numeric_limits<std::uint64_t>::max)(); }
        void MarkSaved(const Timeline::TimelineEngine& timeline) noexcept { m_lastRevision = timeline.Revision(); }
    private:
        std::uint64_t m_lastRevision = (std::numeric_limits<std::uint64_t>::max)();
    };

    class ProjectRecoveryService final
    {
    public:
        [[nodiscard]] static std::filesystem::path RecoveryPath(
            const std::filesystem::path& projectRoot);
        [[nodiscard]] static bool HasRecovery(const std::filesystem::path& projectRoot) noexcept;
        [[nodiscard]] static std::filesystem::path SceneRecoveryPath(const std::filesystem::path& projectRoot);
        [[nodiscard]] static bool SaveSceneSnapshot(const std::filesystem::path& projectRoot,
            const Scene::Scene& scene) noexcept;
        [[nodiscard]] static bool RestoreSceneSnapshot(const std::filesystem::path& projectRoot,
            Scene::SceneManager& scenes) noexcept;
        [[nodiscard]] static bool RestoreProjectState(const std::filesystem::path& projectRoot,
            Timeline::TimelineEngine& timeline, Scene::SceneManager& scenes,
            AssetRegistry& assets, const std::filesystem::path& assetDirectory) noexcept;
        [[nodiscard]] static bool RefreshAssetIndex(const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetDirectory, AssetRegistry& assets) noexcept;
        [[nodiscard]] static bool Restore(const std::filesystem::path& projectRoot,
            Timeline::TimelineEngine& timeline) noexcept;
        static void DiscardTimeline(const std::filesystem::path& projectRoot) noexcept;
        static void DiscardScene(const std::filesystem::path& projectRoot) noexcept;
        static void Discard(const std::filesystem::path& projectRoot) noexcept;
    };
}
