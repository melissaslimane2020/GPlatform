#include "GPlatform/Modeling/Geometry/MeshOperations.hpp"
#include "GPlatform/Modeling/Geometry/Mesh.hpp"
#include <cstdlib>
namespace {
void Require(bool value) { if (!value) std::abort(); }
bool SameMesh(const GPlatform::Modeling::Mesh& a, const GPlatform::Modeling::Mesh& b)
{
    if (a.vertices.size() != b.vertices.size() || a.edges.size() != b.edges.size() ||
        a.faces.size() != b.faces.size() || a.indices != b.indices ||
        a.selectedVertices != b.selectedVertices || a.selectedEdges != b.selectedEdges ||
        a.selectedFaces != b.selectedFaces) return false;
    for (std::size_t i = 0; i < a.vertices.size(); ++i)
    {
        const auto& x = a.vertices[i].position;
        const auto& y = b.vertices[i].position;
        if (x.x != y.x || x.y != y.y || x.z != y.z) return false;
    }
    for (std::size_t i = 0; i < a.faces.size(); ++i)
        if (a.faces[i].vertices != b.faces[i].vertices) return false;
    for (std::size_t i = 0; i < a.edges.size(); ++i)
        if (!(a.edges[i] == b.edges[i])) return false;
    return true;
}
GPlatform::Modeling::Mesh MakeCube()
{
    using namespace GPlatform::Modeling;
    Mesh mesh;
    mesh.vertices = {
        {{-1,-1,-1},{}}, {{1,-1,-1},{}}, {{1,1,-1},{}}, {{-1,1,-1},{}},
        {{-1,-1,1},{}}, {{1,-1,1},{}}, {{1,1,1},{}}, {{-1,1,1},{}}
    };
    mesh.faces = {
        {{0,3,2,1},{}}, {{4,5,6,7},{}}, {{0,1,5,4},{}},
        {{3,7,6,2},{}}, {{0,4,7,3},{}}, {{1,2,6,5},{}}
    };
    mesh.RebuildTopology();
    return mesh;
}
}
int main()
{
    using namespace GPlatform::Modeling;
    auto extruded = MakeCube();
    extruded.SelectFace(1);
    Require(MeshOperations::ExtrudeFaces(extruded, 0.5f));
    Require(extruded.Validate() && extruded.faces.size() == 10);

    auto inset = MakeCube();
    inset.SelectFace(1);
    Require(MeshOperations::InsetFaces(inset, 0.2f));
    Require(inset.Validate() && inset.faces.size() == 10);

    auto loopCut = MakeCube();
    loopCut.SelectFace(1);
    Require(MeshOperations::LoopCut(loopCut));
    Require(loopCut.Validate() && loopCut.faces.size() == 7);

    auto bevel = MakeCube();
    bevel.SelectEdge(0);
    const auto before = bevel;
    const bool applied = MeshOperations::BevelSelectedEdges(bevel, 0.1f);
    if (applied) Require(bevel.Validate());
    else Require(bevel.vertices.size() == before.vertices.size() && bevel.faces.size() == before.faces.size());

    auto invalid = MakeCube();
    invalid.SelectFace(1);
    const auto invalidBefore = invalid;
    Require(!MeshOperations::ExtrudeFaces(invalid, 0.0f));
    Require(invalid.vertices.size() == invalidBefore.vertices.size() && invalid.faces.size() == invalidBefore.faces.size());

    // Nested operations must preserve the mesh invariants after every committed step.
    auto nested = MakeCube();
    nested.SelectFace(1);
    Require(MeshOperations::ExtrudeFaces(nested, 0.25f));
    Require(nested.Validate());
    Require(!nested.selectedFaces.empty());
    Require(MeshOperations::InsetFaces(nested, 0.15f));
    Require(nested.Validate());
    nested.SelectFace(0);
    Require(MeshOperations::LoopCut(nested, 0.4f));
    Require(nested.Validate());

    // A failed inner operation must not damage the already committed outer result.
    const auto committed = nested;
    nested.SelectFace(0);
    const auto selected = nested;
    Require(!MeshOperations::LoopCut(nested, 0.0f));
    Require(SameMesh(nested, selected));
    Require(nested.Validate());
    Require(committed.vertices.size() == nested.vertices.size());
    return 0;
}
