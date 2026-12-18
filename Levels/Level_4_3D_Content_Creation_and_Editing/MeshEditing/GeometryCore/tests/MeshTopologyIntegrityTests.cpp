#include "GPlatform/Modeling/Geometry/Mesh.hpp"

#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

namespace
{
    void Require(bool condition)
    {
        if (!condition) std::abort();
    }

    GPlatform::Modeling::Mesh MakeQuad()
    {
        using namespace GPlatform::Modeling;
        Mesh mesh;
        mesh.vertices = {
            {{0, 0, 0}, {}}, {{1, 0, 0}, {}},
            {{1, 1, 0}, {}}, {{0, 1, 0}, {}}
        };
        mesh.faces = {{{0, 1, 2}, {}}, {{0, 2, 3}, {}}};
        mesh.RebuildTopology();
        return mesh;
    }
}

int main()
{
    using namespace GPlatform::Modeling;

    auto mesh = MakeQuad();
    std::string reason = "stale";
    Require(mesh.Validate(&reason));
    Require(reason.empty());
    Require(mesh.vertices.size() == 4 && mesh.edges.size() == 5);
    Require(mesh.indices.size() == 6);

    // Vertex, edge and face selection must reject out-of-range IDs and deduplicate additions.
    mesh.SelectVertex(0);
    mesh.SelectVertex(0, true);
    mesh.SelectVertex(1, true);
    Require(mesh.selectedVertices.size() == 2);
    mesh.SelectEdge(0);
    mesh.SelectEdge(0, true);
    Require(mesh.selectedEdges.size() == 1 && mesh.selectedVertices.empty());
    mesh.SelectFace(0);
    mesh.SelectFace(1, true);
    Require(mesh.selectedFaces.size() == 2);
    mesh.SelectFace(99, true);
    Require(mesh.selectedFaces.size() == 2);

    // Adjacent selected faces share vertices. A transform must affect each shared
    // vertex exactly once, rather than once per incident selected face.
    std::vector<float> originalX;
    for (const auto& vertex : mesh.vertices) originalX.push_back(vertex.position.x);
    mesh.TransformSelected({1, 0, 0}, {}, {1, 1, 1}, SelectionMode::Face);
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
        Require(std::abs(mesh.vertices[i].position.x - originalX[i] - 1.0f) < 1.0e-5f);
    Require(mesh.Validate(&reason));

    auto vertexMesh = MakeQuad();
    vertexMesh.SelectVertex(0);
    vertexMesh.TransformSelected({0, 2, 0}, {}, {1, 1, 1}, SelectionMode::Vertex);
    Require(vertexMesh.vertices[0].position.y == 2.0f);
    Require(vertexMesh.vertices[1].position.y == 0.0f);
    Require(vertexMesh.Validate());

    // Adjacent edges share a vertex; overlapping component expansion is deduplicated.
    auto edgeMesh = MakeQuad();
    edgeMesh.SelectEdge(0);
    edgeMesh.SelectEdge(2, true);
    Require(edgeMesh.selectedEdges.size() == 2);
    const auto before = edgeMesh.vertices[0].position.x;
    edgeMesh.TransformSelected({0.25f, 0, 0}, {}, {1, 1, 1}, SelectionMode::Edge);
    Require(std::abs(edgeMesh.vertices[0].position.x - (before + 0.25f)) < 1.0e-5f);
    Require(edgeMesh.Validate());

    // Selection mode is independent from the requested transform mode.
    edgeMesh.SetSelectionMode(SelectionMode::Face);
    Require(edgeMesh.GetSelectionMode() == SelectionMode::Face);
    edgeMesh.SelectAll(SelectionMode::Vertex);
    Require(edgeMesh.selectedVertices.size() == edgeMesh.vertices.size());
    Require(edgeMesh.selectedEdges.empty() && edgeMesh.selectedFaces.empty());

    // Non-finite transforms are rejected atomically.
    const auto stableX = edgeMesh.vertices[0].position.x;
    edgeMesh.TransformSelected({std::numeric_limits<float>::infinity(), 0, 0}, {}, {1, 1, 1}, SelectionMode::Vertex);
    Require(edgeMesh.vertices[0].position.x == stableX);

    // Malformed face indices must never cause normal/topology rebuild to read out of bounds.
    auto invalidIndex = MakeQuad();
    invalidIndex.faces[0].vertices[1] = 500;
    invalidIndex.RebuildTopology();
    Require(!invalidIndex.Validate(&reason) && reason.find("invalid vertex") != std::string::npos);

    auto repeatedVertex = MakeQuad();
    repeatedVertex.faces[0].vertices = {0, 1, 1, 2};
    repeatedVertex.RebuildTopology();
    Require(!repeatedVertex.Validate());

    auto duplicateFace = MakeQuad();
    duplicateFace.faces.push_back({{2, 1, 0}, {}});
    duplicateFace.RebuildTopology();
    Require(!duplicateFace.Validate());

    auto degenerate = MakeQuad();
    degenerate.vertices[2].position = degenerate.vertices[1].position;
    degenerate.RecalculateNormals();
    Require(!degenerate.Validate());

    auto nonFinite = MakeQuad();
    nonFinite.vertices[0].position.x = std::numeric_limits<float>::quiet_NaN();
    Require(!nonFinite.Validate());

    auto staleEdges = MakeQuad();
    staleEdges.edges.pop_back();
    Require(!staleEdges.Validate());

    auto duplicateEdge = MakeQuad();
    duplicateEdge.edges.push_back(duplicateEdge.edges.front());
    Require(!duplicateEdge.Validate());

    auto staleIndices = MakeQuad();
    staleIndices.indices[0] = 3;
    Require(!staleIndices.Validate());

    auto inconsistentWinding = MakeQuad();
    inconsistentWinding.faces[1].vertices = {0, 3, 2};
    inconsistentWinding.RebuildTopology();
    Require(!inconsistentWinding.Validate());

    auto nonManifold = MakeQuad();
    nonManifold.vertices.push_back({{0.5f, -1.0f, 0.0f}, {}});
    nonManifold.vertices.push_back({{0.5f, 0.0f, 1.0f}, {}});
    nonManifold.faces.push_back({{0, 1, 4}, {}});
    nonManifold.faces.push_back({{0, 1, 5}, {}});
    nonManifold.RebuildTopology();
    Require(!nonManifold.Validate());

    auto invalidSelection = MakeQuad();
    invalidSelection.selectedFaces.push_back(42);
    Require(!invalidSelection.Validate());

    auto isolatedVertices = MakeQuad();
    isolatedVertices.vertices.push_back({{4, 4, 4}, {}});
    isolatedVertices.RebuildTopology();
    Require(isolatedVertices.Validate());
    return 0;
}
