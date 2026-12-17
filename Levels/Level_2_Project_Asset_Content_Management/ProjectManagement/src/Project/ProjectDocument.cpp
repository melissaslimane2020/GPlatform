#include "GPlatform/Project/ProjectDocument.hpp"
#include "GPlatform/Project/ProjectFileTransactionStore.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"

#include <system_error>
#include <mutex>
#include <utility>
#include <vector>
#include <vector>

namespace
{
    bool IsWithinProject(const std::filesystem::path& root,
        const std::filesystem::path& candidate)
    {
        const auto relative = candidate.lexically_relative(root);
        return !relative.empty() && !relative.is_absolute() &&
            *relative.begin() != L"..";
    }

    std::filesystem::path WithBackupSuffix(const std::filesystem::path& path)
    {
        return std::filesystem::path(path.native() + L".bak");
    }

    std::recursive_mutex& ProjectDocumentMutex()
    {
        static std::recursive_mutex mutex;
        return mutex;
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
            const std::lock_guard<std::recursive_mutex> lock(ProjectDocumentMutex());
            if (!project.IsOpen() || timelinePath.empty()) return false;
            const auto* manifest = project.GetManifest();
            if (!manifest) return false;

            std::error_code error;
            const auto root = std::filesystem::weakly_canonical(project.GetRootDirectory(), error);
            if (error || root.empty()) return false;
            const auto timelineFile = std::filesystem::weakly_canonical(timelinePath, error);
            if (error || !IsWithinProject(root, timelineFile)) return false;
            const auto manifestFile = std::filesystem::weakly_canonical(
                project.GetManifestPath(), error);
            if (error || !IsWithinProject(root, manifestFile)) return false;
            const auto assetRoot = std::filesystem::weakly_canonical(
                root / manifest->assetDirectory, error);
            if (error || !IsWithinProject(root, assetRoot)) return false;

            const auto timelineRelative = timelineFile.lexically_relative(root);
            const auto manifestRelative = manifestFile.lexically_relative(root);
            const auto previousTimelineReference = manifest->startTimeline;

            // Establish the authoritative Registry identity before opening the
            // transaction. The second scan below is part of the journaled write.
            if (!assets.Scan(root, manifest->assetDirectory)) return false;
            const auto registrySnapshot = assets.CaptureSnapshot();
            if (!registrySnapshot || !registrySnapshot->registryNamespace.IsValid()) return false;

            const std::vector<std::filesystem::path> transactionFiles{
                timelineRelative,
                WithBackupSuffix(timelineRelative),
                manifestRelative,
                WithBackupSuffix(manifestRelative),
                std::filesystem::path(L".gplatform-assets")
            };

            // The durable PREPARED journal and verified pre-images are committed
            // before any project-owned file is modified.
            if (!ProjectFileTransactionStore::Begin(root, transactionFiles,
                registrySnapshot->registryNamespace.projectId.value,
                registrySnapshot->generation)) return false;

            const auto rollback = [&]() noexcept
            {
                const bool recovered = ProjectFileTransactionStore::Recover(root);
                (void)project.SetStartTimeline(previousTimelineReference);
                (void)assets.Scan(root, manifest->assetDirectory);
                return recovered;
            };

            if (!Timeline::TimelineSerializer::Save(timeline, timelineFile))
            {
                (void)rollback();
                return false;
            }
            if (!assets.Scan(root, manifest->assetDirectory))
            {
                (void)rollback();
                return false;
            }
            if (!project.SetStartTimeline(timelineRelative) || !project.Save())
            {
                (void)rollback();
                return false;
            }

            // COMMITTED is flushed only after all coordinated files have been
            // written and their post-images have been hashed and copied.
            if (ProjectFileTransactionStore::Commit(root)) return true;

            // Commit returns false only while the journal is still PREPARED or
            // its COMMITTED marker could not be made durable. Restore all pre-images.
            (void)rollback();
            return false;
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
            const std::lock_guard<std::recursive_mutex> lock(ProjectDocumentMutex());
            if (manifestPath.empty()) return false;
            std::error_code error;
            const auto root = std::filesystem::weakly_canonical(manifestPath.parent_path(), error);
            if (error || root.empty()) return false;

            // Resolve an interrupted multi-file save before reading any of its members.
            if (!ProjectFileTransactionStore::Recover(root)) return false;

            ProjectManager candidateProject;
            if (!candidateProject.Open(manifestPath)) return false;
            const auto* manifest = candidateProject.GetManifest();
            if (!manifest) return false;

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

    bool ProjectDocument::UndoLastSave(ProjectManager& project,
        Timeline::TimelineEngine& timeline, AssetRegistry& assets) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(ProjectDocumentMutex());
            if (!project.IsOpen()) return false;
            const auto manifestPath = project.GetManifestPath();
            const auto root = std::filesystem::weakly_canonical(
                project.GetRootDirectory());
            if (!ProjectFileTransactionStore::Recover(root) ||
                !ProjectFileTransactionStore::UndoLast(root)) return false;
            std::filesystem::path restoredTimelinePath;
            return Load(project, timeline, assets, manifestPath, restoredTimelinePath);
        }
        catch (...) { return false; }
    }
}
