#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/ProjectManager.hpp"
#include "GPlatform/Timeline/TimelineEngine.hpp"

#include <filesystem>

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
    };
}
