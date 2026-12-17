#include "GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace GPlatform::Resources
{
    namespace
    {
        std::string NodeKey(SnapshotAssetKind kind, const std::string& id, const std::string& variant = {})
        {
            const char prefix = kind == SnapshotAssetKind::Mesh ? 'M' :
                (kind == SnapshotAssetKind::Material ? 'A' : 'T');
            return std::string(1, prefix) + ':' + id + ':' + variant;
        }

        bool ResolveIndexedDependency(
            const Project::AssetRegistrySnapshot& snapshot,
            Project::AssetImport::SecureAssetPathResolver& resolver,
            const std::filesystem::path& ownerPath,
            const std::filesystem::path& reference,
            Project::AssetType expectedType,
            const Project::AssetImport::ImportLimits& limits,
            const Project::AssetRecord*& record,
            std::filesystem::path& absolutePath,
            std::string& error)
        {
            if (ownerPath.empty() || reference.empty())
            {
                error = "Dependency owner path or reference is empty.";
                return false;
            }

            auto relativeReference = reference;
            if (relativeReference.is_absolute() || relativeReference.has_root_name() ||
                relativeReference.has_root_directory())
                relativeReference = relativeReference.lexically_relative(ownerPath.parent_path());
            if (relativeReference.empty() || relativeReference.is_absolute())
            {
                error = "Dependency path cannot be made relative to its owner.";
                return false;
            }

            Project::AssetImport::ResolvedAssetFile resolved;
            Project::AssetImport::ImportDiagnostic diagnostic;
            if (!resolver.ResolveDependencyFile(ownerPath, relativeReference, limits, resolved, diagnostic))
            {
                error = diagnostic.message.empty() ? "Dependency path was rejected by the project sandbox."
                    : diagnostic.message;
                return false;
            }

            const auto projectRelative = resolved.absolutePath.lexically_relative(resolver.ProjectRoot());
            if (projectRelative.empty() || projectRelative.is_absolute())
            {
                error = "Resolved dependency is not relative to the project root.";
                return false;
            }
            record = snapshot.FindByPath(projectRelative);
            if (!record)
            {
                error = "Resolved dependency is not indexed in the immutable asset registry snapshot.";
                return false;
            }
            if (record->type != expectedType)
            {
                error = "Indexed dependency has an unexpected asset type.";
                return false;
            }
            absolutePath = std::move(resolved.absolutePath);
            return true;
        }

        struct Builder
        {
            SnapshotAssetDependencyGraph graph;
            std::unordered_map<std::string, std::size_t> nodeIndices;
            std::unordered_set<std::string> edgeKeys;
            std::shared_ptr<const Project::AssetRegistrySnapshot> snapshot;
            Project::AssetImport::SecureAssetPathResolver resolver;
            const Project::AssetImport::ImportLimits& limits;
            std::uint32_t dependencyCount = 0;

            Builder(std::shared_ptr<const Project::AssetRegistrySnapshot> value,
                const std::filesystem::path& root, const Project::AssetImport::ImportLimits& importLimits)
                : snapshot(std::move(value)), resolver(root), limits(importLimits) {}

            bool AddNode(const Project::AssetRecord& record, SnapshotAssetKind kind,
                const std::string& variant = {})
            {
                const auto key = NodeKey(kind, record.id, variant);
                if (nodeIndices.contains(key)) return true;
                if (++dependencyCount > limits.maxDependencies)
                {
                    graph.error = "Dependency graph exceeds the configured dependency-count limit.";
                    return false;
                }
                nodeIndices.emplace(key, graph.nodes.size());
                graph.nodes.push_back({record.id, kind,
                    static_cast<std::uint64_t>(record.sizeBytes), snapshot->generation, variant});
                return true;
            }

            void AddEdge(const Project::AssetRecord& parent, SnapshotAssetKind parentKind,
                const Project::AssetRecord& dependency, SnapshotAssetKind dependencyKind,
                const std::string& parentVariant = {}, const std::string& dependencyVariant = {})
            {
                const auto edgeKey = NodeKey(parentKind, parent.id, parentVariant) + "->" +
                    NodeKey(dependencyKind, dependency.id, dependencyVariant);
                if (edgeKeys.insert(edgeKey).second)
                    graph.edges.push_back({parent.id, parentKind, parentVariant,
                        dependency.id, dependencyKind, dependencyVariant});
            }

            bool AddTexture(const Project::AssetRecord& parent, SnapshotAssetKind parentKind,
                const std::filesystem::path& ownerPath, const std::filesystem::path& textureReference,
                std::string& textureAssetId, const std::string& parentVariant = {})
            {
                const Project::AssetRecord* textureRecord = nullptr;
                std::filesystem::path texturePath;
                if (!ResolveIndexedDependency(*snapshot, resolver, ownerPath, textureReference,
                    Project::AssetType::Texture, limits, textureRecord, texturePath, graph.error))
                    return false;
                if (!AddNode(*textureRecord, SnapshotAssetKind::Texture)) return false;
                AddEdge(parent, parentKind, *textureRecord, SnapshotAssetKind::Texture, parentVariant);
                textureAssetId = textureRecord->id;
                return true;
            }

            SnapshotMaterialBinding& BindingFor(const std::string& materialName)
            {
                const auto found = std::find_if(graph.materialBindings.begin(), graph.materialBindings.end(),
                    [&](const SnapshotMaterialBinding& value) { return value.materialName == materialName; });
                if (found != graph.materialBindings.end()) return *found;
                graph.materialBindings.push_back({materialName, {}, {}, {}});
                return graph.materialBindings.back();
            }

            bool AddMaterialLibrary(const Project::AssetRecord& meshRecord,
                const Project::MeshAsset& mesh, const std::filesystem::path& meshPath,
                const std::filesystem::path& libraryReference)
            {
                const Project::AssetRecord* materialRecord = nullptr;
                std::filesystem::path libraryPath;
                if (!ResolveIndexedDependency(*snapshot, resolver, meshPath, libraryReference,
                    Project::AssetType::Material, limits, materialRecord, libraryPath, graph.error))
                    return false;
                (void)libraryPath;
                // This parse runs on the cache worker. Every named MTL material receives
                // its own cache variant while all variants share the same indexed source file.
                auto library = Project::AssetPipeline::ImportMtlLibrary(libraryPath, limits);
                if (!library)
                {
                    graph.error = "Material library could not be parsed while discovering dependencies.";
                    return false;
                }
                for (const auto& material : library->materials)
                {
                    const bool referencedByMesh = std::any_of(mesh.materials.begin(), mesh.materials.end(),
                        [&](const Project::MaterialDefinition& value) { return value.name == material.name; });
                    if (!referencedByMesh) continue;
                    if (!AddNode(*materialRecord, SnapshotAssetKind::Material, material.name)) return false;
                    AddEdge(meshRecord, SnapshotAssetKind::Mesh, *materialRecord,
                        SnapshotAssetKind::Material, {}, material.name);
                    auto& binding = BindingFor(material.name);
                    if (!binding.materialAssetId.empty() &&
                        (binding.materialAssetId != materialRecord->id ||
                            binding.materialVariant != material.name))
                    {
                        graph.error = "Two material libraries define the same material name for one mesh.";
                        return false;
                    }
                    binding.materialAssetId = materialRecord->id;
                    binding.materialVariant = material.name;
                    if (!material.diffuseTexture.empty() &&
                        !AddTexture(*materialRecord, SnapshotAssetKind::Material,
                            libraryPath, material.diffuseTexture, binding.textureAssetId, material.name))
                        return false;
                }
                return true;
            }

            bool AddMaterialSource(const Project::AssetRecord& meshRecord,
                const std::filesystem::path& meshPath, const Project::MaterialDefinition& material)
            {
                auto& binding = BindingFor(material.name);
                if (!material.sourcePath.empty())
                {
                    const Project::AssetRecord* materialRecord = nullptr;
                    std::filesystem::path materialPath;
                    if (!ResolveIndexedDependency(*snapshot, resolver, meshPath, material.sourcePath,
                        Project::AssetType::Material, limits, materialRecord, materialPath, graph.error))
                        return false;
                    if (!AddNode(*materialRecord, SnapshotAssetKind::Material, material.name)) return false;
                    AddEdge(meshRecord, SnapshotAssetKind::Mesh, *materialRecord,
                        SnapshotAssetKind::Material, {}, material.name);
                    binding.materialAssetId = materialRecord->id;
                    binding.materialVariant = material.name;
                    if (!material.diffuseTexture.empty() &&
                        !AddTexture(*materialRecord, SnapshotAssetKind::Material,
                            materialPath, material.diffuseTexture, binding.textureAssetId, material.name))
                        return false;
                }
                else if (!material.diffuseTexture.empty())
                {
                    if (!AddTexture(meshRecord, SnapshotAssetKind::Mesh,
                        meshPath, material.diffuseTexture, binding.textureAssetId))
                        return false;
                }
                return true;
            }
        };
    }

    const SnapshotDependencyNode* SnapshotAssetDependencyGraph::Find(
        SnapshotAssetKind kind, const std::string& assetId, const std::string& variant) const noexcept
    {
        const auto found = std::find_if(nodes.begin(), nodes.end(),
            [&](const SnapshotDependencyNode& node)
            { return node.kind == kind && node.assetId == assetId && node.variant == variant; });
        return found == nodes.end() ? nullptr : &*found;
    }

    SnapshotAssetDependencyGraph SnapshotAssetDependencyGraphBuilder::BuildMesh(
        std::shared_ptr<const Project::AssetRegistrySnapshot> snapshot,
        const std::filesystem::path& projectRoot, const Project::AssetRecord& meshRecord,
        const Project::MeshAsset& mesh, const Project::AssetImport::ImportLimits& limits)
    {
        Builder builder(std::move(snapshot), projectRoot, limits);
        if (!builder.snapshot || projectRoot.empty() || meshRecord.id.empty() ||
            (meshRecord.type != Project::AssetType::Model &&
                meshRecord.type != Project::AssetType::NativeMesh))
        {
            builder.graph.error = "Invalid snapshot, project root, or mesh registry record.";
            return std::move(builder.graph);
        }

        Project::AssetImport::ResolvedAssetFile resolvedMesh;
        Project::AssetImport::ImportDiagnostic diagnostic;
        if (!builder.resolver.ResolveProjectFile(meshRecord.relativePath, limits, resolvedMesh, diagnostic))
        {
            builder.graph.error = diagnostic.message.empty() ? "Mesh source path could not be resolved."
                : diagnostic.message;
            return std::move(builder.graph);
        }

        for (const auto& libraryPath : mesh.materialLibraryPaths)
            if (!builder.AddMaterialLibrary(meshRecord, mesh, resolvedMesh.absolutePath, libraryPath))
                return std::move(builder.graph);

        for (const auto& material : mesh.materials)
            if (!builder.AddMaterialSource(meshRecord, resolvedMesh.absolutePath, material))
                return std::move(builder.graph);

        if (!mesh.materialLibraryPaths.empty())
        {
            for (const auto& material : mesh.materials)
            {
                const auto binding = std::find_if(builder.graph.materialBindings.begin(),
                    builder.graph.materialBindings.end(), [&](const SnapshotMaterialBinding& value)
                    { return value.materialName == material.name; });
                if (binding == builder.graph.materialBindings.end() || binding->materialAssetId.empty())
                {
                    builder.graph.error = "A mesh material name is missing from its indexed MTL libraries.";
                    return std::move(builder.graph);
                }
            }
        }

        return std::move(builder.graph);
    }

    SnapshotAssetDependencyGraph SnapshotAssetDependencyGraphBuilder::BuildMaterial(
        std::shared_ptr<const Project::AssetRegistrySnapshot> snapshot,
        const std::filesystem::path& projectRoot, const Project::AssetRecord& materialRecord,
        const Project::AssetImport::ImportLimits& limits, const std::string& materialVariant)
    {
        Builder builder(std::move(snapshot), projectRoot, limits);
        if (!builder.snapshot || projectRoot.empty() || materialRecord.id.empty() ||
            materialRecord.type != Project::AssetType::Material)
        {
            builder.graph.error = "Invalid snapshot, project root, or material registry record.";
            return std::move(builder.graph);
        }

        Project::AssetImport::ResolvedAssetFile resolvedMaterial;
        Project::AssetImport::ImportDiagnostic diagnostic;
        if (!builder.resolver.ResolveProjectFile(materialRecord.relativePath, limits,
            resolvedMaterial, diagnostic))
        {
            builder.graph.error = diagnostic.message.empty() ? "Material source path could not be resolved."
                : diagnostic.message;
            return std::move(builder.graph);
        }

        auto material = Project::AssetPipeline::ImportMtl(resolvedMaterial.absolutePath, materialVariant);
        if (!material)
        {
            builder.graph.error = "Material source could not be parsed while building its dependency graph.";
            return std::move(builder.graph);
        }

        auto& binding = builder.BindingFor(material->name);
        binding.materialAssetId = materialRecord.id;
        binding.materialVariant = materialVariant;
        if (!material->diffuseTexture.empty() &&
            !builder.AddTexture(materialRecord, SnapshotAssetKind::Material,
                resolvedMaterial.absolutePath, material->diffuseTexture, binding.textureAssetId, materialVariant))
            return std::move(builder.graph);
        return std::move(builder.graph);
    }
}
