#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"

#include <filesystem>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <stop_token>
#include <vector>

namespace GPlatform::Project
{
    struct AssetDependencyReference
    {
        std::filesystem::path relativePath;
        std::string source;
    };

    // Per-format extractors report only references that are actually serialized
    // by the asset format. Formats without a registered parser are reported as unsupported.
    class DependencyExtractorRegistry final
    {
    public:
        using Extractor = std::function<bool(const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetPath,
            std::vector<AssetDependencyReference>&, std::string&)>;
        using FileReadCallback = std::function<bool(const std::filesystem::path& projectRelativePath,
            std::vector<std::byte>& bytes, std::string& error, std::stop_token cancellation)>;
        using SecureExtractor = std::function<bool(const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetPath, const FileReadCallback& read, std::stop_token cancellation,
            std::vector<AssetDependencyReference>&, std::string&)>;

        DependencyExtractorRegistry();
        [[nodiscard]] bool Register(AssetType type, Extractor extractor);
        [[nodiscard]] bool RegisterSecure(AssetType type, SecureExtractor extractor);
        [[nodiscard]] bool Extract(AssetType type, const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetPath,
            std::vector<AssetDependencyReference>& dependencies, std::string& error,
            std::stop_token cancellation = {}) const;
        // Requires every source and external dependency read to use the supplied pinned reader.
        // It deliberately fails if only an unsafe legacy extractor is registered.
        [[nodiscard]] bool ExtractSecure(AssetType type, const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetPath, const FileReadCallback& read,
            std::vector<AssetDependencyReference>& dependencies, std::string& error,
            std::stop_token cancellation = {}) const;

    private:
        std::vector<std::pair<AssetType, Extractor>> m_extractors;
        std::vector<std::pair<AssetType, SecureExtractor>> m_secureExtractors;
    };
}
