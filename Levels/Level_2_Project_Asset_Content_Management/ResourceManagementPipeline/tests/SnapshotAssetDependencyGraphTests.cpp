#include "GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp"

#include <cassert>
#include <filesystem>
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
    assert(graph.nodes.size() == 3);
    assert(graph.edges.size() == 4);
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

    AssetImport::ImportLimits limited{};
    limited.maxDependencies = 1;
    const auto limitedGraph = SnapshotAssetDependencyGraphBuilder::BuildMesh(
        snapshot, root, *meshRecord, mesh, limited);
    assert(!limitedGraph.Valid());

    std::filesystem::remove_all(root, cleanupError);
    return 0;
}
