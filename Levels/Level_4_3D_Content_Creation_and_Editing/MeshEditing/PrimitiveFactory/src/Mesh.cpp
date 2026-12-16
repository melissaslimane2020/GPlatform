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

    Mesh PrimitiveFactory::Cube(const float size)
    {
        Mesh m; m.name="Cube"; const float h=size*0.5f;
        for(const Vec3 p:std::array<Vec3,8>{{{-h,-h,-h},{h,-h,-h},{h,h,-h},{-h,h,-h},{-h,-h,h},{h,-h,h},{h,h,h},{-h,h,h}}})
            m.vertices.push_back({p,{}});
        AddQuad(m,0,3,2,1); AddQuad(m,4,5,6,7); AddQuad(m,0,1,5,4);
        AddQuad(m,3,7,6,2); AddQuad(m,0,4,7,3); AddQuad(m,1,2,6,5);
        m.RebuildTopology(); return m;
    }
    Mesh PrimitiveFactory::Plane(const float size)
    {
        Mesh m; m.name="Plane"; const float h=size*0.5f;
        for(const Vec3 p:std::array<Vec3,4>{{{-h,0,-h},{h,0,-h},{h,0,h},{-h,0,h}}}) m.vertices.push_back({p,{}});
        AddQuad(m,0,3,2,1); m.RebuildTopology(); return m;
    }
    Mesh PrimitiveFactory::Circle(const std::uint32_t segments,const float radius)
    {
        Mesh m; m.name="Circle"; const auto n=ClampSegments(segments);
        for(std::uint32_t i=0;i<n;++i){const float a=2*Pi*i/n;m.vertices.push_back({{radius*std::cos(a),0,radius*std::sin(a)},{0,1,0}});}
        m.RebuildTopology(); return m;
    }
    Mesh PrimitiveFactory::UVSphere(const std::uint32_t segments,const std::uint32_t rings,const float radius)
    {
        Mesh m; m.name="UV Sphere"; const auto n=ClampSegments(segments), r=(std::max)(2u,(std::min)(rings,256u));
        for(std::uint32_t y=0;y<=r;++y){const float v=static_cast<float>(y)/r, phi=Pi*v;
            for(std::uint32_t x=0;x<n;++x){const float u=static_cast<float>(x)/n, theta=2*Pi*u;
                m.vertices.push_back({{radius*std::sin(phi)*std::cos(theta),radius*std::cos(phi),radius*std::sin(phi)*std::sin(theta)},{}});
            }}
        for(std::uint32_t y=0;y<r;++y)for(std::uint32_t x=0;x<n;++x){const auto a=y*n+x,b=y*n+(x+1)%n,c=(y+1)*n+(x+1)%n,d=(y+1)*n+x;
            if(y!=0) AddTriangle(m,a,b,d); if(y+1!=r) AddTriangle(m,b,c,d);}
        m.RebuildTopology(); return m;
    }
    Mesh PrimitiveFactory::Cylinder(const std::uint32_t segments,const float radius,const float height)
    {
        Mesh m; m.name="Cylinder"; const auto n=ClampSegments(segments); const float h=height*0.5f;
        for(int y=0;y<2;++y)for(std::uint32_t i=0;i<n;++i){const float a=2*Pi*i/n;m.vertices.push_back({{radius*std::cos(a),y?h:-h,radius*std::sin(a)},{}});}
        const auto bottom=static_cast<std::uint32_t>(m.vertices.size());m.vertices.push_back({{0,-h,0},{}});
        const auto top=static_cast<std::uint32_t>(m.vertices.size());m.vertices.push_back({{0,h,0},{}});
        for(std::uint32_t i=0;i<n;++i){const auto j=(i+1)%n;AddQuad(m,i,n+i,n+j,j);AddTriangle(m,bottom,i,j);AddTriangle(m,top,n+j,n+i);}
        m.RebuildTopology(); return m;
    }
    Mesh PrimitiveFactory::Cone(const std::uint32_t segments,const float radius,const float height)
    {
        Mesh m; m.name="Cone"; const auto n=ClampSegments(segments); const float h=height*0.5f;
        for(std::uint32_t i=0;i<n;++i){const float a=2*Pi*i/n;m.vertices.push_back({{radius*std::cos(a),-h,radius*std::sin(a)},{}});}
        const auto center=static_cast<std::uint32_t>(m.vertices.size());m.vertices.push_back({{0,-h,0},{}});
        const auto tip=static_cast<std::uint32_t>(m.vertices.size());m.vertices.push_back({{0,h,0},{}});
        for(std::uint32_t i=0;i<n;++i){const auto j=(i+1)%n;AddTriangle(m,center,i,j);AddTriangle(m,i,tip,j);}
        m.RebuildTopology(); return m;
    }
    Mesh PrimitiveFactory::Torus(const std::uint32_t majorSegments,const std::uint32_t minorSegments,const float majorRadius,const float minorRadius)
    {
        Mesh m; m.name="Torus"; const auto aN=ClampSegments(majorSegments), bN=ClampSegments(minorSegments);
        for(std::uint32_t a=0;a<aN;++a)for(std::uint32_t b=0;b<bN;++b){const float u=2*Pi*a/aN,v=2*Pi*b/bN,r=majorRadius+minorRadius*std::cos(v);
            m.vertices.push_back({{r*std::cos(u),minorRadius*std::sin(v),r*std::sin(u)},{}});}
        for(std::uint32_t a=0;a<aN;++a)for(std::uint32_t b=0;b<bN;++b){const auto p=a*bN+b,q=a*bN+(b+1)%bN,r=((a+1)%aN)*bN+(b+1)%bN,s=((a+1)%aN)*bN+b;AddQuad(m,p,q,r,s);}
        m.RebuildTopology();return m;
    }
    Mesh PrimitiveFactory::Capsule(const std::uint32_t segments,const std::uint32_t hemisphereRings,const float radius,const float cylinderHeight)
    {
        Mesh m; m.name="Capsule"; const auto n=ClampSegments(segments), rings=(std::max)(2u,(std::min)(hemisphereRings,128u));
        const float half=cylinderHeight*0.5f;
        for(std::uint32_t y=0;y<=2*rings;++y){
            const bool upper = y > rings;
            const float t = upper ? static_cast<float>(y-rings)/rings : static_cast<float>(y)/rings;
            const float phi = upper ? (Pi*0.5f*t) : (-Pi*0.5f + Pi*0.5f*t);
            const float ringRadius=radius*std::cos(phi), centerY=upper?half:-half;
            const float py=centerY+radius*std::sin(phi);
            for(std::uint32_t x=0;x<n;++x){const float a=2*Pi*x/n;m.vertices.push_back({{ringRadius*std::cos(a),py,ringRadius*std::sin(a)},{}});}
        }
        for(std::uint32_t y=0;y<2*rings;++y)for(std::uint32_t x=0;x<n;++x){const auto a=y*n+x,b=y*n+(x+1)%n,c=(y+1)*n+(x+1)%n,d=(y+1)*n+x;AddQuad(m,a,d,c,b);}
        m.RebuildTopology();return m;
    }

    void UndoRedoStack::Commit(const Mesh& before,const Mesh& after)
    {
        if(m_capacity==0)return;
        if(m_cursor<m_commands.size())m_commands.erase(m_commands.begin()+static_cast<std::ptrdiff_t>(m_cursor),m_commands.end());
        m_commands.push_back({before,after});
        if(m_commands.size()>m_capacity)m_commands.erase(m_commands.begin());
        m_cursor=m_commands.size();
    }
    bool UndoRedoStack::Undo(Mesh& mesh)
    { if(!CanUndo())return false;mesh=m_commands[--m_cursor].before;return true; }
    bool UndoRedoStack::Redo(Mesh& mesh)
    { if(!CanRedo())return false;mesh=m_commands[m_cursor++].after;return true; }
    void UndoRedoStack::Clear() noexcept {m_commands.clear();m_cursor=0;}
}
