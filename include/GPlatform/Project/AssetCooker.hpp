#pragma once

#include <filesystem>
#include <string>

namespace GPlatform::Project
{
    // Creates and extracts portable .gpack project archives.
    class AssetCooker final
    {
    public:
        [[nodiscard]] static bool CookProject(const std::filesystem::path& manifestPath,
            const std::filesystem::path& packagePath, std::string* error = nullptr) noexcept;
        [[nodiscard]] static bool ExtractPackage(const std::filesystem::path& packagePath,
            const std::filesystem::path& outputDirectory, std::string* error = nullptr) noexcept;
    };
}
