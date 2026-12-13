#include "GPlatform/Project/ProjectDocument.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"

#include <Windows.h>

#include <system_error>
#include <utility>

namespace
{
    bool IsWithinProject(const std::filesystem::path& root,
        const std::filesystem::path& candidate)
    {
        const auto relative = candidate.lexically_relative(root);
        return !relative.empty() && !relative.is_absolute() &&
            *relative.begin() != L"..";
    }
}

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
            if (error || !IsWithinProject(root, timelineFile)) return false;
            const auto assetRoot = std::filesystem::weakly_canonical(
                root / manifest->assetDirectory, error);
            if (error || !IsWithinProject(root, assetRoot)) return false;
            const auto relative = timelineFile.lexically_relative(root);

            // Preserve the last committed Timeline before replacing it. The Timeline
            // serializer writes a validated temporary file and atomically replaces the target.
            const auto backupPath = std::filesystem::path(timelineFile.wstring() + L".bak");
            const bool timelineExists = std::filesystem::exists(timelineFile, error);
            if (error) return false;
            if (timelineExists && !CopyFileW(timelineFile.c_str(), backupPath.c_str(), FALSE))
                return false;

            const auto rollbackTimeline = [&]() noexcept
            {
                if (!timelineExists)
                {
                    std::error_code cleanup;
                    std::filesystem::remove(timelineFile, cleanup);
                    return;
                }
                auto rollbackPath = timelineFile;
                rollbackPath += L".rollback";
                if (CopyFileW(backupPath.c_str(), rollbackPath.c_str(), FALSE))
                    (void)MoveFileExW(rollbackPath.c_str(), timelineFile.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
            };

            const auto previousTimelineReference = manifest->startTimeline;
            if (!Timeline::TimelineSerializer::Save(timeline, timelineFile)) return false;
            if (!assets.Scan(root, manifest->assetDirectory))
            {
                rollbackTimeline();
                return false;
            }
            if (!project.SetStartTimeline(relative) || !project.Save())
            {
                (void)project.SetStartTimeline(previousTimelineReference);
                rollbackTimeline();
                return false;
            }
            return true;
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

            std::error_code error;
            const auto root = std::filesystem::weakly_canonical(
                candidateProject.GetRootDirectory(), error);
            if (error) return false;
            const auto candidateTimelinePath = std::filesystem::weakly_canonical(
                root / manifest->startTimeline, error);
            if (error || !IsWithinProject(root, candidateTimelinePath)) return false;
            const auto assetRoot = std::filesystem::weakly_canonical(
                root / manifest->assetDirectory, error);
            if (error || !IsWithinProject(root, assetRoot)) return false;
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
