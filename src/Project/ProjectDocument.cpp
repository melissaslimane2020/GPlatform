#include "GPlatform/Project/ProjectDocument.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"

#include <Windows.h>

#include <system_error>
#include <utility>

namespace GPlatform::Project
{
    bool ProjectDocument::Save(ProjectManager& project,
        Timeline::TimelineEngine& timeline, AssetRegistry& assets,
        const std::filesystem::path& timelinePath) noexcept
    {
        try
        {
            if (!project.IsOpen() || timelinePath.empty()) return false;
            const auto* manifest = project.GetManifest();
            if (!manifest) return false;

            std::error_code error;
            const auto root = std::filesystem::weakly_canonical(project.GetRootDirectory(), error);
            if (error) return false;
            const auto timelineFile = std::filesystem::weakly_canonical(timelinePath, error);
            if (error) return false;
            const auto relative = timelineFile.lexically_relative(root);
            if (relative.empty() || relative.is_absolute() ||
                (relative.begin() != relative.end() && *relative.begin() == L".."))
                return false;

            // Preserve the last committed Timeline before replacing it. The Timeline
            // serializer writes a validated temporary file and atomically replaces the target.
            const auto backupPath = std::filesystem::path(timelineFile.wstring() + L".bak");
            const bool timelineExists = std::filesystem::exists(timelineFile, error);
            if (error) return false;
            if (timelineExists && !CopyFileW(timelineFile.c_str(), backupPath.c_str(), FALSE))
                return false;

            // The manifest is committed last, so it never points at a Timeline that failed to save.
            if (!Timeline::TimelineSerializer::Save(timeline, timelineFile)) return false;
            if (!assets.Scan(root, manifest->assetDirectory)) return false;
            if (!project.SetStartTimeline(relative)) return false;
            return project.Save();
        }
        catch (...) { return false; }
    }

    bool ProjectDocument::Load(ProjectManager& project,
        Timeline::TimelineEngine& timeline, AssetRegistry& assets,
        const std::filesystem::path& manifestPath,
        std::filesystem::path& loadedTimelinePath) noexcept
    {
        try
        {
            ProjectManager candidateProject;
            if (!candidateProject.Open(manifestPath)) return false;
            const auto* manifest = candidateProject.GetManifest();
            if (!manifest) return false;

            const auto root = candidateProject.GetRootDirectory();
            const auto candidateTimelinePath = root / manifest->startTimeline;
            Timeline::TimelineEngine candidateTimeline;
            if (!Timeline::TimelineSerializer::Load(candidateTimeline, candidateTimelinePath))
                return false;

            AssetRegistry candidateAssets;
            if (!candidateAssets.Scan(root, manifest->assetDirectory)) return false;

            // Publish only after manifest, Timeline and asset index all validate.
            auto candidateState = candidateTimeline.Snapshot();
            if (!timeline.ReplaceState(std::move(candidateState))) return false;
            project = std::move(candidateProject);
            assets = std::move(candidateAssets);
            loadedTimelinePath = candidateTimelinePath;
            return true;
        }
        catch (...) { return false; }
    }
}
