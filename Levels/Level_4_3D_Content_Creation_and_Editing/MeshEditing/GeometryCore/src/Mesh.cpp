#include "GPlatform/Modeling/Geometry/Mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace GPlatform::Modeling
{
    namespace
    {
        Vec3 Cross(const Vec3& a, const Vec3& b) noexcept
        { return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
        float Dot(const Vec3& a, const Vec3& b) noexcept { return a.x*b.x+a.y*b.y+a.z*b.z; }
        bool IsFinite(const Vec3& value) noexcept
        { return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z); }
        Vec3 Normalize(const Vec3& value) noexcept
        {
            const float lengthSquared = Dot(value, value);
            if (!std::isfinite(lengthSquared) || lengthSquared <= 1.0e-16f)
                return {0.0f, 1.0f, 0.0f};
            return value * (1.0f / std::sqrt(lengthSquared));
        }
        std::uint64_t EdgeKey(std::uint32_t a, std::uint32_t b) noexcept
        {
            if (a > b) std::swap(a, b);
            return (static_cast<std::uint64_t>(a) << 32) | b;
        }
        bool FaceIndicesAreSafe(const MeshFace& face, std::size_t vertexCount)
        {
            if (face.vertices.size() < 3) return false;
            std::unordered_set<std::uint32_t> unique;
            unique.reserve(face.vertices.size());
            for (const auto index : face.vertices)
                if (index >= vertexCount || !unique.insert(index).second) return false;
            return true;
        }
    }

    Vec3 Vec3::operator+(const Vec3& r) const noexcept { return {x+r.x,y+r.y,z+r.z}; }
    Vec3 Vec3::operator-(const Vec3& r) const noexcept { return {x-r.x,y-r.y,z-r.z}; }
    Vec3 Vec3::operator*(const float s) const noexcept { return {x*s,y*s,z*s}; }

    bool Mesh::Validate(std::string* reason) const
    {
        const auto fail = [&](const char* message) { if (reason) *reason = message; return false; };
        for (const auto& vertex : vertices)
        {
            if (!IsFinite(vertex.position)) return fail("A vertex position contains a non-finite value");
            if (!IsFinite(vertex.normal)) return fail("A vertex normal contains a non-finite value");
        }

        std::unordered_set<std::uint64_t> expectedEdges;
        std::unordered_map<std::uint64_t, std::pair<unsigned int, int>> edgeIncidence;
        std::set<std::vector<std::uint32_t>> faceVertexSets;
        std::size_t expectedIndexCount = 0;
        for (const auto& face : faces)
        {
            if (face.vertices.size() < 3) return fail("A face has fewer than three vertices");
            if (!IsFinite(face.normal)) return fail("A face normal contains a non-finite value");
            std::unordered_set<std::uint32_t> unique;
            unique.reserve(face.vertices.size());
            for (std::size_t i = 0; i < face.vertices.size(); ++i)
            {
                const auto current = face.vertices[i];
                if (current >= vertices.size()) return fail("A face references an invalid vertex");
                if (!unique.insert(current).second) return fail("A face contains a repeated vertex");
                const auto next = face.vertices[(i + 1) % face.vertices.size()];
                const auto key = EdgeKey(current, next);
                expectedEdges.insert(key);
                auto& incidence = edgeIncidence[key];
                ++incidence.first;
                incidence.second += current < next ? 1 : -1;
            }
            std::vector<std::uint32_t> canonical = face.vertices;
            std::sort(canonical.begin(), canonical.end());
            if (!faceVertexSets.insert(std::move(canonical)).second)
                return fail("Duplicate faces reference the same vertex set");

            Vec3 areaVector{};
            const auto& origin = vertices[face.vertices[0]].position;
            for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i)
            {
                const auto& b = vertices[face.vertices[i]].position;
                const auto& c = vertices[face.vertices[i + 1]].position;
                areaVector = areaVector + Cross(b - origin, c - origin);
            }
            const float areaSquared = Dot(areaVector, areaVector);
            if (!std::isfinite(areaSquared) || areaSquared <= 1.0e-16f)
                return fail("A face is geometrically degenerate");
            expectedIndexCount += (face.vertices.size() - 2) * 3;
        }

        for (const auto& [key, incidence] : edgeIncidence)
        {
            (void)key;
            if (incidence.first > 2) return fail("An edge is shared by more than two faces");
            if (incidence.first == 2 && incidence.second != 0)
                return fail("Adjacent faces have inconsistent winding along a shared edge");
        }
        if (edges.size() != expectedEdges.size())
            return fail("The edge list does not match face boundary topology");
        std::unordered_set<std::uint64_t> actualEdges;
        actualEdges.reserve(edges.size());
        for (const auto& edge : edges)
        {
            if (edge.a >= vertices.size() || edge.b >= vertices.size() || edge.a >= edge.b)
                return fail("An edge references invalid or non-canonical vertices");
            const auto key = EdgeKey(edge.a, edge.b);
            if (!actualEdges.insert(key).second) return fail("The edge list contains a duplicate edge");
            if (!expectedEdges.contains(key)) return fail("An edge is not present in face boundary topology");
        }

        if (indices.size() != expectedIndexCount)
            return fail("The triangulated index count does not match polygon topology");
        std::size_t cursor = 0;
        for (const auto& face : faces)
            for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i)
            {
                if (indices[cursor++] != face.vertices[0] ||
                    indices[cursor++] != face.vertices[i] ||
                    indices[cursor++] != face.vertices[i + 1])
                    return fail("The triangulated indices are inconsistent with face topology");
            }

        const auto validSelection = [](const std::vector<std::uint32_t>& selection, std::size_t count)
        {
            std::unordered_set<std::uint32_t> unique;
            unique.reserve(selection.size());
            for (const auto index : selection)
                if (index >= count || !unique.insert(index).second) return false;
            return true;
        };
        if (!validSelection(selectedVertices, vertices.size())) return fail("Vertex selection contains an invalid or duplicate index");
        if (!validSelection(selectedEdges, edges.size())) return fail("Edge selection contains an invalid or duplicate index");
        if (!validSelection(selectedFaces, faces.size())) return fail("Face selection contains an invalid or duplicate index");

        if (reason) reason->clear();
        return true;
    }

    void Mesh::RebuildTopology()
    {
        edges.clear();
        indices.clear();
        std::unordered_set<std::uint64_t> seen;
        for (const auto& face : faces)
        {
            // Keep malformed source faces visible to Validate(), but never dereference
            // their indices while rebuilding derived topology.
            if (!FaceIndicesAreSafe(face, vertices.size())) continue;
            for (std::size_t i = 0; i < face.vertices.size(); ++i)
            {
                const auto a = face.vertices[i];
                const auto b = face.vertices[(i + 1) % face.vertices.size()];
                const auto key = EdgeKey(a, b);
                if (seen.insert(key).second)
                    edges.push_back({static_cast<std::uint32_t>(key >> 32), static_cast<std::uint32_t>(key)});
            }
            for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i)
            {
                indices.push_back(face.vertices[0]);
                indices.push_back(face.vertices[i]);
                indices.push_back(face.vertices[i + 1]);
            }
        }
        RecalculateNormals();
    }

    void Mesh::RecalculateNormals()
    {
        for (auto& vertex : vertices) vertex.normal = {};
        for (auto& face : faces)
        {
            face.normal = {};
            if (!FaceIndicesAreSafe(face, vertices.size())) continue;
            const auto& origin = vertices[face.vertices[0]].position;
            for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i)
            {
                const auto& b = vertices[face.vertices[i]].position;
                const auto& c = vertices[face.vertices[i + 1]].position;
                face.normal = face.normal + Cross(b - origin, c - origin);
            }
            if (!IsFinite(face.normal) || Dot(face.normal, face.normal) <= 1.0e-16f)
            {
                face.normal = {0.0f, 1.0f, 0.0f};
                continue;
            }
            for (const auto index : face.vertices)
                vertices[index].normal = vertices[index].normal + face.normal;
            face.normal = Normalize(face.normal);
        }
        for (auto& vertex : vertices) vertex.normal = Normalize(vertex.normal);
    }

    void Mesh::ClearSelection() noexcept
    { selectedVertices.clear(); selectedEdges.clear(); selectedFaces.clear(); }

    void Mesh::SelectVertex(const std::uint32_t index, const bool additive)
    {
        if (index >= vertices.size()) return;
        if (!additive) ClearSelection();
        if (std::find(selectedVertices.begin(), selectedVertices.end(), index) == selectedVertices.end())
            selectedVertices.push_back(index);
    }
    void Mesh::SelectEdge(const std::uint32_t index, const bool additive)
    {
        if (index >= edges.size()) return;
        if (!additive) ClearSelection();
        if (std::find(selectedEdges.begin(), selectedEdges.end(), index) == selectedEdges.end())
            selectedEdges.push_back(index);
    }
    void Mesh::SelectFace(const std::uint32_t index, const bool additive)
    {
        if (index >= faces.size()) return;
        if (!additive) ClearSelection();
        if (std::find(selectedFaces.begin(), selectedFaces.end(), index) == selectedFaces.end())
            selectedFaces.push_back(index);
    }
    void Mesh::SelectAll(const SelectionMode mode)
    {
        ClearSelection();
        auto fill = [](auto& output, std::size_t count)
        {
            output.reserve(count);
            for (std::size_t i = 0; i < count; ++i)
                output.push_back(static_cast<std::uint32_t>(i));
        };
        if (mode == SelectionMode::Vertex) fill(selectedVertices, vertices.size());
        else if (mode == SelectionMode::Edge) fill(selectedEdges, edges.size());
        else fill(selectedFaces, faces.size());
    }

    void Mesh::TransformSelected(const Vec3& translation, const Vec3& rotation, const Vec3& scale,
        const SelectionMode mode)
    {
        if (!IsFinite(translation) || !IsFinite(rotation) || !IsFinite(scale)) return;
        std::vector<std::uint32_t> targets;
        if (mode == SelectionMode::Vertex) targets = selectedVertices;
        else if (mode == SelectionMode::Edge)
        {
            for (const auto edgeIndex : selectedEdges)
                if (edgeIndex < edges.size())
                {
                    targets.push_back(edges[edgeIndex].a);
                    targets.push_back(edges[edgeIndex].b);
                }
        }
        else
            for (const auto faceIndex : selectedFaces)
                if (faceIndex < faces.size())
                    targets.insert(targets.end(), faces[faceIndex].vertices.begin(), faces[faceIndex].vertices.end());

        std::sort(targets.begin(), targets.end());
        targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
        targets.erase(std::remove_if(targets.begin(), targets.end(),
            [this](std::uint32_t index) { return index >= vertices.size(); }), targets.end());

        const float cx = std::cos(rotation.x), sx = std::sin(rotation.x);
        const float cy = std::cos(rotation.y), sy = std::sin(rotation.y);
        const float cz = std::cos(rotation.z), sz = std::sin(rotation.z);
        std::vector<Vec3> transformed;
        transformed.reserve(targets.size());
        for (const auto index : targets)
        {
            auto p = vertices[index].position;
            p = {p.x * scale.x, p.y * scale.y, p.z * scale.z};
            p = {p.x, p.y * cx - p.z * sx, p.y * sx + p.z * cx};
            p = {p.x * cy + p.z * sy, p.y, -p.x * sy + p.z * cy};
            p = {p.x * cz - p.y * sz, p.x * sz + p.y * cz, p.z};
            p = p + translation;
            if (!IsFinite(p)) return;
            transformed.push_back(p);
        }
        for (std::size_t i = 0; i < targets.size(); ++i)
            vertices[targets[i]].position = transformed[i];
        RecalculateNormals();
    }
}
