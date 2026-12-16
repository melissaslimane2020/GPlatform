#pragma once
#include "GPlatform/Project/ProjectManifest.hpp"
#include <filesystem>
#include <optional>

namespace GPlatform::Project
{
    class ProjectManager final
    {
    public:
        [[nodiscard]] bool Create(const std::filesystem::path& manifestPath, std::wstring name);
        [[nodiscard]] bool Open(const std::filesystem::path& manifestPath);
        [[nodiscard]] bool Save() const;
        [[nodiscard]] bool SetStartTimeline(const std::filesystem::path& relativePath);
        void Close() noexcept;

        [[nodiscard]] bool IsOpen() const noexcept { return m_manifest.has_value(); }
        [[nodiscard]] const ProjectManifest* GetManifest() const noexcept;
        [[nodiscard]] const std::filesystem::path& GetManifestPath() const noexcept { return m_manifestPath; }
        [[nodiscard]] std::filesystem::path GetRootDirectory() const;
    private:
        std::optional<ProjectManifest> m_manifest;
        std::filesystem::path m_manifestPath;
    };
}
