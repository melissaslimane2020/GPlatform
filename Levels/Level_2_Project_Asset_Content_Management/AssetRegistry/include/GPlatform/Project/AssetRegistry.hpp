#pragma once
#include "GPlatform/Core/ResourceManager.hpp"
#include "GPlatform/Project/MediaMetadata.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <shared_mutex>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Project
{
    struct ProjectId
    {
        std::string value;

        [[nodiscard]] bool IsValid() const noexcept
        {
            if (value.size() != 36) return false;
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                if (i == 8 || i == 13 || i == 18 || i == 23)
                {
                    if (value[i] != '-') return false;
                }
                else
                {
                    const auto ch = static_cast<unsigned char>(value[i]);
                    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
                        (ch >= 'A' && ch <= 'F'))) return false;
                }
            }
            return true;
        }

        friend bool operator==(const ProjectId&, const ProjectId&) = default;
    };

    struct RegistryNamespace
    {
        ProjectId projectId;

        [[nodiscard]] bool IsValid() const noexcept { return projectId.IsValid(); }
        friend bool operator==(const RegistryNamespace&, const RegistryNamespace&) = default;
    };

    enum class AssetType : std::uint8_t { Unknown, Model, Material, Texture, Audio, Shader, NativeMesh, Video };

    [[nodiscard]] AssetType DetectAssetType(const std::filesystem::path& path);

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
        [[nodiscard]] bool Scan(const std::filesystem::path& projectRoot, const std::filesystem::path& assetDirectory);
        // Legacy view: not safe to retain across Scan/Clear. Concurrent consumers must
        // capture one immutable snapshot and retain it for the full operation.
        [[nodiscard]] const std::vector<AssetRecord>& GetAssets() const noexcept { return m_assets; }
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
        mutable std::shared_mutex m_mutex;
        std::uint64_t m_generation = 0;
        RegistryNamespace m_registryNamespace;
        std::vector<AssetRecord> m_assets;
    };
}
