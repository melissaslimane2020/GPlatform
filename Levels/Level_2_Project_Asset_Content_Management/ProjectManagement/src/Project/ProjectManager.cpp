#include "GPlatform/Project/ProjectManager.hpp"
#include "GPlatform/Core/Guid.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Timeline/TimelineEngine.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"
#include <Windows.h>
#include <system_error>
#include <filesystem>
#include <utility>

namespace GPlatform::Project
{
    bool ProjectManager::Create(const std::filesystem::path& manifestPath, std::wstring name)
    {
        if (manifestPath.empty() || name.empty() || manifestPath.filename().empty()) return false;
        try
        {
            const auto root = std::filesystem::absolute(manifestPath).parent_path().lexically_normal();
            if (root.empty()) return false;
            std::error_code error;
            std::filesystem::create_directories(root.parent_path(), error);
            if (error) return false;

            // Never merge a new project into an existing directory. An empty
            // user-selected directory is accepted and atomically replaced by
            // the fully staged project tree.
            const bool rootExists = std::filesystem::exists(root, error);
            if (error) return false;
            if (rootExists)
            {
                if (!std::filesystem::is_directory(root, error) || error ||
                    std::filesystem::directory_iterator(root, error) !=
                        std::filesystem::directory_iterator{} || error)
                    return false;
            }

            const auto creationId = Core::NewGuid();
            if (creationId.size() != 36) return false;
            const std::wstring wideCreationId(creationId.begin(), creationId.end());
            const auto staging = root.parent_path() /
                (root.filename().wstring() + L".gplatform-create-" + wideCreationId);
            const auto displaced = root.parent_path() /
                (root.filename().wstring() + L".gplatform-empty-" + wideCreationId);
            const auto cleanup = [&]() noexcept
            {
                std::error_code ignored;
                std::filesystem::remove_all(staging, ignored);
            };
            // create_directory (not create_directories) guarantees that an
            // unexpected pre-existing staging path is never merged or cleaned.
            const bool createdStaging = std::filesystem::create_directory(staging, error);
            if (!createdStaging || error) return false;
            std::filesystem::create_directories(staging / L"Assets", error);
            if (error) { cleanup(); return false; }
            std::filesystem::create_directories(staging / L"Scenes", error);
            if (error) { cleanup(); return false; }
            std::filesystem::create_directories(staging / L"Timelines", error);
            if (error) { cleanup(); return false; }

            ProjectManifest manifest;
            manifest.id = Core::NewGuid();
            manifest.name = std::move(name);
            if (manifest.id.size() != 36 ||
                !manifest.Save(staging / manifestPath.filename()))
            {
                cleanup();
                return false;
            }

            Scene::Scene startScene;
            startScene.id = Core::NewGuid();
            startScene.name = L"Main";
            if (startScene.id.size() != 36 ||
                !Scene::SceneSerializer::Save(startScene, staging / manifest.startScene))
            {
                cleanup();
                return false;
            }

            Timeline::TimelineEngine startTimeline;
            if (!Timeline::TimelineSerializer::Save(startTimeline, staging / manifest.startTimeline))
            {
                cleanup();
                return false;
            }

            // Read back every startup document before publishing the directory.
            ProjectManifest verifiedManifest;
            Scene::Scene verifiedScene;
            Timeline::TimelineEngine verifiedTimeline;
            if (!ProjectManifest::Load(staging / manifestPath.filename(), verifiedManifest) ||
                verifiedManifest.id != manifest.id ||
                !Scene::SceneSerializer::Load(verifiedScene, staging / manifest.startScene) ||
                verifiedScene.id != startScene.id ||
                !Timeline::TimelineSerializer::Load(verifiedTimeline, staging / manifest.startTimeline))
            {
                cleanup();
                return false;
            }

            bool displacedEmptyRoot = false;
            if (rootExists)
            {
                if (!MoveFileExW(root.c_str(), displaced.c_str(), MOVEFILE_WRITE_THROUGH))
                {
                    cleanup();
                    return false;
                }
                displacedEmptyRoot = true;
            }
            if (!MoveFileExW(staging.c_str(), root.c_str(), MOVEFILE_WRITE_THROUGH))
            {
                if (displacedEmptyRoot)
                    (void)MoveFileExW(displaced.c_str(), root.c_str(), MOVEFILE_WRITE_THROUGH);
                cleanup();
                return false;
            }
            if (displacedEmptyRoot)
            {
                std::filesystem::remove_all(displaced, error);
                if (error)
                {
                    // The published project is valid; retain the harmless empty
                    // displaced directory rather than rolling back a valid project.
                    error.clear();
                }
            }

            m_manifest = std::move(manifest);
            m_manifestPath = root / manifestPath.filename();
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectManager::Open(const std::filesystem::path& manifestPath)
    {
        try
        {
            ProjectManifest manifest;
            if (!ProjectManifest::Load(manifestPath, manifest)) return false;
            const auto absoluteManifestPath = std::filesystem::absolute(manifestPath).lexically_normal();
            const auto root = absoluteManifestPath.parent_path();
            if (root.empty() || !std::filesystem::is_directory(root)) return false;

            // Manifest paths are stored as wide strings, not filesystem::path objects.
            // Convert them before applying filesystem validation and reject rooted paths
            // and parent traversal so project assets cannot escape the project directory.
            const std::filesystem::path startScenePath(manifest.startScene);
            const std::filesystem::path assetDirectoryPath(manifest.assetDirectory);
            const std::filesystem::path startTimelinePath(manifest.startTimeline);
            const auto isSafeRelativePath = [](const std::filesystem::path& value)
            {
                if (value.empty() || value.is_absolute() || value.has_root_name() || value.has_root_directory())
                    return false;
                for (const auto& part : value)
                    if (part == L".." || part == L".") return false;
                const auto normalized = value.lexically_normal();
                if (normalized.empty() || normalized == L".") return false;
                return true;
            };
            if (!isSafeRelativePath(startScenePath) || !isSafeRelativePath(assetDirectoryPath) ||
                !isSafeRelativePath(startTimelinePath))
                return false;

            // Validate canonical filesystem identity, not only lexical path shape.
            // A symlink/junction is acceptable only when its resolved target stays
            // inside this project; missing or non-regular startup documents reject
            // the candidate without changing the currently active manager state.
            const auto canonicalRoot = std::filesystem::canonical(root);
            const auto canonicalManifest = std::filesystem::canonical(absoluteManifestPath);
            const auto manifestRelation = canonicalManifest.lexically_relative(canonicalRoot);
            if (manifestRelation.empty() || manifestRelation.is_absolute() ||
                *manifestRelation.begin() == L".." ||
                !std::filesystem::is_regular_file(canonicalManifest))
                return false;
            const auto resolveContained = [&](const std::filesystem::path& relative,
                std::filesystem::path& resolved)
            {
                std::error_code pathError;
                resolved = std::filesystem::canonical(canonicalRoot / relative, pathError);
                if (pathError || resolved == canonicalRoot) return false;
                const auto relation = resolved.lexically_relative(canonicalRoot);
                return !relation.empty() && !relation.is_absolute() &&
                    *relation.begin() != L"..";
            };
            std::filesystem::path resolvedAssets, resolvedScene, resolvedTimeline;
            if (!resolveContained(assetDirectoryPath, resolvedAssets) ||
                !std::filesystem::is_directory(resolvedAssets) ||
                !resolveContained(startScenePath, resolvedScene) ||
                !std::filesystem::is_regular_file(resolvedScene) ||
                !resolveContained(startTimelinePath, resolvedTimeline) ||
                !std::filesystem::is_regular_file(resolvedTimeline))
                return false;

            Scene::Scene verifiedScene;
            Timeline::TimelineEngine verifiedTimeline;
            if (!Scene::SceneSerializer::Load(verifiedScene, resolvedScene) ||
                verifiedScene.id.empty() ||
                !Timeline::TimelineSerializer::Load(verifiedTimeline, resolvedTimeline))
                return false;

            m_manifest = std::move(manifest);
            m_manifestPath = absoluteManifestPath;
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectManager::Save() const
    {
        try
        {
            if (!m_manifest || m_manifestPath.empty()) return false;
            std::error_code error;
            const auto canonicalRoot = std::filesystem::canonical(
                m_manifestPath.parent_path(), error);
            if (error || canonicalRoot.empty()) return false;
            const auto status = std::filesystem::symlink_status(m_manifestPath, error);
            if (error && error != std::errc::no_such_file_or_directory) return false;
            if (!error && (std::filesystem::is_symlink(status) ||
                !std::filesystem::is_regular_file(status))) return false;
            return m_manifest->Save(m_manifestPath);
        }
        catch (...) { return false; }
    }

    bool ProjectManager::SetStartTimeline(const std::filesystem::path& relativePath)
    {
        if (!m_manifest || relativePath.empty() || relativePath.is_absolute() ||
            relativePath.has_root_name() || relativePath.has_root_directory())
            return false;
        for (const auto& component : relativePath)
            if (component == L".." || component == L".") return false;
        const auto normalized = relativePath.lexically_normal();
        if (normalized.empty() || normalized == L".") return false;
        m_manifest->startTimeline = normalized.wstring();
        return true;
    }

    void ProjectManager::Close() noexcept
    {
        m_manifest.reset();
        m_manifestPath.clear();
    }

    const ProjectManifest* ProjectManager::GetManifest() const noexcept
    {
        return m_manifest ? &*m_manifest : nullptr;
    }

    std::filesystem::path ProjectManager::GetRootDirectory() const
    {
        return m_manifest ? m_manifestPath.parent_path() : std::filesystem::path{};
    }
}
