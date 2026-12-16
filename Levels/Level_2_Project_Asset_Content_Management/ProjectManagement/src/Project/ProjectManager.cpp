#include "GPlatform/Project/ProjectManager.hpp"
#include "GPlatform/Core/Guid.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include <filesystem>
#include <utility>

namespace GPlatform::Project
{
    bool ProjectManager::Create(const std::filesystem::path& manifestPath, std::wstring name)
    {
        if (manifestPath.empty() || name.empty()) return false;
        try
        {
            const auto root = manifestPath.parent_path();
            std::filesystem::create_directories(root / L"Assets");
            std::filesystem::create_directories(root / L"Scenes");

            ProjectManifest manifest;
            manifest.id = Core::NewGuid();
            manifest.name = std::move(name);
            if (!manifest.Save(manifestPath)) return false;

            Scene::Scene startScene;
            startScene.id = Core::NewGuid();
            startScene.name = L"Main";
            if (!Scene::SceneSerializer::Save(startScene, root / manifest.startScene))
                return false;

            m_manifest = std::move(manifest);
            m_manifestPath = manifestPath;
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
            const auto root = manifestPath.parent_path();
            if (!std::filesystem::is_directory(root)) return false;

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
                const auto normalized = value.lexically_normal();
                if (normalized.empty() || normalized == L".") return false;
                for (const auto& part : normalized)
                    if (part == L".." || part == L".") return false;
                return true;
            };
            if (!isSafeRelativePath(startScenePath) || !isSafeRelativePath(assetDirectoryPath) ||
                !isSafeRelativePath(startTimelinePath))
                return false;

            m_manifest = std::move(manifest);
            m_manifestPath = manifestPath;
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectManager::Save() const
    {
        return m_manifest && m_manifest->Save(m_manifestPath);
    }

    bool ProjectManager::SetStartTimeline(const std::filesystem::path& relativePath)
    {
        if (!m_manifest || relativePath.empty() || relativePath.is_absolute() ||
            relativePath.has_root_name() || relativePath.has_root_directory())
            return false;
        const auto normalized = relativePath.lexically_normal();
        if (normalized.empty() || normalized == L".") return false;
        for (const auto& component : normalized)
            if (component == L".." || component == L".") return false;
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
