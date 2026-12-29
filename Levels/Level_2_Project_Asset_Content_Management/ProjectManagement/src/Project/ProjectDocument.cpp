#include "GPlatform/Project/ProjectDocument.hpp"
#include "GPlatform/Project/ProjectFileTransactionStore.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"
#include "GPlatform/Project/AssetReferenceResolver.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <fstream>
#include <mutex>
#include <system_error>
#include <unordered_set>
#include <utility>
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

    bool ReadManifestSchemaVersion(const std::filesystem::path& path, unsigned& version)
    {
        std::ifstream input(path, std::ios::binary);
        std::string signature;
        unsigned parsedVersion = 0;
        if (!(input >> signature >> parsedVersion) || signature != "GPLATFORM_PROJECT" ||
            parsedVersion == 0 || parsedVersion > GPlatform::Project::ProjectManifest::CurrentVersion)
            return false;
        version = parsedVersion;
        return true;
    }

    std::recursive_mutex& ProjectDocumentMutex()
    {
        static std::recursive_mutex mutex;
        return mutex;
    }

    bool DiscoverProjectScenes(const std::filesystem::path& root,
        const std::filesystem::path& assetDirectory,
        std::vector<std::filesystem::path>& sceneFiles)
    {
        sceneFiles.clear();
        std::error_code error;
        const auto canonicalRoot = std::filesystem::canonical(root, error);
        if (error) return false;
        const auto canonicalAssets = std::filesystem::weakly_canonical(
            canonicalRoot / assetDirectory, error);
        if (error || !IsWithinProject(canonicalRoot, canonicalAssets)) return false;

        std::filesystem::recursive_directory_iterator iterator(canonicalRoot,
            std::filesystem::directory_options::none, error), end;
        if (error) return false;
        while (iterator != end)
        {
            const auto entry = *iterator;
            const auto status = entry.symlink_status(error);
            if (error) { error.clear(); iterator.increment(error); if (error) return false; continue; }
            if (std::filesystem::is_symlink(status))
            {
                if (entry.is_directory(error)) iterator.disable_recursion_pending();
                error.clear();
            }
            else if (std::filesystem::is_directory(status))
            {
                const auto name = entry.path().filename().wstring();
                if (name == L".gplatform" || name == L".git" || entry.path() == canonicalAssets)
                    iterator.disable_recursion_pending();
            }
            else if (std::filesystem::is_regular_file(status))
            {
                auto extension = entry.path().extension().string();
                std::transform(extension.begin(), extension.end(), extension.begin(),
                    [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                if (extension == ".gscene")
                {
                    const auto canonicalFile = std::filesystem::canonical(entry.path(), error);
                    if (error || !IsWithinProject(canonicalRoot, canonicalFile) ||
                        !std::filesystem::is_regular_file(canonicalFile, error) || error) return false;
                    sceneFiles.push_back(canonicalFile);
                }
            }
            iterator.increment(error);
            if (error) return false;
        }
        std::sort(sceneFiles.begin(), sceneFiles.end());
        sceneFiles.erase(std::unique(sceneFiles.begin(), sceneFiles.end()), sceneFiles.end());
        return sceneFiles.size() <= 4095;
    }

    template<class Action>
    class ScopeExit final
    {
    public:
        explicit ScopeExit(Action action) : m_action(std::move(action)) {}
        ScopeExit(const ScopeExit&) = delete;
        ScopeExit& operator=(const ScopeExit&) = delete;
        ~ScopeExit() noexcept
        {
            if (!m_active) return;
            try { m_action(); } catch (...) {}
        }
        void Release() noexcept { m_active = false; }
    private:
        Action m_action;
        bool m_active = true;
    };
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

            // Preserve the on-disk schema version before ProjectManifest::Load
            // normalizes legacy documents to the current in-memory representation.
            unsigned sourceManifestVersion = 0;
            if (!ReadManifestSchemaVersion(manifestPath, sourceManifestVersion)) return false;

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

            // A legacy manifest is not considered migrated merely because its
            // defaults were synthesized in memory. Persist the normalized schema
            // under the same durable transaction protocol before publishing it.
            if (sourceManifestVersion < ProjectManifest::CurrentVersion)
            {
                std::error_code manifestError;
                const auto canonicalManifest = std::filesystem::canonical(
                    candidateProject.GetManifestPath(), manifestError);
                if (manifestError || !IsWithinProject(root, canonicalManifest)) return false;
                const auto relativeManifest = canonicalManifest.lexically_relative(root);
                const std::vector<std::filesystem::path> migrationFiles{
                    relativeManifest, WithBackupSuffix(relativeManifest)
                };
                if (!ProjectFileTransactionStore::Begin(root, migrationFiles))
                    return false;
                if (!candidateProject.Save() || !ProjectFileTransactionStore::Commit(root))
                {
                    (void)ProjectFileTransactionStore::Recover(root);
                    return false;
                }
            }

            // Publish only after manifest, Timeline and asset index all validate
            // and any required schema migration is durably committed.
            auto candidateState = candidateTimeline.Snapshot();
            if (!timeline.ReplaceState(std::move(candidateState))) return false;
            project = std::move(candidateProject);
            if (!assets.ReplaceContentsFrom(std::move(candidateAssets))) return false;
            loadedTimelinePath = candidateTimelinePath;
            return true;
        }
        catch (...) { return false; }
    }


    bool ProjectDocument::RebindAssetReferences(ProjectManager& project,
        Timeline::TimelineEngine& timeline, AssetRegistry& assets,
        const std::vector<Scene::Scene*>& scenes,
        const std::vector<std::filesystem::path>& scenePaths,
        const std::filesystem::path& timelinePath, bool allowPartial,
        const std::function<bool(std::size_t, const std::filesystem::path&)>& afterDocumentSaved) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(ProjectDocumentMutex());
            if (!project.IsOpen() || timelinePath.empty() || scenes.size() != scenePaths.size() ||
                scenes.size() > 4095) return false;
            const auto* manifest = project.GetManifest();
            if (!manifest) return false;

            std::error_code error;
            const auto root = std::filesystem::weakly_canonical(project.GetRootDirectory(), error);
            if (error || root.empty()) return false;
            const auto timelineCandidate = timelinePath.is_absolute()
                ? timelinePath : root / timelinePath;
            const auto timelineFile = std::filesystem::weakly_canonical(timelineCandidate, error);
            if (error || !IsWithinProject(root, timelineFile) ||
                !std::filesystem::is_regular_file(timelineFile, error) || error) return false;
            const auto assetRoot = std::filesystem::weakly_canonical(
                root / manifest->assetDirectory, error);
            if (error || !IsWithinProject(root, assetRoot)) return false;

            if (!assets.Scan(root, manifest->assetDirectory)) return false;
            const auto snapshot = assets.CaptureSnapshot();
            if (!snapshot || !snapshot->registryNamespace.IsValid()) return false;

            std::vector<std::filesystem::path> transactionFiles;
            transactionFiles.reserve(scenePaths.size() + 1);
            transactionFiles.push_back(timelineFile.lexically_relative(root));
            std::unordered_set<std::wstring> uniquePaths;
            uniquePaths.insert(transactionFiles.front().lexically_normal().generic_wstring());
            for (std::size_t i = 0; i < scenePaths.size(); ++i)
            {
                if (!scenes[i]) return false;
                const auto sceneCandidate = scenePaths[i].is_absolute()
                    ? scenePaths[i] : root / scenePaths[i];
                const auto sceneFile = std::filesystem::weakly_canonical(sceneCandidate, error);
                if (error || !IsWithinProject(root, sceneFile) ||
                    !std::filesystem::is_regular_file(sceneFile, error) || error) return false;
                const auto relative = sceneFile.lexically_relative(root);
                if (relative.empty() || !uniquePaths.insert(relative.lexically_normal().generic_wstring()).second)
                    return false;
                transactionFiles.push_back(relative);
            }

            std::vector<AssetReference> references;
            std::vector<std::function<bool()>> sceneValidators;
            std::vector<std::function<bool(const AssetReference&)>> sceneBindings;
            std::vector<std::size_t> timelineReferenceIndices;
            std::vector<std::string> timelineClipIds;
            std::vector<std::string> originalTimelineAssetIds;
            std::vector<AssetReference> originalTimelineStoredReferences;
            auto appendReference = [&](AssetReference reference, const std::string& legacyGuid,
                AssetType expectedType, std::function<bool()> validator,
                std::function<bool(const AssetReference&)> binding) -> bool
            {
                if (legacyGuid.empty())
                    return reference.assetGuid.empty() &&
                        reference.expectedType == AssetType::Unknown &&
                        reference.lastKnownRelativePath.empty() &&
                        reference.contentSha256.empty() &&
                        reference.registryNamespace.projectId.value.empty();
                if (reference.assetGuid.empty())
                {
                    reference.assetGuid = legacyGuid;
                    reference.expectedType = expectedType;
                }
                else if (reference.assetGuid != legacyGuid) return false;
                if (reference.expectedType == AssetType::Unknown)
                    reference.expectedType = expectedType;
                references.push_back(std::move(reference));
                sceneValidators.push_back(std::move(validator));
                sceneBindings.push_back(std::move(binding));
                return true;
            };

            for (auto* scene : scenes)
            {
                for (const auto& entity : scene->world.GetEntities())
                {
                    if (auto* component = scene->world.GetComponent<Scene::ModelComponent>(entity.id))
                    {
                        const auto id = entity.id;
                        const auto originalGuid = component->assetGuid;
                        const auto originalReference = component->assetReference;
                        if (!appendReference(originalReference, originalGuid, AssetType::Model,
                            [scene, id, originalGuid, originalReference]()
                            {
                                const auto* target = scene->world.GetComponent<Scene::ModelComponent>(id);
                                return target && target->assetGuid == originalGuid &&
                                    target->assetReference == originalReference;
                            },
                            [scene, id](const AssetReference& value)
                            {
                                auto* target = scene->world.GetComponent<Scene::ModelComponent>(id);
                                if (!target) return false;
                                target->assetGuid = value.assetGuid; target->assetReference = value;
                                return true;
                            })) return false;
                    }
                    if (auto* component = scene->world.GetComponent<Scene::MaterialComponent>(entity.id))
                    {
                        const auto id = entity.id;
                        const auto originalGuid = component->assetGuid;
                        const auto originalReference = component->assetReference;
                        if (!appendReference(originalReference, originalGuid, AssetType::Material,
                            [scene, id, originalGuid, originalReference]()
                            {
                                const auto* target = scene->world.GetComponent<Scene::MaterialComponent>(id);
                                return target && target->assetGuid == originalGuid &&
                                    target->assetReference == originalReference;
                            },
                            [scene, id](const AssetReference& value)
                            {
                                auto* target = scene->world.GetComponent<Scene::MaterialComponent>(id);
                                if (!target) return false;
                                target->assetGuid = value.assetGuid; target->assetReference = value;
                                return true;
                            })) return false;
                    }
                    if (auto* component = scene->world.GetComponent<Scene::TextureComponent>(entity.id))
                    {
                        const auto id = entity.id;
                        const auto originalGuid = component->assetGuid;
                        const auto originalReference = component->assetReference;
                        if (!appendReference(originalReference, originalGuid, AssetType::Texture,
                            [scene, id, originalGuid, originalReference]()
                            {
                                const auto* target = scene->world.GetComponent<Scene::TextureComponent>(id);
                                return target && target->assetGuid == originalGuid &&
                                    target->assetReference == originalReference;
                            },
                            [scene, id](const AssetReference& value)
                            {
                                auto* target = scene->world.GetComponent<Scene::TextureComponent>(id);
                                if (!target) return false;
                                target->assetGuid = value.assetGuid; target->assetReference = value;
                                return true;
                            })) return false;
                    }
                    if (auto* audio = scene->world.GetComponent<Scene::AudioSourceComponent>(entity.id))
                    {
                        const auto id = entity.id;
                        for (const auto& source : audio->sources)
                        {
                            const auto sourceId = source.sourceId;
                            const auto originalGuid = source.assetGuid;
                            const auto originalReference = source.assetReference;
                            if (!appendReference(originalReference, originalGuid, AssetType::Audio,
                                [scene, id, sourceId, originalGuid, originalReference]()
                                {
                                    const auto* target = scene->world.GetComponent<Scene::AudioSourceComponent>(id);
                                    if (!target) return false;
                                    const auto found = std::find_if(target->sources.begin(), target->sources.end(),
                                        [&](const Scene::AudioSourceSettings& item) { return item.sourceId == sourceId; });
                                    return found != target->sources.end() && found->assetGuid == originalGuid &&
                                        found->assetReference == originalReference;
                                },
                                [scene, id, sourceId](const AssetReference& value)
                                {
                                    auto* target = scene->world.GetComponent<Scene::AudioSourceComponent>(id);
                                    if (!target) return false;
                                    const auto found = std::find_if(target->sources.begin(), target->sources.end(),
                                        [&](const Scene::AudioSourceSettings& item) { return item.sourceId == sourceId; });
                                    if (found == target->sources.end()) return false;
                                    found->assetGuid = value.assetGuid; found->assetReference = value;
                                    return true;
                                })) return false;
                        }
                    }
                }
            }

            const auto timelineRevisionBefore = timeline.Revision();
            auto timelineState = timeline.Snapshot();
            const auto timelineRevision = timeline.Revision();
            if (timelineRevisionBefore != timelineRevision) return false;
            for (const auto& clip : timelineState.clips)
            {
                AssetType expected = AssetType::Unknown;
                const auto track = std::find_if(timelineState.tracks.begin(), timelineState.tracks.end(),
                    [&](const Timeline::Track& value) { return value.id == clip.trackId; });
                if (track != timelineState.tracks.end())
                {
                    if (track->type == Timeline::TrackType::Audio) expected = AssetType::Audio;
                    else if (track->type == Timeline::TrackType::Video) expected = AssetType::Video;
                    else if (track->type == Timeline::TrackType::Image) expected = AssetType::Texture;
                }
                AssetReference reference = clip.assetReference;
                if (reference.assetGuid.empty())
                {
                    reference.assetGuid = clip.assetId;
                    reference.expectedType = expected;
                }
                else if (reference.assetGuid != clip.assetId) return false;
                if (reference.expectedType == AssetType::Unknown) reference.expectedType = expected;
                originalTimelineAssetIds.push_back(clip.assetId);
                originalTimelineStoredReferences.push_back(clip.assetReference);
                references.push_back(std::move(reference));
                sceneValidators.emplace_back();
                sceneBindings.emplace_back();
                timelineReferenceIndices.push_back(references.size() - 1);
                timelineClipIds.push_back(clip.id);
            }

            AssetReferenceResolver resolver(assets, root, manifest->assetDirectory);
            if (!resolver.IsContextValid()) return false;
            RebindPlan plan;
            if (!resolver.BuildRebindPlan(references, plan, ResolutionPolicy{}, allowPartial) ||
                (plan.status != RebindPlanStatus::Ready &&
                    plan.status != RebindPlanStatus::NoChanges)) return false;
            if (plan.status == RebindPlanStatus::NoChanges) return true;

            const std::vector<AssetReference> originalReferences = references;
            std::vector<Timeline::ClipAssetReferenceUpdate> originalTimelineReferences;
            originalTimelineReferences.reserve(timelineReferenceIndices.size());
            for (std::size_t i = 0; i < timelineReferenceIndices.size(); ++i)
                originalTimelineReferences.push_back({timelineClipIds[i],
                    originalTimelineAssetIds[i], originalTimelineStoredReferences[i]});
            std::vector<bool> originalDirty;
            originalDirty.reserve(scenes.size());
            for (const auto* scene : scenes) originalDirty.push_back(scene->dirty);

            if (!ProjectFileTransactionStore::Begin(root, transactionFiles,
                plan.registryNamespace.projectId.value, plan.registryGeneration)) return false;

            bool timelineReferencesUpdated = false;
            auto rollback = [&]() noexcept
            {
                if (plan.applied)
                {
                    (void)resolver.UndoRebindPlan(references, plan);
                    for (std::size_t i = 0; i < references.size(); ++i)
                    {
                        if (!sceneBindings[i]) continue;
                        try { (void)sceneBindings[i](references[i]); } catch (...) {}
                    }
                    if (timelineReferencesUpdated)
                    {
                        try { (void)timeline.SetClipAssetReferences(originalTimelineReferences); }
                        catch (...) {}
                    }
                }
                for (std::size_t i = 0; i < scenes.size(); ++i) scenes[i]->dirty = originalDirty[i];
                return ProjectFileTransactionStore::Recover(root);
            };
            ScopeExit rollbackGuard(rollback);
            auto fail = [&]() noexcept
            {
                (void)rollback();
                rollbackGuard.Release();
                return false;
            };

            if (timeline.Revision() != timelineRevision) return fail();
            for (const auto& validate : sceneValidators)
                if (validate && !validate()) return fail();
            if (!resolver.ApplyRebindPlan(references, plan)) return fail();
            for (std::size_t i = 0; i < references.size(); ++i)
                if (sceneBindings[i] && !sceneBindings[i](references[i])) return fail();

            std::vector<Timeline::ClipAssetReferenceUpdate> updatedTimelineReferences;
            updatedTimelineReferences.reserve(timelineReferenceIndices.size());
            bool timelineChanged = false;
            for (std::size_t i = 0; i < timelineReferenceIndices.size(); ++i)
            {
                const auto index = timelineReferenceIndices[i];
                AssetReference updatedReference = references[index];
                if (updatedReference == originalReferences[index])
                    updatedReference = originalTimelineStoredReferences[i];
                const std::string updatedAssetId = updatedReference.assetGuid.empty()
                    ? originalTimelineAssetIds[i] : updatedReference.assetGuid;
                if (updatedAssetId != originalTimelineAssetIds[i] ||
                    updatedReference != originalTimelineStoredReferences[i])
                    timelineChanged = true;
                updatedTimelineReferences.push_back({timelineClipIds[i],
                    updatedAssetId, std::move(updatedReference)});
            }
            if (timeline.Revision() != timelineRevision) return fail();
            if (timelineChanged)
            {
                if (!timeline.SetClipAssetReferences(updatedTimelineReferences, timelineRevision))
                    return fail();
                timelineReferencesUpdated = true;
            }

            if (!Timeline::TimelineSerializer::Save(timeline, timelineFile)) return fail();
            if (afterDocumentSaved && !afterDocumentSaved(0, timelineFile)) return fail();
            for (std::size_t i = 0; i < scenes.size(); ++i)
            {
                std::error_code sceneError;
                const auto sceneCandidate = scenePaths[i].is_absolute() ? scenePaths[i] : root / scenePaths[i];
                const auto sceneFile = std::filesystem::weakly_canonical(sceneCandidate, sceneError);
                if (sceneError || !Scene::SceneSerializer::Save(*scenes[i], sceneFile)) return fail();
                if (afterDocumentSaved && !afterDocumentSaved(i + 1, sceneFile)) return fail();
            }
            if (!ProjectFileTransactionStore::Commit(root)) return fail();

            for (auto* scene : scenes) scene->dirty = false;
            rollbackGuard.Release();
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectDocument::RebindAllProjectAssetReferences(ProjectManager& project,
        Timeline::TimelineEngine& timeline, AssetRegistry& assets,
        const std::filesystem::path& timelinePath, bool allowPartial,
        const std::function<bool(std::size_t, const std::filesystem::path&)>& afterDocumentSaved) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(ProjectDocumentMutex());
            if (!project.IsOpen()) return false;
            const auto* manifest = project.GetManifest();
            if (!manifest) return false;
            std::error_code error;
            const auto root = std::filesystem::weakly_canonical(project.GetRootDirectory(), error);
            if (error || root.empty()) return false;
            std::vector<std::filesystem::path> paths;
            if (!DiscoverProjectScenes(root, manifest->assetDirectory, paths)) return false;
            std::vector<Scene::Scene> ownedScenes;
            ownedScenes.reserve(paths.size());
            for (const auto& path : paths)
            {
                Scene::Scene scene;
                if (!Scene::SceneSerializer::Load(scene, path)) return false;
                ownedScenes.push_back(std::move(scene));
            }
            std::vector<Scene::Scene*> scenePointers;
            scenePointers.reserve(ownedScenes.size());
            for (auto& scene : ownedScenes) scenePointers.push_back(&scene);
            return RebindAssetReferences(project, timeline, assets, scenePointers, paths,
                timelinePath, allowPartial, afterDocumentSaved);
        }
        catch (...) { return false; }
    }

    bool ProjectDocument::UndoLastAssetRebind(ProjectManager& project,
        Timeline::TimelineEngine& timeline, AssetRegistry& assets,
        const std::vector<Scene::Scene*>& scenes,
        const std::vector<std::filesystem::path>& scenePaths,
        const std::filesystem::path& timelinePath) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(ProjectDocumentMutex());
            if (!project.IsOpen() || timelinePath.empty() || scenes.size() != scenePaths.size() ||
                scenes.size() > 4095) return false;
            const auto* manifest = project.GetManifest();
            if (!manifest) return false;
            std::error_code pathError;
            const auto root = std::filesystem::weakly_canonical(project.GetRootDirectory(), pathError);
            if (pathError || root.empty()) return false;
            const auto timelineCandidate = timelinePath.is_absolute()
                ? timelinePath : root / timelinePath;
            const auto timelineFile = std::filesystem::weakly_canonical(timelineCandidate, pathError);
            if (pathError || !IsWithinProject(root, timelineFile)) return false;
            std::vector<std::filesystem::path> expectedFiles{
                timelineFile.lexically_relative(root)};
            std::unordered_set<std::wstring> uniqueExpected;
            uniqueExpected.insert(expectedFiles.front().lexically_normal().generic_wstring());
            std::vector<std::filesystem::path> canonicalSceneFiles;
            canonicalSceneFiles.reserve(scenePaths.size());
            for (std::size_t i = 0; i < scenePaths.size(); ++i)
            {
                if (!scenes[i]) return false;
                const auto sceneCandidate = scenePaths[i].is_absolute()
                    ? scenePaths[i] : root / scenePaths[i];
                const auto sceneFile = std::filesystem::weakly_canonical(sceneCandidate, pathError);
                if (pathError || !IsWithinProject(root, sceneFile)) return false;
                const auto relative = sceneFile.lexically_relative(root);
                if (relative.empty() ||
                    !uniqueExpected.insert(relative.lexically_normal().generic_wstring()).second)
                    return false;
                expectedFiles.push_back(relative);
                canonicalSceneFiles.push_back(sceneFile);
            }
            if (!ProjectFileTransactionStore::Recover(root) ||
                !ProjectFileTransactionStore::UndoLast(root, expectedFiles)) return false;

            Timeline::TimelineEngine candidateTimeline;
            if (!Timeline::TimelineSerializer::Load(candidateTimeline, timelineFile)) return false;
            std::vector<Scene::Scene> candidateScenes;
            candidateScenes.reserve(scenes.size());
            for (std::size_t i = 0; i < scenes.size(); ++i)
            {
                Scene::Scene candidate;
                if (!Scene::SceneSerializer::Load(candidate, canonicalSceneFiles[i])) return false;
                candidateScenes.push_back(std::move(candidate));
            }
            AssetRegistry candidateAssets;
            if (!candidateAssets.Scan(root, manifest->assetDirectory)) return false;

            if (!timeline.ReplaceState(candidateTimeline.Snapshot())) return false;
            for (std::size_t i = 0; i < scenes.size(); ++i)
                *scenes[i] = std::move(candidateScenes[i]);
            if (!assets.ReplaceContentsFrom(std::move(candidateAssets))) return false;
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectDocument::UndoLastProjectAssetRebind(ProjectManager& project,
        Timeline::TimelineEngine& timeline, AssetRegistry& assets,
        const std::filesystem::path& timelinePath) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(ProjectDocumentMutex());
            if (!project.IsOpen()) return false;
            const auto* manifest = project.GetManifest();
            if (!manifest) return false;
            std::error_code error;
            const auto root = std::filesystem::weakly_canonical(project.GetRootDirectory(), error);
            if (error || root.empty()) return false;
            std::vector<std::filesystem::path> paths;
            if (!DiscoverProjectScenes(root, manifest->assetDirectory, paths)) return false;
            std::vector<Scene::Scene> ownedScenes;
            ownedScenes.reserve(paths.size());
            for (const auto& path : paths)
            {
                Scene::Scene scene;
                if (!Scene::SceneSerializer::Load(scene, path)) return false;
                ownedScenes.push_back(std::move(scene));
            }
            std::vector<Scene::Scene*> scenePointers;
            scenePointers.reserve(ownedScenes.size());
            for (auto& scene : ownedScenes) scenePointers.push_back(&scene);
            return UndoLastAssetRebind(project, timeline, assets, scenePointers, paths, timelinePath);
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
