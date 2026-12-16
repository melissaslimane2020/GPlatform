#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Project
{
    struct AssetDependencyReference
    {
        std::filesystem::path relativePath;
        std::string source;
    };

    // Per-format extractors report only references that are actually serialized
    // by the asset format. Unknown binary formats deliberately report no edges.
    class DependencyExtractorRegistry final
    {
    public:
        using Extractor = std::function<bool(const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetPath,
            std::vector<AssetDependencyReference>&, std::string&)>;

        DependencyExtractorRegistry();
        [[nodiscard]] bool Register(AssetType type, Extractor extractor);
        [[nodiscard]] bool Extract(AssetType type, const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetPath,
            std::vector<AssetDependencyReference>& dependencies, std::string& error) const;

    private:
        std::vector<std::pair<AssetType, Extractor>> m_extractors;
    };
}
