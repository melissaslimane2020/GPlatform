#pragma once
#include "GPlatform/Core/ResourceManager.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Project
{
    enum class AssetType : std::uint8_t { Unknown, Model, Material, Texture, Audio, Shader, NativeMesh, Video };

    [[nodiscard]] AssetType DetectAssetType(const std::filesystem::path& path);

    struct MediaStreamMetadata
    {
        std::uint32_t streamIndex = 0;
        std::string majorType;
        std::string codec;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint32_t frameRateNumerator = 0;
        std::uint32_t frameRateDenominator = 0;
        std::uint32_t sampleRate = 0;
        std::uint32_t channels = 0;
        std::uint32_t bitsPerSample = 0;
    };

    // Values are populated only when the platform decoder reports them. A zero
    // value means "not available", never an estimated/default media property.
    struct AssetMetadata
    {
        std::uint64_t duration100ns = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint32_t frameRateNumerator = 0;
        std::uint32_t frameRateDenominator = 0;
        std::uint32_t audioSampleRate = 0;
        std::uint32_t audioChannels = 0;
        std::uint32_t audioBitsPerSample = 0;
        std::string videoCodec;
        std::string audioCodec;
        std::string sha256;
        std::vector<std::pair<std::string, std::string>> metadataTags;
        std::vector<MediaStreamMetadata> streams;
        bool imageMetadataAvailable = false;
        bool mediaMetadataAvailable = false;
    };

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

    class AssetRegistry final
    {
    public:
        void Clear() noexcept { m_assets.clear(); }
        [[nodiscard]] bool Scan(const std::filesystem::path& projectRoot, const std::filesystem::path& assetDirectory);
        [[nodiscard]] const std::vector<AssetRecord>& GetAssets() const noexcept { return m_assets; }
        [[nodiscard]] const AssetRecord* FindById(const std::string& id) const noexcept;
        [[nodiscard]] const AssetRecord* FindByPath(const std::filesystem::path& path) const;
        [[nodiscard]] std::vector<AssetRecord> QueryAssets(const AssetQuery& query) const;
        // Returns other indexed assets with the same verified SHA-256 digest.
        [[nodiscard]] std::vector<AssetRecord> FindDuplicatesBySha256(const std::string& assetId) const;
        [[nodiscard]] std::shared_ptr<std::vector<std::byte>> LoadBytesById(
            const std::string& id, const std::filesystem::path& projectRoot,
            Core::ResourceManager& resources) const;
    private:
        std::vector<AssetRecord> m_assets;
    };
}
