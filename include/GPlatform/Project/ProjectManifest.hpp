#pragma once
#include <filesystem>
#include <string>

namespace GPlatform::Project
{
    struct ProjectManifest
    {
        static constexpr unsigned CurrentVersion = 1;
        unsigned version = CurrentVersion;
        std::string id;
        std::wstring name;
        std::wstring startScene = L"Scenes/Main.gscene";
        std::wstring assetDirectory = L"Assets";

        [[nodiscard]] bool Save(const std::filesystem::path& path) const;
        [[nodiscard]] static bool Load(const std::filesystem::path& path, ProjectManifest& output);
    };
}
