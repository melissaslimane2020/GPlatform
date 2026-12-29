#include "GPlatform/Project/ProjectRecoveryService.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

#include <filesystem>
#include <system_error>
#include <utility>

namespace GPlatform::Project
{
    std::filesystem::path ProjectRecoveryService::RecoveryPath(
        const std::filesystem::path& projectRoot)
    {
        return projectRoot / L".gplatform" / L"recovery" / L"timeline.autosave.gtimeline";
    }

    bool ProjectRecoveryService::HasRecovery(const std::filesystem::path& projectRoot) noexcept
    {
        try
        {
            if (projectRoot.empty()) return false;
            std::error_code error;
            const bool timelineRecovery =
                std::filesystem::is_regular_file(RecoveryPath(projectRoot), error) && !error;
            error.clear();
            const bool sceneRecovery =
                std::filesystem::is_regular_file(SceneRecoveryPath(projectRoot), error) && !error;
            return timelineRecovery || sceneRecovery;
        }
        catch (...) { return false; }
    }

    std::filesystem::path ProjectRecoveryService::SceneRecoveryPath(
        const std::filesystem::path& projectRoot)
    {
        return projectRoot / L".gplatform" / L"recovery" / L"scene.autosave.gscene";
    }

    bool ProjectRecoveryService::SaveSceneSnapshot(const std::filesystem::path& projectRoot,
        const Scene::Scene& scene) noexcept
    {
        try
        {
            if (projectRoot.empty()) return false;
            return Scene::SceneSerializer::Save(scene, SceneRecoveryPath(projectRoot));
        }
        catch (...) { return false; }
    }

    bool ProjectRecoveryService::RestoreSceneSnapshot(const std::filesystem::path& projectRoot,
        Scene::SceneManager& scenes) noexcept
    {
        try
        {
            if (projectRoot.empty() || !scenes.GetCurrentScene()) return false;
            return scenes.RestoreCurrentSceneFrom(SceneRecoveryPath(projectRoot));
        }
        catch (...) { return false; }
    }

    bool ProjectRecoveryService::RestoreProjectState(const std::filesystem::path& projectRoot,
        Timeline::TimelineEngine& timeline, Scene::SceneManager& scenes,
        AssetRegistry& assets, const std::filesystem::path& assetDirectory) noexcept
    {
        try
        {
            if (projectRoot.empty()) return false;
            std::error_code error;
            const bool hasTimeline = std::filesystem::is_regular_file(
                RecoveryPath(projectRoot), error) && !error;
            error.clear();
            const bool hasScene = std::filesystem::is_regular_file(
                SceneRecoveryPath(projectRoot), error) && !error;
            if (!hasTimeline && !hasScene) return false;
            if (hasScene && !scenes.GetCurrentScene()) return false;

            Timeline::TimelineEngine candidateTimeline;
            if (hasTimeline &&
                !Timeline::TimelineSerializer::Load(candidateTimeline, RecoveryPath(projectRoot)))
                return false;

            Scene::Scene candidateScene;
            if (hasScene && (!Scene::SceneSerializer::Load(candidateScene, SceneRecoveryPath(projectRoot)) ||
                candidateScene.id.empty()))
                return false;

            AssetRegistry candidateAssets;
            if (!candidateAssets.Scan(projectRoot, assetDirectory)) return false;

            // All disk data is validated before publishing any recovered component.
            if (hasTimeline && !timeline.ReplaceState(candidateTimeline.Snapshot())) return false;
            if (hasScene && !scenes.ReplaceCurrentScene(std::move(candidateScene))) return false;
            if (!assets.ReplaceContentsFrom(std::move(candidateAssets))) return false;
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectRecoveryService::RefreshAssetIndex(const std::filesystem::path& projectRoot,
        const std::filesystem::path& assetDirectory, AssetRegistry& assets) noexcept
    {
        try
        {
            return !projectRoot.empty() && assets.Scan(projectRoot, assetDirectory);
        }
        catch (...) { return false; }
    }

    bool AutoSaveService::SaveIfChanged(const std::filesystem::path& projectRoot,
        const Timeline::TimelineEngine& timeline) noexcept
    {
        try
        {
            if (projectRoot.empty()) return false;
            const auto revision = timeline.Revision();
            if (revision == m_lastRevision) return false;
            const auto destination = ProjectRecoveryService::RecoveryPath(projectRoot);
            if (!Timeline::TimelineSerializer::Save(timeline, destination)) return false;
            m_lastRevision = revision;
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectRecoveryService::Restore(const std::filesystem::path& projectRoot,
        Timeline::TimelineEngine& timeline) noexcept
    {
        try
        {
            std::error_code error;
            if (projectRoot.empty() ||
                !std::filesystem::is_regular_file(RecoveryPath(projectRoot), error) || error)
                return false;
            Timeline::TimelineEngine candidate;
            if (!Timeline::TimelineSerializer::Load(candidate, RecoveryPath(projectRoot)))
                return false;
            return timeline.ReplaceState(candidate.Snapshot());
        }
        catch (...) { return false; }
    }

    void ProjectRecoveryService::DiscardTimeline(const std::filesystem::path& projectRoot) noexcept
    {
        try
        {
            std::error_code error;
            std::filesystem::remove(RecoveryPath(projectRoot), error);
        }
        catch (...) {}
    }

    void ProjectRecoveryService::DiscardScene(const std::filesystem::path& projectRoot) noexcept
    {
        try
        {
            std::error_code error;
            std::filesystem::remove(SceneRecoveryPath(projectRoot), error);
        }
        catch (...) {}
    }

    void ProjectRecoveryService::Discard(const std::filesystem::path& projectRoot) noexcept
    {
        try
        {
            std::error_code error;
            std::filesystem::remove(RecoveryPath(projectRoot), error);
            error.clear();
            std::filesystem::remove(SceneRecoveryPath(projectRoot), error);
        }
        catch (...) {}
    }
}
