#include "GPlatform/Modeling/Geometry/Mesh.hpp"
#include "GPlatform/Modeling/Geometry/MeshSerializer.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
namespace { void Require(bool value) { if (!value) std::abort(); } }
int main()
{
    using namespace GPlatform::Modeling;
    const auto meshPath = std::filesystem::temp_directory_path() / "gplatform-mesh-serialization-system41.gpmesh";
    const auto brokenPath = std::filesystem::temp_directory_path() / "gplatform-mesh-serialization-system41-broken.gpmesh";
    std::string error;
    Mesh source = PrimitiveFactory::Cube(2.0f);
    source.name = "System 41 Round Trip";
    Require(source.Validate());
    Require(MeshSerializer::Save(source, meshPath, &error));
    Mesh restored;
    Require(MeshSerializer::Load(restored, meshPath, &error));
    Require(restored.name == source.name);
    Require(restored.vertices.size() == source.vertices.size());
    Require(restored.faces.size() == source.faces.size());
    Require(restored.edges.size() == source.edges.size());
    Require(restored.indices.size() == source.indices.size());
    Require(restored.Validate());
    for (std::size_t i = 0; i < source.vertices.size(); ++i) {
        Require(restored.vertices[i].position.x == source.vertices[i].position.x);
        Require(restored.vertices[i].position.y == source.vertices[i].position.y);
        Require(restored.vertices[i].position.z == source.vertices[i].position.z);
        Require(restored.vertices[i].normal.x == source.vertices[i].normal.x);
        Require(restored.vertices[i].normal.y == source.vertices[i].normal.y);
        Require(restored.vertices[i].normal.z == source.vertices[i].normal.z);
    }
    Mesh invalid;
    invalid.vertices.push_back({});
    invalid.faces.push_back({{0, 1, 2}, {}});
    Require(!MeshSerializer::Save(invalid, brokenPath, &error));
    { std::ofstream broken(brokenPath, std::ios::binary | std::ios::trunc); broken.write("GPMESH1", 7); }
    Mesh unchanged = PrimitiveFactory::Cube(3.0f);
    const auto originalName = unchanged.name;
    const auto originalVertexCount = unchanged.vertices.size();
    Require(!MeshSerializer::Load(unchanged, brokenPath, &error));
    Require(unchanged.name == originalName);
    Require(unchanged.vertices.size() == originalVertexCount);
    Require(unchanged.Validate());
    std::error_code ignored;
    std::filesystem::remove(meshPath, ignored);
    std::filesystem::remove(brokenPath, ignored);
    return 0;
}
