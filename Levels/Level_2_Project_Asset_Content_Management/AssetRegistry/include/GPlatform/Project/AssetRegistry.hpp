#pragma once
#include "GPlatform/Core/ResourceManager.hpp"
#include "GPlatform/Project/AssetReference.hpp"
#include "GPlatform/Project/MediaMetadata.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Project
{
    [[nodiscard]] AssetType DetectAssetType(const std::filesystem::path& path);

    // AssetRegistry-owned compatibility adapter for callers migrating from the former AssetType API.
    [[nodiscard]] bool ExtractAssetMetadata(const std::filesystem::path& path,
        AssetType type, AssetMetadata& metadata);

    enum class AssetSortField : std::uint8_t { Name, Type, Size, ModifiedTime, Duration };

    struct AssetQuery
    {
        std::string searchText;
        AssetType type = AssetType::Unknown; // Unknown means no type filter.
        AssetSortField sortBy = AssetSortField::Name;
        bool descending = false;
    };

    struct AssetRecord
    {
        std::string id;
        std::filesystem::path relativePath;
        AssetType type = AssetType::Unknown;
        std::uintmax_t sizeBytes = 0;
        std::int64_t modifiedTime = 0;
        AssetMetadata metadata;
    };

    // Immutable, generation-stamped view. The indexes are owned by this snapshot,
    // so returned record pointers remain valid for the snapshot lifetime.
    struct AssetRegistrySnapshot
    {
        std::uint64_t generation = 0;
        RegistryNamespace registryNamespace;
        std::vector<AssetRecord> assets;
        std::unordered_map<std::string, std::size_t> byId;
        std::unordered_map<std::wstring, std::size_t> byPath;
        std::unordered_map<std::string, std::vector<std::size_t>> bySha256;

        [[nodiscard]] const AssetRecord* FindById(const std::string& id) const noexcept;
        [[nodiscard]] const AssetRecord* FindByPath(const std::filesystem::path& path) const noexcept;
        [[nodiscard]] const std::vector<std::size_t>* FindBySha256(const std::string& digest) const noexcept;
    };

    class AssetRegistry final
    {
    public:
        void Clear();
        // Atomically replace indexed contents without moving either instance's mutexes.
        [[nodiscard]] bool ReplaceContentsFrom(AssetRegistry&& source) noexcept;
        [[nodiscard]] bool Scan(const std::filesystem::path& projectRoot, const std::filesystem::path& assetDirectory);
        // Return an owned copy so callers cannot race Scan/Clear through a borrowed
        // reference. Prefer CaptureSnapshot when several indexed lookups must agree.
        [[nodiscard]] std::vector<AssetRecord> GetAssets() const
        {
            std::shared_lock lock(m_mutex);
            return m_assets;
        }
        [[nodiscard]] std::shared_ptr<const AssetRegistrySnapshot> CaptureSnapshot() const;
        [[nodiscard]] const AssetRecord* FindById(const std::string& id) const noexcept;
        [[nodiscard]] const AssetRecord* FindByPath(const std::filesystem::path& path) const;
        [[nodiscard]] std::vector<AssetRecord> QueryAssets(const AssetQuery& query) const;
        // Returns other indexed assets with the same verified SHA-256 digest.
        [[nodiscard]] std::vector<AssetRecord> FindDuplicatesBySha256(const std::string& assetId) const;
        [[nodiscard]] std::shared_ptr<std::vector<std::byte>> LoadBytesById(
            const std::string& id, const std::filesystem::path& projectRoot,
            Core::ResourceManager& resources) const;
    private:
        // Serialize scans and Clear for this instance. The implementation also
        // serializes scans targeting the same canonical project root across instances.
        mutable std::mutex m_scanMutex;
        mutable std::shared_mutex m_mutex;
        std::uint64_t m_generation = 0;
        RegistryNamespace m_registryNamespace;
        std::vector<AssetRecord> m_assets;
    };
}
