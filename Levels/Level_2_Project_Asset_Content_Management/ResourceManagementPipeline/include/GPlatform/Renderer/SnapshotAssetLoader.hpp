#pragma once
#include "GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp"
#include <memory>
#include <stop_token>
#include <variant>

namespace GPlatform::Resources
{
    struct SnapshotLoadedAsset final
    {
        SnapshotAssetKind kind = SnapshotAssetKind::Mesh;
        std::variant<std::shared_ptr<const Project::MeshAsset>,
            std::shared_ptr<const Project::MaterialDefinition>,
            std::shared_ptr<const Project::TextureAsset>> value;
        SnapshotAssetDependencyGraph dependencies;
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
            const Project::AssetImport::ImportLimits& limits = {},
            const std::string& variant = {});
        [[nodiscard]] static std::shared_ptr<const SnapshotLoadedAsset> LoadEmbedded(
            const SnapshotDependencyNode& dependency, std::stop_token cancellation = {});
    };
}
