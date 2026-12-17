#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/ProjectManager.hpp"
#include "GPlatform/Timeline/TimelineEngine.hpp"

#include <filesystem>
#include <vector>

namespace GPlatform::Scene { struct Scene; }

namespace GPlatform::Project
{
    // Coordinates the durable project manifest, Timeline document and asset index.
    // Load validates every candidate before publishing any of them to the caller.
    class ProjectDocument final
    {
    public:
        [[nodiscard]] static bool Save(ProjectManager& project,
            Timeline::TimelineEngine& timeline, AssetRegistry& assets,
            const std::filesystem::path& timelinePath) noexcept;

        [[nodiscard]] static bool Load(ProjectManager& project,
            Timeline::TimelineEngine& timeline, AssetRegistry& assets,
            const std::filesystem::path& manifestPath,
            std::filesystem::path& loadedTimelinePath) noexcept;

        // Reverts the latest committed ProjectDocument::Save transaction from its
        // durable journal, then reloads the restored manifest, Timeline and registry.
        [[nodiscard]] static bool UndoLastSave(ProjectManager& project,
            Timeline::TimelineEngine& timeline, AssetRegistry& assets) noexcept;

        // Rebinds every durable reference owned by the supplied scenes and Timeline,
        // then commits all affected documents through the project's durable journal.
        [[nodiscard]] static bool RebindAssetReferences(ProjectManager& project,
            Timeline::TimelineEngine& timeline, AssetRegistry& assets,
            const std::vector<Scene::Scene*>& scenes,
            const std::vector<std::filesystem::path>& scenePaths,
            const std::filesystem::path& timelinePath,
            bool allowPartial = false) noexcept;

        // Restores the most recent durable asset-rebind transaction and reloads
        // the affected scene and Timeline documents, including after restart.
        [[nodiscard]] static bool UndoLastAssetRebind(ProjectManager& project,
            Timeline::TimelineEngine& timeline, AssetRegistry& assets,
            const std::vector<Scene::Scene*>& scenes,
            const std::vector<std::filesystem::path>& scenePaths,
            const std::filesystem::path& timelinePath) noexcept;
    };
}
