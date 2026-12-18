#pragma once

#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Project/AssetImport/SecureAssetPathResolver.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <cstddef>
#include <string>
#include <vector>

namespace GPlatform::Resources
{
    enum class SnapshotAssetKind : std::uint8_t { Mesh, Material, Texture };

    struct SnapshotDependencyNode final
    {
        std::string assetId;
        SnapshotAssetKind kind = SnapshotAssetKind::Mesh;
        std::uint64_t estimatedCpuBytes = 0;
        std::uint64_t assetRevision = 0;
        std::string variant;
        // Non-null only for importer-produced resources embedded in a parent file.
        // The payload is immutable and captured by the cache worker, not the renderer.
        std::shared_ptr<const Project::MaterialDefinition> embeddedMaterial;
        std::shared_ptr<const Project::TextureAsset> embeddedTexture;
    };

    struct SnapshotDependencyEdge final
    {
        std::string parentAssetId;
        SnapshotAssetKind parentKind = SnapshotAssetKind::Mesh;
        std::string parentVariant;
        std::string dependencyAssetId;
        SnapshotAssetKind dependencyKind = SnapshotAssetKind::Material;
        std::string dependencyVariant;
    };

    struct SnapshotMaterialBinding final
    {
        std::string materialName;
        std::string materialAssetId;
        std::string materialVariant;
        std::string textureAssetId;
    };

    // Generic resource identities allow topology validation for resource kinds
    // that do not yet have a format-specific importer in SnapshotAssetLoader.
    struct SnapshotGenericDependencyIdentity final
    {
        std::string resourceType;
        std::string assetId;
        std::string variant;
    };

    struct SnapshotGenericDependencyEdge final
    {
        SnapshotGenericDependencyIdentity parent;
        SnapshotGenericDependencyIdentity dependency;
    };

    struct SnapshotDependencyGraphLimits final
    {
        std::size_t maxNodes = 4096;
        std::size_t maxDepth = 64;
    };

    struct SnapshotGenericDependencyGraph final
    {
        SnapshotGenericDependencyIdentity root;
        std::vector<SnapshotGenericDependencyIdentity> nodes;
        std::vector<SnapshotGenericDependencyEdge> edges;
        std::string error;
        [[nodiscard]] bool Valid() const noexcept { return error.empty(); }
    };

    using SnapshotGenericDependencyDiscoverer = std::function<bool(
        const SnapshotGenericDependencyIdentity& parent,
        std::vector<SnapshotGenericDependencyIdentity>& dependencies,
        std::string& error)>;

    class SnapshotGenericDependencyGraphBuilder final
    {
    public:
        // Recursively expands arbitrary resource families through a caller-supplied
        // source adapter. The builder owns traversal, deduplication, cycle detection,
        // and depth/node limits; adapters own only dependency discovery.
        [[nodiscard]] static SnapshotGenericDependencyGraph Build(
            SnapshotGenericDependencyIdentity root,
            const SnapshotGenericDependencyDiscoverer& discoverer,
            const SnapshotDependencyGraphLimits& limits = {});
    };

    struct SnapshotAssetDependencyGraph final
    {
        // Generation captured from the exact immutable registry snapshot used to build this graph.
        // Kept even for graphs with no dependencies, where node revisions alone cannot identify it.
        std::uint64_t snapshotGeneration = 0;
        std::vector<SnapshotDependencyNode> nodes;
        SnapshotGenericDependencyIdentity root;
        std::vector<SnapshotMaterialBinding> materialBindings;
        std::vector<SnapshotDependencyEdge> edges;
        // Canonical generic topology shared by all resource families. Typed nodes
        // above carry the payload adapters currently supported by this runtime.
        std::vector<SnapshotGenericDependencyIdentity> genericNodes;
        std::vector<SnapshotGenericDependencyEdge> genericEdges;
        std::string error;

        [[nodiscard]] bool Valid() const noexcept { return error.empty(); }
        [[nodiscard]] const SnapshotDependencyNode* Find(
            SnapshotAssetKind kind, const std::string& assetId,
            const std::string& variant = {}) const noexcept;
        [[nodiscard]] static bool ValidateGenericTopology(
            const std::vector<SnapshotGenericDependencyEdge>& edges,
            const SnapshotDependencyGraphLimits& limits, std::string& error);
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
            const Project::AssetImport::ImportLimits& limits = {},
            const std::string& materialVariant = {});
    };
}
