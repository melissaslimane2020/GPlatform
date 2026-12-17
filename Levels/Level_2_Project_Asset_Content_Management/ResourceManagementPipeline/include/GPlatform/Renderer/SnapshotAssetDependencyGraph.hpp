#pragma once

#include "GPlatform/Renderer/SnapshotAssetLoader.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace GPlatform::Resources
{
    struct SnapshotDependencyNode final
    {
        std::string assetId;
        SnapshotAssetKind kind = SnapshotAssetKind::Mesh;
        std::uint64_t estimatedCpuBytes = 0;
        std::uint64_t assetRevision = 0;
    };

    struct SnapshotDependencyEdge final
    {
        std::string parentAssetId;
        SnapshotAssetKind parentKind = SnapshotAssetKind::Mesh;
        std::string dependencyAssetId;
        SnapshotAssetKind dependencyKind = SnapshotAssetKind::Material;
    };

    struct SnapshotAssetDependencyGraph final
    {
        std::vector<SnapshotDependencyNode> nodes;
        std::vector<SnapshotDependencyEdge> edges;
        std::string error;

        [[nodiscard]] bool Valid() const noexcept { return error.empty(); }
        [[nodiscard]] const SnapshotDependencyNode* Find(
            SnapshotAssetKind kind, const std::string& assetId) const noexcept;
    };

    // Builds registry-backed dependency nodes from importer-discovered source paths.
    // Every path is sandbox-resolved before it is matched against the immutable snapshot.
    class SnapshotAssetDependencyGraphBuilder final
    {
    public:
        [[nodiscard]] static SnapshotAssetDependencyGraph BuildMesh(
            std::shared_ptr<const Project::AssetRegistrySnapshot> snapshot,
            const std::filesystem::path& projectRoot,
            const Project::AssetRecord& meshRecord,
            const Project::MeshAsset& mesh,
            const Project::AssetImport::ImportLimits& limits = {});

        [[nodiscard]] static SnapshotAssetDependencyGraph BuildMaterial(
            std::shared_ptr<const Project::AssetRegistrySnapshot> snapshot,
            const std::filesystem::path& projectRoot,
            const Project::AssetRecord& materialRecord,
            const Project::AssetImport::ImportLimits& limits = {});
    };
}
