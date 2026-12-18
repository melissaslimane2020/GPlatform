#include "GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp"

#include <algorithm>
#include <exception>
#include <functional>
#include <queue>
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

        std::string GenericNodeKey(const SnapshotGenericDependencyIdentity& identity)
        {
            return std::to_string(identity.resourceType.size()) + "#" + identity.resourceType +
                std::to_string(identity.assetId.size()) + "#" + identity.assetId +
                std::to_string(identity.variant.size()) + "#" + identity.variant;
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


        bool MatchesSnapshotRecord(
            const Project::AssetRegistrySnapshot& snapshot,
            const Project::AssetRecord& supplied,
            const Project::AssetType expectedType)
        {
            if (supplied.id.empty() || supplied.type != expectedType) return false;
            const auto* indexed = snapshot.FindById(supplied.id);
            return indexed &&
                indexed->relativePath.lexically_normal() == supplied.relativePath.lexically_normal() &&
                indexed->type == supplied.type &&
                indexed->sizeBytes == supplied.sizeBytes &&
                indexed->modifiedTime == supplied.modifiedTime;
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
                : snapshot(std::move(value)), resolver(root), limits(importLimits)
            {
                graph.snapshotGeneration = snapshot ? snapshot->generation : 0;
            }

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
                    static_cast<std::uint64_t>(record.sizeBytes), graph.snapshotGeneration, variant});
                return true;
            }

            void AddEdge(const Project::AssetRecord& parent, SnapshotAssetKind parentKind,
                const Project::AssetRecord& dependency, SnapshotAssetKind dependencyKind,
                const std::string& parentVariant = {}, const std::string& dependencyVariant = {})
            {
                AddEdge(parent.id, parentKind, dependency.id, dependencyKind,
                    parentVariant, dependencyVariant);
            }

            void AddEdge(const std::string& parentId, SnapshotAssetKind parentKind,
                const std::string& dependencyId, SnapshotAssetKind dependencyKind,
                const std::string& parentVariant = {}, const std::string& dependencyVariant = {})
            {
                const auto edgeKey = NodeKey(parentKind, parentId, parentVariant) + "->" +
                    NodeKey(dependencyKind, dependencyId, dependencyVariant);
                if (edgeKeys.insert(edgeKey).second)
                    graph.edges.push_back({parentId, parentKind, parentVariant,
                        dependencyId, dependencyKind, dependencyVariant});
            }

            bool AddEmbeddedMaterial(const Project::AssetRecord& meshRecord,
                const std::filesystem::path& meshPath, const Project::MaterialDefinition& source,
                const std::size_t materialIndex)
            {
                if (source.name.empty())
                {
                    graph.error = "An embedded Interchange material has no stable source name.";
                    return false;
                }
                if (std::any_of(graph.materialBindings.begin(), graph.materialBindings.end(),
                    [&](const SnapshotMaterialBinding& value) { return value.materialName == source.name; }))
                {
                    graph.error = "Embedded Interchange material names must be unique within a mesh.";
                    return false;
                }

                const auto materialId = "embedded-material:" + meshRecord.id + ":" +
                    std::to_string(materialIndex);
                auto material = std::make_shared<Project::MaterialDefinition>(source);
                material->materialAssetId = materialId;
                material->materialAssetVariant = "embedded";
                material->sourcePath = meshPath;
                material->embeddedDiffuseTexture.reset();
                material->diffuseTextureAssetId.clear();
                SnapshotDependencyNode materialNode{materialId, SnapshotAssetKind::Material,
                    static_cast<std::uint64_t>(sizeof(Project::MaterialDefinition) + source.name.size()),
                    snapshot->generation, "embedded"};
                materialNode.embeddedMaterial = std::move(material);
                graph.nodes.push_back(std::move(materialNode));
                const auto materialNodeIndex = graph.nodes.size() - 1;
                if (++dependencyCount > limits.maxDependencies)
                {
                    graph.error = "Dependency graph exceeds the configured dependency-count limit.";
                    return false;
                }
                nodeIndices.emplace(NodeKey(SnapshotAssetKind::Material, materialId, "embedded"),
                    graph.nodes.size() - 1);
                AddEdge(meshRecord.id, SnapshotAssetKind::Mesh, materialId,
                    SnapshotAssetKind::Material, {}, "embedded");

                auto& binding = BindingFor(source.name);
                binding.materialAssetId = materialId;
                binding.materialVariant = "embedded";

                if (source.embeddedDiffuseTexture)
                {
                    const auto textureId = "embedded-texture:" + meshRecord.id + ":" +
                        std::to_string(materialIndex);
                    SnapshotDependencyNode textureNode{textureId, SnapshotAssetKind::Texture,
                        static_cast<std::uint64_t>(source.embeddedDiffuseTexture->rgba8.size()),
                        snapshot->generation, "embedded"};
                    textureNode.embeddedTexture = source.embeddedDiffuseTexture;
                    graph.nodes.push_back(std::move(textureNode));
                    if (++dependencyCount > limits.maxDependencies)
                    {
                        graph.error = "Dependency graph exceeds the configured dependency-count limit.";
                        return false;
                    }
                    nodeIndices.emplace(NodeKey(SnapshotAssetKind::Texture, textureId, "embedded"),
                        graph.nodes.size() - 1);
                    AddEdge(materialId, SnapshotAssetKind::Material, textureId,
                        SnapshotAssetKind::Texture, "embedded", "embedded");
                    binding.textureAssetId = textureId;
                    auto copy = std::make_shared<Project::MaterialDefinition>(
                        *graph.nodes[materialNodeIndex].embeddedMaterial);
                    copy->diffuseTextureAssetId = textureId;
                    graph.nodes[materialNodeIndex].embeddedMaterial = std::move(copy);
                }
                else if (!source.diffuseTexture.empty())
                {
                    if (!AddTexture(meshRecord, SnapshotAssetKind::Mesh, meshPath,
                        source.diffuseTexture, binding.textureAssetId))
                        return false;
                    AddEdge(materialId, SnapshotAssetKind::Material, binding.textureAssetId,
                        SnapshotAssetKind::Texture, "embedded");
                    auto copy = std::make_shared<Project::MaterialDefinition>(
                        *graph.nodes[materialNodeIndex].embeddedMaterial);
                    copy->diffuseTextureAssetId = binding.textureAssetId;
                    graph.nodes[materialNodeIndex].embeddedMaterial = std::move(copy);
                }
                return true;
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

        bool PopulateGenericTopology(SnapshotAssetDependencyGraph& graph,
            SnapshotGenericDependencyIdentity root,
            const std::size_t maxNodes, const std::size_t maxDepth)
        {
            const auto typeName = [](SnapshotAssetKind kind)
            {
                switch (kind)
                {
                case SnapshotAssetKind::Mesh: return "mesh";
                case SnapshotAssetKind::Material: return "material";
                case SnapshotAssetKind::Texture: return "texture";
                }
                return "unknown";
            };
            std::unordered_set<std::string> identities;
            graph.root = std::move(root);
            graph.genericNodes.clear();
            graph.genericEdges.clear();
            graph.genericEdges.reserve(graph.edges.size());
            if (graph.root.resourceType.empty() || graph.root.assetId.empty())
            {
                graph.error = "Typed dependency graph root identity is invalid.";
                return false;
            }
            identities.insert(GenericNodeKey(graph.root));
            graph.genericNodes.push_back(graph.root);
            for (const auto& edge : graph.edges)
            {
                SnapshotGenericDependencyIdentity parent{
                    typeName(edge.parentKind), edge.parentAssetId, edge.parentVariant};
                SnapshotGenericDependencyIdentity dependency{
                    typeName(edge.dependencyKind), edge.dependencyAssetId, edge.dependencyVariant};
                const auto parentKey = GenericNodeKey(parent);
                const auto dependencyKey = GenericNodeKey(dependency);
                if (identities.insert(parentKey).second)
                    graph.genericNodes.push_back(parent);
                if (identities.insert(dependencyKey).second)
                    graph.genericNodes.push_back(dependency);
                graph.genericEdges.push_back({std::move(parent), std::move(dependency)});
            }
            if (graph.genericNodes.size() > maxNodes)
            {
                graph.error = "Dependency graph exceeds the configured node-count limit.";
                return false;
            }
            std::string topologyError;
            if (!SnapshotAssetDependencyGraph::ValidateGenericTopology(graph.genericEdges,
                {maxNodes, maxDepth}, topologyError))
            {
                graph.error = std::move(topologyError);
                return false;
            }
            return true;
        }
    }

    SnapshotGenericDependencyGraph SnapshotGenericDependencyGraphBuilder::Build(
        SnapshotGenericDependencyIdentity root,
        const SnapshotGenericDependencyDiscoverer& discoverer,
        const SnapshotDependencyGraphLimits& limits)
    {
        SnapshotGenericDependencyGraph graph;
        graph.root = std::move(root);
        if (graph.root.resourceType.empty() || graph.root.assetId.empty() || !discoverer)
        {
            graph.error = "Generic dependency graph requires a typed root identity and discoverer.";
            return graph;
        }
        if (limits.maxNodes == 0)
        {
            graph.error = "Generic dependency graph node limit must be greater than zero.";
            return graph;
        }

        std::unordered_map<std::string, std::uint8_t> colors;
        std::unordered_set<std::string> edgeKeys;
        std::function<bool(const SnapshotGenericDependencyIdentity&, std::size_t)> visit =
            [&](const SnapshotGenericDependencyIdentity& node, const std::size_t depth)
        {
            if (node.resourceType.empty() || node.assetId.empty())
            {
                graph.error = "Dependency discovery returned an identity with an empty type or asset ID.";
                return false;
            }
            if (depth > limits.maxDepth)
            {
                graph.error = "Generic dependency graph exceeds the configured maximum traversal depth.";
                return false;
            }
            const auto key = GenericNodeKey(node);
            auto& color = colors[key];
            if (color == 1)
            {
                graph.error = "Generic dependency graph contains a cycle.";
                return false;
            }
            if (color == 2) return true;
            if (graph.nodes.size() >= limits.maxNodes)
            {
                graph.error = "Generic dependency graph exceeds the configured node-count limit.";
                return false;
            }

            color = 1;
            graph.nodes.push_back(node);
            std::vector<SnapshotGenericDependencyIdentity> dependencies;
            try
            {
                if (!discoverer(node, dependencies, graph.error))
                {
                    if (graph.error.empty()) graph.error = "Generic dependency discovery failed.";
                    return false;
                }
            }
            catch (const std::exception& exception)
            {
                graph.error = std::string("Generic dependency discovery threw: ") + exception.what();
                return false;
            }
            catch (...)
            {
                graph.error = "Generic dependency discovery threw an unknown exception.";
                return false;
            }

            for (auto& dependency : dependencies)
            {
                const auto dependencyKey = GenericNodeKey(dependency);
                const auto edgeKey = key + "->" + dependencyKey;
                if (edgeKeys.insert(edgeKey).second)
                    graph.edges.push_back({node, dependency});
                if (!visit(dependency, depth + 1)) return false;
            }
            color = 2;
            return true;
        };

        if (visit(graph.root, 0))
        {
            std::string topologyError;
            if (!SnapshotAssetDependencyGraph::ValidateGenericTopology(
                graph.edges, limits, topologyError))
                graph.error = std::move(topologyError);
        }
        return graph;
    }

    bool SnapshotAssetDependencyGraph::ValidateGenericTopology(
        const std::vector<SnapshotGenericDependencyEdge>& edges,
        const SnapshotDependencyGraphLimits& limits, std::string& error)
    {
        error.clear();
        if (limits.maxNodes == 0)
        {
            error = "Dependency graph node limit must be greater than zero.";
            return false;
        }
        if (edges.empty()) return true;
        if (limits.maxDepth == 0)
        {
            error = "Dependency graph depth limit is zero but the graph contains edges.";
            return false;
        }
        std::unordered_map<std::string, std::vector<std::string>> adjacency;
        std::unordered_set<std::string> nodes;
        for (const auto& edge : edges)
        {
            if (edge.parent.resourceType.empty() || edge.parent.assetId.empty() ||
                edge.dependency.resourceType.empty() || edge.dependency.assetId.empty())
            {
                error = "Dependency graph contains an identity with an empty type or asset ID.";
                return false;
            }
            const auto parent = GenericNodeKey(edge.parent);
            const auto dependency = GenericNodeKey(edge.dependency);
            nodes.insert(parent);
            nodes.insert(dependency);
            if (nodes.size() > limits.maxNodes)
            {
                error = "Dependency graph exceeds the configured node-count limit.";
                return false;
            }
            adjacency[parent].push_back(dependency);
            adjacency.try_emplace(dependency);
        }
        std::unordered_map<std::string, std::size_t> incoming;
        for (const auto& node : nodes) incoming.emplace(node, 0);
        for (const auto& [parent, children] : adjacency)
        {
            (void)parent;
            for (const auto& child : children) ++incoming[child];
        }
        std::unordered_map<std::string, std::uint8_t> colors;
        std::function<bool(const std::string&, std::size_t)> visit =
            [&](const std::string& node, const std::size_t depth)
        {
            if (depth > limits.maxDepth)
            {
                error = "Dependency graph exceeds the configured maximum traversal depth.";
                return false;
            }
            auto& color = colors[node];
            if (color == 1)
            {
                error = "Dependency graph contains a cycle.";
                return false;
            }
            if (color == 2) return true;
            color = 1;
            const auto found = adjacency.find(node);
            if (found != adjacency.end())
                for (const auto& child : found->second)
                    if (!visit(child, depth + 1)) return false;
            color = 2;
            return true;
        };
        for (const auto& node : nodes)
            if (colors[node] == 0 && !visit(node, 0)) return false;

        // Kahn traversal computes the longest path, not merely the first DFS path,
        // so a shared node reached by both short and long paths cannot hide a depth violation.
        std::queue<std::string> ready;
        std::unordered_map<std::string, std::size_t> longestDepth;
        for (const auto& [node, degree] : incoming)
        {
            longestDepth.emplace(node, 0);
            if (degree == 0) ready.push(node);
        }
        while (!ready.empty())
        {
            auto node = std::move(ready.front());
            ready.pop();
            const auto found = adjacency.find(node);
            if (found == adjacency.end()) continue;
            for (const auto& child : found->second)
            {
                const auto childDepth = longestDepth[node] + 1;
                if (childDepth > limits.maxDepth)
                {
                    error = "Dependency graph exceeds the configured maximum traversal depth.";
                    return false;
                }
                longestDepth[child] = (std::max)(longestDepth[child], childDepth);
                auto& degree = incoming[child];
                if (degree > 0 && --degree == 0) ready.push(child);
            }
        }
        return true;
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
        if (!builder.snapshot || projectRoot.empty() ||
            (meshRecord.type != Project::AssetType::Model &&
                meshRecord.type != Project::AssetType::NativeMesh) ||
            !MatchesSnapshotRecord(*builder.snapshot, meshRecord, meshRecord.type))
        {
            builder.graph.error = "Mesh registry record does not match the immutable asset snapshot.";
            return std::move(builder.graph);
        }
        const auto* snapshotMeshRecord = builder.snapshot->FindById(meshRecord.id);

        Project::AssetImport::ResolvedAssetFile resolvedMesh;
        Project::AssetImport::ImportDiagnostic diagnostic;
        if (!builder.resolver.ResolveProjectFile(snapshotMeshRecord->relativePath, limits, resolvedMesh, diagnostic))
        {
            builder.graph.error = diagnostic.message.empty() ? "Mesh source path could not be resolved."
                : diagnostic.message;
            return std::move(builder.graph);
        }

        for (const auto& libraryPath : mesh.materialLibraryPaths)
            if (!builder.AddMaterialLibrary(*snapshotMeshRecord, mesh, resolvedMesh.absolutePath, libraryPath))
                return std::move(builder.graph);

        for (std::size_t materialIndex = 0; materialIndex < mesh.materials.size(); ++materialIndex)
        {
            const auto& material = mesh.materials[materialIndex];
            const bool embeddedInterchangeMaterial = material.sourcePath.empty() &&
                mesh.materialLibraryPaths.empty();
            const bool added = embeddedInterchangeMaterial
                ? builder.AddEmbeddedMaterial(*snapshotMeshRecord, resolvedMesh.absolutePath, material, materialIndex)
                : builder.AddMaterialSource(*snapshotMeshRecord, resolvedMesh.absolutePath, material);
            if (!added) return std::move(builder.graph);
        }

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

        (void)PopulateGenericTopology(builder.graph,
            {"mesh", snapshotMeshRecord->id, {}},
            static_cast<std::size_t>(limits.maxDependencies) + 1, 64);

        return std::move(builder.graph);
    }

    SnapshotAssetDependencyGraph SnapshotAssetDependencyGraphBuilder::BuildMaterial(
        std::shared_ptr<const Project::AssetRegistrySnapshot> snapshot,
        const std::filesystem::path& projectRoot, const Project::AssetRecord& materialRecord,
        const Project::AssetImport::ImportLimits& limits, const std::string& materialVariant)
    {
        Builder builder(std::move(snapshot), projectRoot, limits);
        if (!builder.snapshot || projectRoot.empty() ||
            !MatchesSnapshotRecord(*builder.snapshot, materialRecord, Project::AssetType::Material))
        {
            builder.graph.error = "Material registry record does not match the immutable asset snapshot.";
            return std::move(builder.graph);
        }
        const auto* snapshotMaterialRecord = builder.snapshot->FindById(materialRecord.id);

        Project::AssetImport::ResolvedAssetFile resolvedMaterial;
        Project::AssetImport::ImportDiagnostic diagnostic;
        if (!builder.resolver.ResolveProjectFile(snapshotMaterialRecord->relativePath, limits,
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
            !builder.AddTexture(*snapshotMaterialRecord, SnapshotAssetKind::Material,
                resolvedMaterial.absolutePath, material->diffuseTexture, binding.textureAssetId, materialVariant))
            return std::move(builder.graph);

        (void)PopulateGenericTopology(builder.graph,
            {"material", snapshotMaterialRecord->id, materialVariant},
            static_cast<std::size_t>(limits.maxDependencies) + 1, 64);
        return std::move(builder.graph);
    }
}
