#pragma once

#include "GPlatform/Project/AssetImport/ContentAddressedStore.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <stop_token>
#include <vector>
#include <unordered_map>
#include <optional>

namespace GPlatform::Project::AssetImport
{
    struct DependencyFileStamp
    {
        std::filesystem::path relativePath;
        ContentHash hash;
        std::uint64_t sizeBytes=0;
    };
    struct ImportedArtifactReference
    {
        std::string logicalName;
        ContentHash hash;
        std::uint64_t sizeBytes=0;
    };
    struct AssetImportManifest
    {
        std::uint32_t schemaVersion=1;
        std::string assetId;
        std::string importerId;
        std::uint32_t importerVersion=1;
        DependencyFileStamp source;
        std::vector<DependencyFileStamp> dependencies;
        std::vector<ImportedArtifactReference> artifacts;
    };
    struct ArtifactPayload
    {
        std::string logicalName;
        std::vector<std::byte> bytes;
    };

    // Reads files through pinned Win32 handles, validates the final path obtained
    // from the handle, and hashes the exact bytes read from that same handle.
    class SecureAssetFileReader final
    {
    public:
        explicit SecureAssetFileReader(std::filesystem::path projectRoot);
        [[nodiscard]] bool IsReady() const noexcept;
        [[nodiscard]] const std::filesystem::path& ProjectRoot() const noexcept { return m_root; }
        [[nodiscard]] ImportResult<DependencyFileStamp> Capture(
            const std::filesystem::path& relativePath,const ImportLimits& limits={}) const;
        [[nodiscard]] ImportResult<std::vector<std::byte>> Read(
            const std::filesystem::path& relativePath,const ImportLimits& limits={}) const;
    private:
        std::filesystem::path m_root;
        std::wstring m_finalRoot;
    };

    // Immutable blobs are written first. A single atomically replaced manifest
    // is the visibility/commit point for the complete artifact set and dependency graph.
    class DependencyAwareArtifactStore final
    {
    public:
        DependencyAwareArtifactStore(std::filesystem::path projectRoot,std::filesystem::path cacheRoot);
        [[nodiscard]] bool IsReady() const noexcept;
        [[nodiscard]] const std::filesystem::path& ProjectRoot() const noexcept { return m_reader.ProjectRoot(); }
        [[nodiscard]] const std::filesystem::path& CacheRoot() const noexcept { return m_cacheRoot; }
        [[nodiscard]] ImportResult<std::vector<std::byte>> ReadSource(
            const std::filesystem::path& relativePath,const ImportLimits& limits={}) const;
        [[nodiscard]] ImportResult<DependencyFileStamp> Capture(
            const std::filesystem::path& relativePath,const ImportLimits& limits={}) const;
        [[nodiscard]] ImportResult<std::vector<DependencyFileStamp>> DiscoverDependencies(
            const std::filesystem::path& sourceRelativePath,AssetType sourceType,const ImportLimits& limits={},std::stop_token cancellation={}) const;
        [[nodiscard]] ImportResult<AssetImportManifest> Commit(
            AssetImportManifest manifest,const std::vector<ArtifactPayload>& artifacts,
            const ImportLimits& limits={});
        [[nodiscard]] ImportResult<AssetImportManifest> Load(const std::string& assetId) const;
        [[nodiscard]] bool IsFresh(const std::string& assetId,const ImportLimits& limits={}) const;
        [[nodiscard]] bool IsFresh(const std::string& assetId,const std::string& importerId,
            std::uint32_t importerVersion,const ImportLimits& limits={}) const;
        // Scans complete input identities so newly introduced dependency edges
        // are not missed; pass current importer versions to invalidate stale tools.
        [[nodiscard]] std::vector<std::string> FindInvalidatedDependents(
            const std::filesystem::path& changedRelativePath,
            const std::optional<std::unordered_map<std::string,std::uint32_t>>& currentImporterVersions=std::nullopt,
            const ImportLimits& limits={}) const;
        [[nodiscard]] ImportResult<std::vector<std::byte>> ReadArtifact(
            const std::string& assetId,const std::string& logicalName,
            std::uint64_t maxBytes=512ULL*1024ULL*1024ULL) const;
        [[nodiscard]] bool Invalidate(const std::string& assetId);
        // Fail-closed collection: if any manifest is unreadable, no blob is deleted.
        [[nodiscard]] ImportResult<BlobCollectionReport> CollectGarbage();
    private:
        [[nodiscard]] std::filesystem::path ManifestPath(const std::string& assetId) const;
        [[nodiscard]] bool WriteManifestAtomically(const std::filesystem::path& path,
            const AssetImportManifest& manifest) const;
        [[nodiscard]] ImportResult<AssetImportManifest> ReadManifest(const std::filesystem::path& path) const;
        std::filesystem::path m_cacheRoot;
        SecureAssetFileReader m_reader;
        ContentAddressedStore m_blobs;
        mutable std::mutex m_mutex;
        bool m_ready=false;
    };
}
