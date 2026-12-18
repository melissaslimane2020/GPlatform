#include "GPlatform/Modeling/Geometry/Mesh.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace GPlatform::Modeling
{
    namespace
    {
        constexpr float Pi = 3.14159265358979323846f;
        Vec3 Cross(const Vec3& a, const Vec3& b) noexcept
        { return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
        float Dot(const Vec3& a, const Vec3& b) noexcept { return a.x*b.x+a.y*b.y+a.z*b.z; }
        Vec3 Normalize(const Vec3& v) noexcept
        {
            const float length = std::sqrt(Dot(v,v));
            return length > 1.0e-8f ? v*(1.0f/length) : Vec3{0,1,0};
        }
        std::uint32_t ClampSegments(std::uint32_t value, std::uint32_t minimum = 3)
        { return (std::max)(minimum, (std::min)(value, 512u)); }
        void AddQuad(Mesh& mesh, std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d)
        { mesh.faces.push_back({{a,b,c,d},{}}); }
        void AddTriangle(Mesh& mesh, std::uint32_t a, std::uint32_t b, std::uint32_t c)
        { mesh.faces.push_back({{a,b,c},{}}); }
    }

    Vec3 Vec3::operator+(const Vec3& r) const noexcept { return {x+r.x,y+r.y,z+r.z}; }
    Vec3 Vec3::operator-(const Vec3& r) const noexcept { return {x-r.x,y-r.y,z-r.z}; }
    Vec3 Vec3::operator*(const float s) const noexcept { return {x*s,y*s,z*s}; }

    bool Mesh::Validate(std::string* reason) const
    {
        const auto fail = [&](const char* message) { if (reason) *reason = message; return false; };
        if (vertices.empty() && !faces.empty()) return fail("Faces exist without vertices");
        for (const auto& face : faces)
        {
            if (face.vertices.size() < 3) return fail("A face has fewer than three vertices");
            for (const auto index : face.vertices)
                if (index >= vertices.size()) return fail("A face references an invalid vertex");
        }
        for (const auto& edge : edges)
            if (edge.a >= vertices.size() || edge.b >= vertices.size() || edge.a == edge.b)
                return fail("An edge references invalid vertices");
        for (const auto index : indices)
            if (index >= vertices.size()) return fail("Triangle index is out of range");
        if (reason) reason->clear();
        return true;
    }

    void Mesh::RebuildTopology()
    {
        edges.clear(); indices.clear();
        std::unordered_set<std::uint64_t> seen;
        for (const auto& face : faces)
        {
            for (std::size_t i=0; i<face.vertices.size(); ++i)
            {
                const auto a=face.vertices[i], b=face.vertices[(i+1)%face.vertices.size()];
                const auto lo=(std::min)(a,b), hi=(std::max)(a,b);
                const std::uint64_t key=(static_cast<std::uint64_t>(lo)<<32)|hi;
                if (seen.insert(key).second) edges.push_back({lo,hi});
            }
            for (std::size_t i=1; i+1<face.vertices.size(); ++i)
            {
                indices.push_back(face.vertices[0]);
                indices.push_back(face.vertices[i]);
                indices.push_back(face.vertices[i+1]);
            }
        }
        RecalculateNormals();
    }

    void Mesh::RecalculateNormals()
    {
        for (auto& vertex : vertices) vertex.normal={0,0,0};
        for (auto& face : faces)
        {
            face.normal={};
            if (face.vertices.size()<3) continue;
            const auto& a=vertices[face.vertices[0]].position;
            for (std::size_t i=1; i+1<face.vertices.size(); ++i)
            {
                const auto& b=vertices[face.vertices[i]].position;
                const auto& c=vertices[face.vertices[i+1]].position;
                face.normal=face.normal+Cross(b-a,c-a);
            }
            face.normal=Normalize(face.normal);
            for (const auto index : face.vertices)
                vertices[index].normal=vertices[index].normal+face.normal;
        }
        for (auto& vertex : vertices) vertex.normal=Normalize(vertex.normal);
    }

    void Mesh::ClearSelection() noexcept
    { selectedVertices.clear(); selectedEdges.clear(); selectedFaces.clear(); }

    void Mesh::SelectVertex(const std::uint32_t index, const bool additive)
    {
        if (index>=vertices.size()) return;
        if (!additive) ClearSelection();
        if (std::find(selectedVertices.begin(),selectedVertices.end(),index)==selectedVertices.end())
            selectedVertices.push_back(index);
    }
    void Mesh::SelectEdge(const std::uint32_t index, const bool additive)
    {
        if (index>=edges.size()) return;
        if (!additive) ClearSelection();
        if (std::find(selectedEdges.begin(),selectedEdges.end(),index)==selectedEdges.end())
            selectedEdges.push_back(index);
    }
    void Mesh::SelectFace(const std::uint32_t index, const bool additive)
    {
        if (index>=faces.size()) return;
        if (!additive) ClearSelection();
        if (std::find(selectedFaces.begin(),selectedFaces.end(),index)==selectedFaces.end())
            selectedFaces.push_back(index);
    }
    void Mesh::SelectAll(const SelectionMode mode)
    {
        ClearSelection();
        auto fill=[](auto& output, std::size_t count)
        { output.reserve(count); for(std::size_t i=0;i<count;++i) output.push_back(static_cast<std::uint32_t>(i)); };
        if(mode==SelectionMode::Vertex) fill(selectedVertices,vertices.size());
        else if(mode==SelectionMode::Edge) fill(selectedEdges,edges.size());
        else fill(selectedFaces,faces.size());
    }

    void Mesh::TransformSelected(const Vec3& translation, const Vec3& rotation, const Vec3& scale,
        const SelectionMode mode)
    {
        std::vector<std::uint32_t> targets;
        if(mode==SelectionMode::Vertex) targets=selectedVertices;
        else if(mode==SelectionMode::Edge)
        {
            for(auto e:selectedEdges) if(e<edges.size()) { targets.push_back(edges[e].a); targets.push_back(edges[e].b); }
        }
        else for(auto f:selectedFaces) if(f<faces.size())
            targets.insert(targets.end(),faces[f].vertices.begin(),faces[f].vertices.end());
        std::sort(targets.begin(),targets.end());
        targets.erase(std::unique(targets.begin(),targets.end()),targets.end());
        const float cx=std::cos(rotation.x), sx=std::sin(rotation.x);
        const float cy=std::cos(rotation.y), sy=std::sin(rotation.y);
        const float cz=std::cos(rotation.z), sz=std::sin(rotation.z);
        for(auto index:targets)
        {
            if(index>=vertices.size()) continue;
            auto p=vertices[index].position;
            p={p.x*scale.x,p.y*scale.y,p.z*scale.z};
            p={p.x, p.y*cx-p.z*sx, p.y*sx+p.z*cx};
            p={p.x*cy+p.z*sy, p.y, -p.x*sy+p.z*cy};
            p={p.x*cz-p.y*sz, p.x*sz+p.y*cz, p.z};
            vertices[index].position=p+translation;
        }
        RecalculateNormals();
    }
}
