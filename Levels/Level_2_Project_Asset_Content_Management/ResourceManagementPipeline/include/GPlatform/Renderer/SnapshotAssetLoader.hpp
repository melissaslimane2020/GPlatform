#pragma once
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Project/AssetImport/SecureAssetPathResolver.hpp"
#include <memory>
#include <stop_token>
#include <variant>

namespace GPlatform::Resources
{
    enum class SnapshotAssetKind : std::uint8_t { Mesh, Material, Texture };

    struct SnapshotLoadedAsset final
    {
        SnapshotAssetKind kind = SnapshotAssetKind::Mesh;
        std::variant<std::shared_ptr<const Project::MeshAsset>,
            std::shared_ptr<const Project::MaterialDefinition>,
            std::shared_ptr<const Project::TextureAsset>> value;
    };

    // Owns only immutable registry data and a value-copy of the project root.
    // No GameRuntime, AssetRegistry, ResourceManager, or renderer references cross
    // the worker boundary.
    class SnapshotAssetLoader final
    {
    public:
        [[nodiscard]] static std::shared_ptr<const SnapshotLoadedAsset> Load(
            std::shared_ptr<const Project::AssetRegistrySnapshot> snapshot,
            std::filesystem::path projectRoot, const std::string& assetId,
            SnapshotAssetKind kind, std::stop_token cancellation = {},
            const Project::AssetImport::ImportLimits& limits = {});
    };
}
