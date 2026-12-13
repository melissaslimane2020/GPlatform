#pragma once
#include "GPlatform/Core/ResourceManager.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace GPlatform::Project
{
    enum class AssetType : std::uint8_t { Unknown, Model, Material, Texture, Audio, Shader, NativeMesh, Video };

    [[nodiscard]] AssetType DetectAssetType(const std::filesystem::path& path);

    struct AssetRecord
    {
        std::string id;
        std::filesystem::path relativePath;
        AssetType type = AssetType::Unknown;
        std::uintmax_t sizeBytes = 0;
        std::int64_t modifiedTime = 0;
    };

    class AssetRegistry final
    {
    public:
        void Clear() noexcept { m_assets.clear(); }
        [[nodiscard]] bool Scan(const std::filesystem::path& projectRoot, const std::filesystem::path& assetDirectory);
        [[nodiscard]] const std::vector<AssetRecord>& GetAssets() const noexcept { return m_assets; }
        [[nodiscard]] const AssetRecord* FindById(const std::string& id) const noexcept;
        [[nodiscard]] const AssetRecord* FindByPath(const std::filesystem::path& path) const;
        [[nodiscard]] std::shared_ptr<std::vector<std::byte>> LoadBytesById(
            const std::string& id, const std::filesystem::path& projectRoot,
            Core::ResourceManager& resources) const;
    private:
        std::vector<AssetRecord> m_assets;
    };
}
