#include "GPlatform/Modeling/Geometry/MeshOperations.hpp"
#include "GPlatform/Modeling/Geometry/Mesh.hpp"
#include <cstdlib>
namespace { void Require(bool value) { if (!value) std::abort(); } }
int main()
{
    using namespace GPlatform::Modeling;
    auto extruded = PrimitiveFactory::Cube();
    extruded.SelectFace(1);
    Require(MeshOperations::ExtrudeFaces(extruded, 0.5f));
    Require(extruded.Validate() && extruded.faces.size() == 10);
    auto inset = PrimitiveFactory::Cube();
    inset.SelectFace(1);
    Require(MeshOperations::InsetFaces(inset, 0.2f));
    Require(inset.Validate() && inset.faces.size() == 10);
    auto loopCut = PrimitiveFactory::Cube();
    loopCut.SelectFace(1);
    Require(MeshOperations::LoopCut(loopCut));
    Require(loopCut.Validate() && loopCut.faces.size() == 7);
    auto bevel = PrimitiveFactory::Cube();
    bevel.SelectEdge(0);
    const auto before = bevel;
    const bool applied = MeshOperations::BevelSelectedEdges(bevel, 0.1f);
    if (applied) Require(bevel.Validate());
    else Require(bevel.vertices.size() == before.vertices.size() && bevel.faces.size() == before.faces.size());
    auto invalid = PrimitiveFactory::Cube();
    invalid.SelectFace(1);
    const auto invalidBefore = invalid;
    Require(!MeshOperations::ExtrudeFaces(invalid, 0.0f));
    Require(invalid.vertices.size() == invalidBefore.vertices.size() && invalid.faces.size() == invalidBefore.faces.size());
    return 0;
}
