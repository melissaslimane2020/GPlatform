#include "GPlatform/Modeling/Geometry/Mesh.hpp"

#include <cstdlib>

namespace { void Require(bool value) { if (!value) std::abort(); } }

int main()
{
    using namespace GPlatform::Modeling;

    const auto cube = PrimitiveFactory::Cube(2.0f);
    Require(cube.vertices.size() == 8 && cube.faces.size() == 6 && cube.edges.size() == 12);
    Require(cube.indices.size() == 36 && cube.Validate());

    const auto plane = PrimitiveFactory::Plane();
    Require(plane.vertices.size() == 4 && plane.faces.size() == 1 && plane.Validate());

    const auto circle = PrimitiveFactory::Circle(20);
    Require(circle.vertices.size() == 20 && circle.faces.empty() && circle.Validate());

    const auto sphere = PrimitiveFactory::UVSphere(16, 8);
    const auto cylinder = PrimitiveFactory::Cylinder(16);
    const auto cone = PrimitiveFactory::Cone(16);
    const auto torus = PrimitiveFactory::Torus(16, 8);
    const auto capsule = PrimitiveFactory::Capsule(16, 4);
    Require(sphere.Validate() && cylinder.Validate() && cone.Validate() &&
        torus.Validate() && capsule.Validate());
    Require(!sphere.vertices.empty() && !cylinder.indices.empty() &&
        !cone.indices.empty() && !torus.indices.empty() && !capsule.indices.empty());

    auto editable = PrimitiveFactory::Cube();
    editable.SelectVertex(0);
    const auto originalPosition = editable.vertices[0].position;
    editable.TransformSelected({1, 0, 0}, {0, 0, 0}, {1, 1, 1}, SelectionMode::Vertex);
    Require(editable.vertices[0].position.x == originalPosition.x + 1.0f);

    editable.SelectAll(SelectionMode::Face);
    Require(editable.selectedFaces.size() == editable.faces.size());
    editable.SelectEdge(0);
    Require(editable.selectedEdges.size() == 1);

    Mesh invalid;
    invalid.vertices.push_back({});
    invalid.faces.push_back({{0, 1, 2}, {}});
    Require(!invalid.Validate());

    return 0;
}
