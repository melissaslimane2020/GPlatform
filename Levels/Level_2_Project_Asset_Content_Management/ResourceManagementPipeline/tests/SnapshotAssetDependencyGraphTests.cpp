#include "GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp"
#include "GPlatform/Renderer/SnapshotAssetLoader.hpp"

#include <cassert>
#include <filesystem>
#include <future>
#include <fstream>
#include <memory>
#include <string>

using namespace GPlatform::Project;
using namespace GPlatform::Resources;

namespace
{
    void WriteFile(const std::filesystem::path& path, const std::string& contents)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        assert(output);
        output << contents;
        assert(output.good());
    }

    std::shared_ptr<AssetRegistrySnapshot> MakeSnapshot()
    {
        auto snapshot = std::make_shared<AssetRegistrySnapshot>();
        snapshot->generation = 9;
        snapshot->assets = {
            {"mesh-id", "Assets/mesh.obj", AssetType::Model, 128, 1},
            {"material-id", "Assets/materials/main.mtl", AssetType::Material, 96, 1},
            {"texture-id", "Assets/textures/shared.png", AssetType::Texture, 64, 1}
        };
        for (std::size_t i = 0; i < snapshot->assets.size(); ++i)
        {
            const auto& record = snapshot->assets[i];
            snapshot->byId.emplace(record.id, i);
            snapshot->byPath.emplace(record.relativePath.lexically_normal().generic_wstring(), i);
        }
        return snapshot;
    }
}

int main()
{
    const auto root = std::filesystem::temp_directory_path() / L"GPlatformDependencyGraphTests";
    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    WriteFile(root / L"Assets" / L"mesh.obj", "# dependency graph fixture\n");
    WriteFile(root / L"Assets" / L"materials" / L"main.mtl",
        "newmtl First\nKd 1 1 1\nmap_Kd ../textures/shared.png\n"
        "newmtl Second\nKd 0.5 0.5 0.5\nmap_Kd ../textures/shared.png\n");
    WriteFile(root / L"Assets" / L"textures" / L"shared.png", "fixture");

    auto snapshot = MakeSnapshot();
    const auto* meshRecord = snapshot->FindById("mesh-id");
    assert(meshRecord);

    MeshAsset mesh;
    mesh.materialLibraryPaths.emplace_back(L"materials/main.mtl");
    MaterialDefinition firstMaterial;
    firstMaterial.name = "First";
    mesh.materials.push_back(firstMaterial);
    MaterialDefinition secondMaterial;
    secondMaterial.name = "Second";
    mesh.materials.push_back(secondMaterial);
    const auto graph = SnapshotAssetDependencyGraphBuilder::BuildMesh(
        snapshot, root, *meshRecord, mesh);
    assert(graph.Valid());
    assert(graph.snapshotGeneration == snapshot->generation);

    // A copied/stale record must never be combined with a newer immutable snapshot.
    auto staleMeshRecord = *meshRecord;
    ++staleMeshRecord.modifiedTime;
    const auto staleMeshGraph = SnapshotAssetDependencyGraphBuilder::BuildMesh(
        snapshot, root, staleMeshRecord, mesh);
    assert(!staleMeshGraph.Valid());
    assert(staleMeshGraph.error.find("snapshot") != std::string::npos);

    auto staleMaterialRecord = *snapshot->FindById("material-id");
    ++staleMaterialRecord.sizeBytes;
    const auto staleMaterialGraph = SnapshotAssetDependencyGraphBuilder::BuildMaterial(
        snapshot, root, staleMaterialRecord);
    assert(!staleMaterialGraph.Valid());
    assert(staleMaterialGraph.error.find("snapshot") != std::string::npos);

    // Simulate overlapping registry publications: both workers retain their own
    // immutable generation while the caller advances to a newer snapshot.
    auto generation10 = std::make_shared<AssetRegistrySnapshot>(*snapshot);
    generation10->generation = 10;
    auto generation11 = std::make_shared<AssetRegistrySnapshot>(*snapshot);
    generation11->generation = 11;
    auto buildGeneration10 = std::async(std::launch::async, [generation10, &root, &mesh]()
    {
        return SnapshotAssetDependencyGraphBuilder::BuildMesh(
            generation10, root, *generation10->FindById("mesh-id"), mesh);
    });
    auto buildGeneration11 = std::async(std::launch::async, [generation11, &root, &mesh]()
    {
        return SnapshotAssetDependencyGraphBuilder::BuildMesh(
            generation11, root, *generation11->FindById("mesh-id"), mesh);
    });
    const auto concurrentGraph10 = buildGeneration10.get();
    const auto concurrentGraph11 = buildGeneration11.get();
    assert(concurrentGraph10.Valid() && concurrentGraph11.Valid());
    assert(concurrentGraph10.snapshotGeneration == 10);
    assert(concurrentGraph11.snapshotGeneration == 11);
    for (const auto& node : concurrentGraph10.nodes)
        assert(node.assetRevision == 10);
    for (const auto& node : concurrentGraph11.nodes)
        assert(node.assetRevision == 11);
    assert(graph.nodes.size() == 3);
    assert(graph.edges.size() == 4);
    assert(graph.genericEdges.size() == 4);
    assert(graph.genericNodes.size() == 4);
    assert(graph.Find(SnapshotAssetKind::Material, "material-id", "First"));
    assert(graph.Find(SnapshotAssetKind::Material, "material-id", "Second"));
    assert(graph.Find(SnapshotAssetKind::Texture, "texture-id"));

    const auto* materialRecord = snapshot->FindById("material-id");
    assert(materialRecord);
    const auto materialGraph = SnapshotAssetDependencyGraphBuilder::BuildMaterial(
        snapshot, root, *materialRecord);
    assert(materialGraph.Valid());
    assert(materialGraph.nodes.size() == 1);
    assert(materialGraph.Find(SnapshotAssetKind::Texture, "texture-id"));

    auto missingTexture = std::make_shared<AssetRegistrySnapshot>(*snapshot);
    missingTexture->assets.pop_back();
    missingTexture->byId.erase("texture-id");
    missingTexture->byPath.erase(std::filesystem::path(L"Assets/textures/shared.png")
        .lexically_normal().generic_wstring());
    const auto missingGraph = SnapshotAssetDependencyGraphBuilder::BuildMesh(
        missingTexture, root, *missingTexture->FindById("mesh-id"), mesh);
    assert(!missingGraph.Valid());

    // Importer-produced Interchange materials become independently cacheable
    // nodes with stable parent-scoped IDs; embedded image bytes become a child node.
    MeshAsset interchangeMesh;
    MaterialDefinition embeddedMaterial;
    embeddedMaterial.name = "EmbeddedPaint";
    embeddedMaterial.diffuseColor = {0.25f, 0.5f, 0.75f};
    auto embeddedTexture = std::make_shared<TextureAsset>();
    embeddedTexture->width = 1;
    embeddedTexture->height = 1;
    embeddedTexture->rgba8 = {10, 20, 30, 255};
    embeddedMaterial.embeddedDiffuseTexture = embeddedTexture;
    interchangeMesh.materials.push_back(embeddedMaterial);
    const auto embeddedGraph = SnapshotAssetDependencyGraphBuilder::BuildMesh(
        snapshot, root, *meshRecord, interchangeMesh);
    assert(embeddedGraph.Valid());
    assert(embeddedGraph.nodes.size() == 2);
    assert(embeddedGraph.edges.size() == 2);
    assert(embeddedGraph.genericNodes.size() == 3);
    assert(embeddedGraph.genericEdges.size() == 2);
    const auto* embeddedMaterialNode = embeddedGraph.Find(
        SnapshotAssetKind::Material, "embedded-material:mesh-id:0", "embedded");
    const auto* embeddedTextureNode = embeddedGraph.Find(
        SnapshotAssetKind::Texture, "embedded-texture:mesh-id:0", "embedded");
    assert(embeddedMaterialNode && embeddedMaterialNode->embeddedMaterial);
    assert(embeddedTextureNode && embeddedTextureNode->embeddedTexture);
    assert(embeddedMaterialNode->embeddedMaterial->diffuseTextureAssetId ==
        "embedded-texture:mesh-id:0");
    assert(embeddedGraph.materialBindings.size() == 1);
    assert(embeddedGraph.materialBindings.front().materialAssetId ==
        "embedded-material:mesh-id:0");
    const auto loadedEmbeddedMaterial = SnapshotAssetLoader::LoadEmbedded(*embeddedMaterialNode);
    const auto loadedEmbeddedTexture = SnapshotAssetLoader::LoadEmbedded(*embeddedTextureNode);
    assert(loadedEmbeddedMaterial && loadedEmbeddedTexture);
    const auto* materialPayload = std::get_if<
        std::shared_ptr<const MaterialDefinition>>(&loadedEmbeddedMaterial->value);
    const auto* texturePayload = std::get_if<
        std::shared_ptr<const TextureAsset>>(&loadedEmbeddedTexture->value);
    assert(materialPayload && *materialPayload);
    assert(texturePayload && *texturePayload);
    assert((*materialPayload)->diffuseTextureAssetId == "embedded-texture:mesh-id:0");
    std::stop_source embeddedCancellation;
    embeddedCancellation.request_stop();
    assert(!SnapshotAssetLoader::LoadEmbedded(*embeddedMaterialNode,
        embeddedCancellation.get_token()));

    // Generic topology accepts arbitrary resource families, rejects cycles,
    // and enforces traversal depth and node-count limits.
    const SnapshotGenericDependencyIdentity meshNode{"mesh", "mesh-a", {}};
    const SnapshotGenericDependencyIdentity shaderNode{"shader", "shader-a", "spirv"};
    const SnapshotGenericDependencyIdentity textureNode{"texture", "texture-a", "rgba8"};
    std::string topologyError;
    const std::vector<SnapshotGenericDependencyEdge> acyclicTopology{
        {meshNode, shaderNode}, {shaderNode, textureNode}};
    assert(SnapshotAssetDependencyGraph::ValidateGenericTopology(
        acyclicTopology, {8, 3}, topologyError));
    const std::vector<SnapshotGenericDependencyEdge> cyclicTopology{
        {meshNode, shaderNode}, {shaderNode, textureNode}, {textureNode, meshNode}};
    assert(!SnapshotAssetDependencyGraph::ValidateGenericTopology(
        cyclicTopology, {8, 8}, topologyError));
    assert(topologyError.find("cycle") != std::string::npos);
    assert(!SnapshotAssetDependencyGraph::ValidateGenericTopology(
        acyclicTopology, {8, 1}, topologyError));
    assert(topologyError.find("depth") != std::string::npos);
    assert(!SnapshotAssetDependencyGraph::ValidateGenericTopology(
        acyclicTopology, {2, 8}, topologyError));
    assert(topologyError.find("node-count") != std::string::npos);

    // Recursive discovery is resource-family agnostic. A shared texture is
    // expanded once even when two different material nodes reference it.
    const SnapshotGenericDependencyIdentity genericRoot{"mesh", "generic-root", {}};
    const SnapshotGenericDependencyIdentity genericMaterialA{"material", "generic-material-a", {}};
    const SnapshotGenericDependencyIdentity genericMaterialB{"material", "generic-material-b", {}};
    const SnapshotGenericDependencyIdentity genericTexture{"texture", "generic-texture", "rgba8"};
    const SnapshotGenericDependencyIdentity genericShader{"shader", "generic-shader", "dxil"};
    const SnapshotGenericDependencyIdentity genericAudio{"audio", "generic-audio", "stream"};
    const auto genericDiscoverer = [&](const SnapshotGenericDependencyIdentity& parent,
        std::vector<SnapshotGenericDependencyIdentity>& dependencies, std::string&)
    {
        if (parent.assetId == "generic-root")
            dependencies = {genericMaterialA, genericMaterialB};
        else if (parent.assetId == "generic-material-a" || parent.assetId == "generic-material-b")
            dependencies = {genericTexture};
        else if (parent.assetId == "generic-texture")
            dependencies = {genericShader};
        else if (parent.assetId == "generic-shader")
            dependencies = {genericAudio};
        return true;
    };
    const auto genericGraph = SnapshotGenericDependencyGraphBuilder::Build(
        genericRoot, genericDiscoverer, {8, 4});
    assert(genericGraph.Valid());
    assert(genericGraph.nodes.size() == 6);
    assert(genericGraph.edges.size() == 6);

    const auto cyclicDiscoverer = [&](const SnapshotGenericDependencyIdentity& parent,
        std::vector<SnapshotGenericDependencyIdentity>& dependencies, std::string& error)
    {
        if (parent.assetId == "generic-audio")
        {
            dependencies = {genericRoot};
            return true;
        }
        return genericDiscoverer(parent, dependencies, error);
    };
    const auto cyclicGenericGraph = SnapshotGenericDependencyGraphBuilder::Build(
        genericRoot, cyclicDiscoverer, {8, 8});
    assert(!cyclicGenericGraph.Valid());
    assert(cyclicGenericGraph.error.find("cycle") != std::string::npos);
    const auto deepGenericGraph = SnapshotGenericDependencyGraphBuilder::Build(
        genericRoot, genericDiscoverer, {8, 3});
    assert(!deepGenericGraph.Valid());
    assert(deepGenericGraph.error.find("depth") != std::string::npos);
    const auto largeGenericGraph = SnapshotGenericDependencyGraphBuilder::Build(
        genericRoot, genericDiscoverer, {5, 8});
    assert(!largeGenericGraph.Valid());
    assert(largeGenericGraph.error.find("node-count") != std::string::npos);

    // A shared node reached through a longer second path must still enforce
    // the longest root-to-leaf depth, even if that node was expanded earlier.
    const SnapshotGenericDependencyIdentity depthRoot{"mesh", "depth-root", {}};
    const SnapshotGenericDependencyIdentity shortParent{"material", "short-parent", {}};
    const SnapshotGenericDependencyIdentity longParent{"material", "long-parent", {}};
    const SnapshotGenericDependencyIdentity longMiddle{"shader", "long-middle", {}};
    const SnapshotGenericDependencyIdentity sharedNode{"texture", "depth-shared", {}};
    const SnapshotGenericDependencyIdentity leafNode{"audio", "depth-leaf", {}};
    const auto sharedDepthDiscoverer = [&](const SnapshotGenericDependencyIdentity& parent,
        std::vector<SnapshotGenericDependencyIdentity>& dependencies, std::string&)
    {
        if (parent.assetId == "depth-root") dependencies = {shortParent, longParent};
        else if (parent.assetId == "short-parent") dependencies = {sharedNode};
        else if (parent.assetId == "long-parent") dependencies = {longMiddle};
        else if (parent.assetId == "long-middle") dependencies = {sharedNode};
        else if (parent.assetId == "depth-shared") dependencies = {leafNode};
        return true;
    };
    const auto sharedDepthGraph = SnapshotGenericDependencyGraphBuilder::Build(
        depthRoot, sharedDepthDiscoverer, {8, 3});
    assert(!sharedDepthGraph.Valid());
    assert(sharedDepthGraph.error.find("depth") != std::string::npos);

    AssetImport::ImportLimits limited{};
    limited.maxDependencies = 1;
    const auto limitedGraph = SnapshotAssetDependencyGraphBuilder::BuildMesh(
        snapshot, root, *meshRecord, mesh, limited);
    assert(!limitedGraph.Valid());

    std::filesystem::remove_all(root, cleanupError);
    return 0;
}
