#include "GPlatform/Modeling/Geometry/MeshOperations.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

namespace GPlatform::Modeling
{
namespace
{
    Vec3 Add(const Vec3& a,const Vec3& b){return a+b;}
    Vec3 Mul(const Vec3& a,float s){return a*s;}
    Vec3 Cross(const Vec3& a,const Vec3& b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    bool Finite(const Vec3& v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
    Vec3 Center(const Mesh& m,const std::vector<std::uint32_t>& ids)
    {
        Vec3 c{};for(auto i:ids)c=Add(c,m.vertices[i].position);
        return ids.empty()?c:Mul(c,1.0f/static_cast<float>(ids.size()));
    }
    std::uint64_t EdgeKey(std::uint32_t a,std::uint32_t b)
    {
        if(a>b)std::swap(a,b);
        return (static_cast<std::uint64_t>(a)<<32)|b;
    }
    bool ValidSelection(const Mesh& m)
    {
        for(auto f:m.selectedFaces)if(f>=m.faces.size())return false;
        for(auto e:m.selectedEdges)if(e>=m.edges.size())return false;
        for(auto v:m.selectedVertices)if(v>=m.vertices.size())return false;
        return true;
    }
    bool ValidGeometry(const Mesh& m)
    {
        if(!m.Validate())return false;
        for(const auto& v:m.vertices)if(!Finite(v.position)||!Finite(v.normal))return false;
        for(const auto& f:m.faces)
        {
            if(f.vertices.size()<3||!Finite(f.normal))return false;
            std::unordered_set<std::uint32_t> unique;
            Vec3 area{};
            for(std::size_t i=0;i<f.vertices.size();++i)
            {
                const auto a=f.vertices[i],b=f.vertices[(i+1)%f.vertices.size()];
                if(!unique.insert(a).second)return false;
                area=Add(area,Cross(m.vertices[a].position,m.vertices[b].position));
            }
            const float n=area.x*area.x+area.y*area.y+area.z*area.z;
            if(!std::isfinite(n)||n<=1.0e-16f)return false;
        }
        return true;
    }
    using Incidence=std::unordered_map<std::uint64_t,std::size_t>;
    Incidence EdgeIncidence(const Mesh& m)
    {
        Incidence result;
        for(const auto& f:m.faces)for(std::size_t i=0;i<f.vertices.size();++i)
            ++result[EdgeKey(f.vertices[i],f.vertices[(i+1)%f.vertices.size()])];
        return result;
    }
    std::size_t BoundaryCount(const Incidence& edges)
    {
        return static_cast<std::size_t>(std::count_if(edges.begin(),edges.end(),[](const auto& e){return e.second==1;}));
    }
    bool ValidResult(const Mesh& before,const Mesh& after)
    {
        if(!ValidGeometry(after))return false;
        const auto oldEdges=EdgeIncidence(before),newEdges=EdgeIncidence(after);
        const bool oldManifold=std::all_of(oldEdges.begin(),oldEdges.end(),[](const auto& e){return e.second<=2;});
        if(oldManifold)
        {
            if(!std::all_of(newEdges.begin(),newEdges.end(),[](const auto& e){return e.second<=2;}))return false;
            if(BoundaryCount(oldEdges)!=BoundaryCount(newEdges))return false;
        }
        return true;
    }
    bool ValidInput(const Mesh& m){return ValidGeometry(m)&&ValidSelection(m);}
    bool SelectedFacesShareEdges(const Mesh& m)
    {
        std::unordered_set<std::uint32_t> selected(m.selectedFaces.begin(),m.selectedFaces.end());
        std::unordered_set<std::uint64_t> seen;
        for(const auto faceIndex:m.selectedFaces)
        {
            const auto& face=m.faces[faceIndex];
            for(std::size_t i=0;i<face.vertices.size();++i)
            {
                const auto key=EdgeKey(face.vertices[i],face.vertices[(i+1)%face.vertices.size()]);
                if(!seen.insert(key).second)return true;
            }
        }
        (void)selected;
        return false;
    }
}

bool MeshOperations::ExtrudeFaces(Mesh& mesh,float distance)
{
    if(mesh.selectedFaces.empty()||!std::isfinite(distance)||std::abs(distance)<=1.0e-8f||
       !ValidInput(mesh)||SelectedFacesShareEdges(mesh))return false;
    const Mesh before=mesh;
    std::vector<MeshFace> output;
    std::vector<std::uint32_t> generatedFaces;
    std::vector<bool> selected(mesh.faces.size(),false);
    for(auto f:mesh.selectedFaces)selected[f]=true;
    for(std::size_t fi=0;fi<mesh.faces.size();++fi)
    {
        const auto face=mesh.faces[fi];
        if(!selected[fi]){output.push_back(face);continue;}
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(auto vi:face.vertices)mesh.vertices.push_back({mesh.vertices[vi].position+Mul(face.normal,distance),face.normal});
        for(std::size_t i=0;i<face.vertices.size();++i)
        {
            const auto j=(i+1)%face.vertices.size();
            generatedFaces.push_back(static_cast<std::uint32_t>(output.size()));
            output.push_back({{face.vertices[i],face.vertices[j],static_cast<std::uint32_t>(base+j),static_cast<std::uint32_t>(base+i)},{}});
        }
        MeshFace cap;
        for(std::size_t i=0;i<face.vertices.size();++i)cap.vertices.push_back(base+static_cast<std::uint32_t>(i));
        generatedFaces.push_back(static_cast<std::uint32_t>(output.size()));
        output.push_back(std::move(cap));
    }
    mesh.faces=std::move(output);mesh.ClearSelection();mesh.RebuildTopology();
    if(!ValidResult(before,mesh)){mesh=before;return false;}
    for(const auto faceIndex:generatedFaces)mesh.SelectFace(faceIndex,true);
    return true;
}

bool MeshOperations::InsetFaces(Mesh& mesh,float amount)
{
    if(mesh.selectedFaces.empty()||!std::isfinite(amount)||amount<=0.0f||amount>=1.0f||
       !ValidInput(mesh)||SelectedFacesShareEdges(mesh))return false;
    const Mesh before=mesh;
    std::vector<MeshFace> output;
    std::vector<bool> selected(mesh.faces.size(),false);
    for(auto f:mesh.selectedFaces)selected[f]=true;
    for(std::size_t fi=0;fi<mesh.faces.size();++fi)
    {
        const auto face=mesh.faces[fi];
        if(!selected[fi]){output.push_back(face);continue;}
        const auto center=Center(mesh,face.vertices);
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(auto vi:face.vertices)
        {
            const auto p=mesh.vertices[vi].position;
            mesh.vertices.push_back({Add(Mul(p,1.0f-amount),Mul(center,amount)),face.normal});
        }
        for(std::size_t i=0;i<face.vertices.size();++i)
        {
            const auto j=(i+1)%face.vertices.size();
            output.push_back({{face.vertices[i],face.vertices[j],base+static_cast<std::uint32_t>(j),base+static_cast<std::uint32_t>(i)},{}});
        }
        MeshFace inner;
        for(std::size_t i=0;i<face.vertices.size();++i)inner.vertices.push_back(base+static_cast<std::uint32_t>(i));
        output.push_back(std::move(inner));
    }
    mesh.faces=std::move(output);mesh.ClearSelection();mesh.RebuildTopology();
    if(!ValidResult(before,mesh)){mesh=before;return false;}
    return true;
}

bool MeshOperations::LoopCut(Mesh& mesh,float factor)
{
    // This implementation is a single-quad face split, not a continuous loop cutter.
    // Reject multi-face requests until a complete ring traversal/slide algorithm exists.
    if(mesh.selectedFaces.size()!=1||!std::isfinite(factor)||factor<=0.0f||factor>=1.0f||!ValidInput(mesh))return false;
    const Mesh before=mesh;
    const auto selectedFace=mesh.selectedFaces.front();
    const auto face=mesh.faces[selectedFace];
    if(face.vertices.size()!=4)return false;
    const auto v=face.vertices;
    const auto midpoint=[&](std::uint32_t a,std::uint32_t b)
    {
        const auto p=Add(Mul(mesh.vertices[a].position,1.0f-factor),Mul(mesh.vertices[b].position,factor));
        const auto index=static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({p,{}});return index;
    };
    const auto ab=midpoint(v[0],v[1]);
    const auto dc=midpoint(v[2],v[3]);
    const auto keyAB=EdgeKey(v[0],v[1]),keyDC=EdgeKey(v[2],v[3]);

    std::vector<MeshFace> output;
    output.reserve(mesh.faces.size()+1);
    for(std::size_t fi=0;fi<mesh.faces.size();++fi)
    {
        if(fi==selectedFace)
        {
            output.push_back({{v[0],ab,dc,v[3]},{}});
            output.push_back({{ab,v[1],v[2],dc},{}});
            continue;
        }
        auto neighbor=mesh.faces[fi];
        std::vector<std::uint32_t> split;
        for(std::size_t i=0;i<neighbor.vertices.size();++i)
        {
            const auto a=neighbor.vertices[i],b=neighbor.vertices[(i+1)%neighbor.vertices.size()];
            split.push_back(a);
            const auto key=EdgeKey(a,b);
            if(key==keyAB)split.push_back(ab);
            else if(key==keyDC)split.push_back(dc);
        }
        neighbor.vertices=std::move(split);
        output.push_back(std::move(neighbor));
    }
    mesh.faces=std::move(output);mesh.ClearSelection();mesh.RebuildTopology();
    if(!ValidResult(before,mesh)){mesh=before;return false;}
    return true;
}

bool MeshOperations::BevelSelectedEdges(Mesh& mesh,float amount)
{
    if(mesh.selectedEdges.empty()||!std::isfinite(amount)||amount<=0.0f||amount>=0.5f||!ValidInput(mesh))return false;
    const Mesh before=mesh;
    std::unordered_map<std::uint64_t,std::vector<std::size_t>> adjacent;
    for(std::size_t fi=0;fi<mesh.faces.size();++fi)
    {
        const auto& f=mesh.faces[fi];
        for(std::size_t i=0;i<f.vertices.size();++i)
            adjacent[EdgeKey(f.vertices[i],f.vertices[(i+1)%f.vertices.size()])].push_back(fi);
    }
    for(auto ei:mesh.selectedEdges)
    {
        const auto e=mesh.edges[ei];
        const auto it=adjacent.find(EdgeKey(e.a,e.b));
        if(it==adjacent.end()||it->second.size()!=2)return false;
        if(mesh.faces[it->second[0]].vertices.size()!=4||mesh.faces[it->second[1]].vertices.size()!=4)return false;
    }
    auto faces=mesh.faces;
    for(auto ei:mesh.selectedEdges)
    {
        const auto e=mesh.edges[ei];
        std::vector<std::uint32_t> bridge;
        for(auto fi:adjacent[EdgeKey(e.a,e.b)])
        {
            auto& f=faces[fi];
            const auto found=std::find(f.vertices.begin(),f.vertices.end(),e.a);
            if(found==f.vertices.end())continue;
            const auto pos=static_cast<std::size_t>(found-f.vertices.begin()),n=f.vertices.size();
            const auto next=(pos+1)%n,previous=(pos+n-1)%n;
            const bool forward=f.vertices[next]==e.b,reverse=f.vertices[previous]==e.b;
            if(!forward&&!reverse)continue;
            const auto start=forward?pos:previous,end=forward?next:pos;
            const auto prev=f.vertices[(start+n-1)%n],after=f.vertices[(end+1)%n];
            const auto startVertex=forward?e.a:e.b,endVertex=forward?e.b:e.a;
            const auto a=static_cast<std::uint32_t>(mesh.vertices.size());
            mesh.vertices.push_back({Add(Mul(mesh.vertices[startVertex].position,1-amount),Mul(mesh.vertices[prev].position,amount)),{}});
            const auto b=static_cast<std::uint32_t>(mesh.vertices.size());
            mesh.vertices.push_back({Add(Mul(mesh.vertices[endVertex].position,1-amount),Mul(mesh.vertices[after].position,amount)),{}});
            bridge.push_back(a);bridge.push_back(b);
            f.vertices[start]=a;f.vertices[end]=b;
        }
        if(bridge.size()==4)faces.push_back({{bridge[0],bridge[1],bridge[3],bridge[2]},{}});
    }
    mesh.faces=std::move(faces);mesh.ClearSelection();mesh.RebuildTopology();
    if(!ValidResult(before,mesh)){mesh=before;return false;}
    return true;
}
}
