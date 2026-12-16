#pragma once

#include <filesystem>
#include <functional>
#include <cstdint>
#include <string>
#include <vector>

namespace GPlatform::Project
{
    struct AssetCookOptions
    {
        // Return false to cancel. Progress is based on bytes actually processed.
        std::function<bool(std::uint64_t completedBytes, std::uint64_t totalBytes)> onProgress;
        // Serialized export manifest embedded and integrity-protected inside v3 packages.
        std::string embeddedManifestJson;
        bool useExplicitAssetList = false;
        std::vector<std::filesystem::path> includedAssetPaths;
    };

    // Creates and extracts portable .gpack project archives.
    class AssetCooker final
    {
    public:
        [[nodiscard]] static bool CookProject(const std::filesystem::path& manifestPath,
            const std::filesystem::path& packagePath, std::string* error = nullptr) noexcept;
        [[nodiscard]] static bool CookProject(const std::filesystem::path& manifestPath,
            const std::filesystem::path& packagePath, const AssetCookOptions& options,
            std::string* error = nullptr) noexcept;
        [[nodiscard]] static bool ExtractPackage(const std::filesystem::path& packagePath,
            const std::filesystem::path& outputDirectory, std::string* error = nullptr) noexcept;
    };
}
