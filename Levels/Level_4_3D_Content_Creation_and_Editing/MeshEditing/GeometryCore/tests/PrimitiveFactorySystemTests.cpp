#include "GPlatform/Modeling/Geometry/Mesh.hpp"

#include <cstdlib>

namespace { void Require(bool value) { if (!value) std::abort(); } }

int main()
{
    using namespace GPlatform::Modeling;
    auto cube = PrimitiveFactory::Cube(2.0f);
    Require(cube.vertices.size() == 8 && cube.faces.size() == 6 && cube.edges.size() == 12);
    Require(cube.indices.size() == 36 && cube.Validate());
    auto plane = PrimitiveFactory::Plane();
    Require(plane.vertices.size() == 4 && plane.faces.size() == 1 && plane.Validate());
    auto circle = PrimitiveFactory::Circle(20);
    Require(circle.vertices.size() == 20 && circle.faces.empty() && circle.Validate());
    auto sphere = PrimitiveFactory::UVSphere(16, 8);
    auto cylinder = PrimitiveFactory::Cylinder(16);
    auto cone = PrimitiveFactory::Cone(16);
    auto torus = PrimitiveFactory::Torus(16, 8);
    auto capsule = PrimitiveFactory::Capsule(16, 4);
    Require(sphere.Validate() && cylinder.Validate() && cone.Validate() && torus.Validate() && capsule.Validate());
    Require(!sphere.vertices.empty() && !cylinder.indices.empty() && !cone.indices.empty());
    cube.SelectVertex(0);
    const auto originalPosition = cube.vertices[0].position;
    Mesh before = cube;
    cube.TransformSelected({1,0,0},{0,0,0},{1,1,1},SelectionMode::Vertex);
    Require(cube.vertices[0].position.x == originalPosition.x + 1.0f);
    UndoRedoStack history(4);
    history.Commit(before, cube);
    Require(history.CanUndo() && history.Undo(cube));
    Require(cube.vertices[0].position.x == originalPosition.x);
    Require(history.CanRedo() && history.Redo(cube));
    Require(cube.vertices[0].position.x == originalPosition.x + 1.0f);
    cube.SelectAll(SelectionMode::Face);
    Require(cube.selectedFaces.size() == cube.faces.size());
    cube.SelectEdge(0);
    Require(cube.selectedEdges.size() == 1);
    Mesh invalid;
    invalid.vertices.push_back({});
    invalid.faces.push_back({{0,1,2},{}});
    Require(!invalid.Validate());
    return 0;
}
