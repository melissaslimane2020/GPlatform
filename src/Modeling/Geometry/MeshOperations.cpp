#include "GPlatform/Modeling/Geometry/MeshOperations.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace GPlatform::Modeling
{
    namespace
    {
        Vec3 Add(const Vec3& a,const Vec3& b){return a+b;}
        Vec3 Sub(const Vec3& a,const Vec3& b){return a-b;}
        Vec3 Mul(const Vec3& a,float s){return a*s;}
        Vec3 Center(const Mesh& m,const std::vector<std::uint32_t>& ids)
        {
            Vec3 c{}; for(auto i:ids) c=Add(c,m.vertices[i].position);
            return ids.empty()?c:Mul(c,1.0f/static_cast<float>(ids.size()));
        }
        bool ValidSelection(const Mesh& m)
        {
            for(auto f:m.selectedFaces) if(f>=m.faces.size()) return false;
            for(auto e:m.selectedEdges) if(e>=m.edges.size()) return false;
            return true;
        }
    }

    bool MeshOperations::ExtrudeFaces(Mesh& mesh,float distance)
    {
        if(mesh.selectedFaces.empty() || !std::isfinite(distance) || !ValidSelection(mesh)) return false;
        const Mesh before=mesh;
        std::vector<MeshFace> output;
        std::vector<bool> selected(mesh.faces.size(),false);
        for(auto f:mesh.selectedFaces) selected[f]=true;
        for(std::size_t fi=0;fi<mesh.faces.size();++fi)
        {
            const auto face=mesh.faces[fi];
            if(!selected[fi]) { output.push_back(face); continue; }
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            for(auto vi:face.vertices)
                mesh.vertices.push_back({mesh.vertices[vi].position+Mul(face.normal,distance),face.normal});
            for(std::size_t i=0;i<face.vertices.size();++i)
            {
                const auto j=(i+1)%face.vertices.size();
                output.push_back({{face.vertices[i], face.vertices[j], static_cast<std::uint32_t>(base + j), static_cast<std::uint32_t>(base + i)}, {}});
            }
            MeshFace cap; cap.vertices.reserve(face.vertices.size());
            for(std::size_t i=0;i<face.vertices.size();++i) cap.vertices.push_back(base+static_cast<std::uint32_t>(i));
            output.push_back(std::move(cap));
        }
        mesh.faces=std::move(output); mesh.ClearSelection(); mesh.RebuildTopology();
        if(!mesh.Validate()) {mesh=before;return false;}
        for(std::size_t i=0;i<mesh.faces.size();++i)
            if(i>=before.faces.size()) mesh.SelectFace(static_cast<std::uint32_t>(i),true);
        return true;
    }

    bool MeshOperations::InsetFaces(Mesh& mesh,float amount)
    {
        if(mesh.selectedFaces.empty() || !std::isfinite(amount) || amount<=0.0f || amount>=1.0f || !ValidSelection(mesh)) return false;
        const Mesh before=mesh;
        std::vector<MeshFace> output;
        std::vector<bool> selected(mesh.faces.size(),false);
        for(auto f:mesh.selectedFaces) selected[f]=true;
        for(std::size_t fi=0;fi<mesh.faces.size();++fi)
        {
            const auto face=mesh.faces[fi];
            if(!selected[fi]) {output.push_back(face);continue;}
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
            for(std::size_t i=0;i<face.vertices.size();++i) inner.vertices.push_back(base+static_cast<std::uint32_t>(i));
            output.push_back(std::move(inner));
        }
        mesh.faces=std::move(output); mesh.ClearSelection(); mesh.RebuildTopology();
        if(!mesh.Validate()) {mesh=before;return false;}
        return true;
    }

    bool MeshOperations::LoopCut(Mesh& mesh,float factor)
    {
        if(mesh.selectedFaces.empty() || !std::isfinite(factor) || factor<=0.0f || factor>=1.0f || !ValidSelection(mesh)) return false;
        const Mesh before=mesh;
        std::vector<MeshFace> output;
        std::vector<bool> selected(mesh.faces.size(),false);
        for(auto f:mesh.selectedFaces) selected[f]=true;
        for(std::size_t fi=0;fi<mesh.faces.size();++fi)
        {
            const auto face=mesh.faces[fi];
            if(!selected[fi]) {output.push_back(face);continue;}
            if(face.vertices.size()!=4) {mesh=before;return false;}
            const auto v=face.vertices;
            const auto midpoint=[&](std::uint32_t a,std::uint32_t b)
            {
                const auto p=Add(Mul(mesh.vertices[a].position,1.0f-factor),Mul(mesh.vertices[b].position,factor));
                const auto id=static_cast<std::uint32_t>(mesh.vertices.size());
                mesh.vertices.push_back({p,{}}); return id;
            };
            const auto ab=midpoint(v[0],v[1]), dc=midpoint(v[3],v[2]);
            output.push_back({{v[0],ab,dc,v[3]},{}});
            output.push_back({{ab,v[1],v[2],dc},{}});
        }
        mesh.faces=std::move(output); mesh.ClearSelection(); mesh.RebuildTopology();
        if(!mesh.Validate()) {mesh=before;return false;}
        return true;
    }

    bool MeshOperations::BevelSelectedEdges(Mesh& mesh,float amount)
    {
        if(mesh.selectedEdges.empty() || !std::isfinite(amount) || amount<=0.0f || amount>=0.5f || !ValidSelection(mesh)) return false;
        // Edge bevel is intentionally restricted to manifold quad meshes until corner
        // intersection resolution is available; unsupported topology is left unchanged.
        const Mesh before=mesh;
        std::unordered_map<std::uint64_t,std::vector<std::size_t>> adjacent;
        for(std::size_t fi=0;fi<mesh.faces.size();++fi)
        {
            const auto& f=mesh.faces[fi];
            for(std::size_t i=0;i<f.vertices.size();++i)
            {
                auto a=f.vertices[i],b=f.vertices[(i+1)%f.vertices.size()];
                if(a>b) std::swap(a,b);
                adjacent[(static_cast<std::uint64_t>(a)<<32)|b].push_back(fi);
            }
        }
        for(auto ei:mesh.selectedEdges)
        {
            const auto e=mesh.edges[ei];
            const auto key=(static_cast<std::uint64_t>(e.a)<<32)|e.b;
            const auto it=adjacent.find(key);
            if(it==adjacent.end() || it->second.size()!=2) return false;
            if(mesh.faces[it->second[0]].vertices.size()!=4 || mesh.faces[it->second[1]].vertices.size()!=4) return false;
        }
        // A safe, deterministic edge chamfer for selected manifold edges: split each
        // incident quad boundary at two points and bridge the two inset strips.
        std::vector<MeshFace> faces=mesh.faces;
        for(auto ei:mesh.selectedEdges)
        {
            const auto e=mesh.edges[ei];
            const auto key=(static_cast<std::uint64_t>(e.a)<<32)|e.b;
            const auto adjacentFaces=adjacent[key];
            std::vector<std::uint32_t> bridge;
            for(auto fi:adjacentFaces)
            {
                auto& f=faces[fi];
                auto it=std::find(f.vertices.begin(),f.vertices.end(),e.a);
                if(it==f.vertices.end()) continue;
                const auto pos=static_cast<std::size_t>(it-f.vertices.begin());
                const auto next=(pos+1)%f.vertices.size();
                if(f.vertices[next]!=e.b) continue;
                const auto prev=f.vertices[(pos+f.vertices.size()-1)%f.vertices.size()];
                const auto after=f.vertices[(next+1)%f.vertices.size()];
                const auto pA=mesh.vertices[e.a].position, pB=mesh.vertices[e.b].position;
                const auto pPrev=mesh.vertices[prev].position,pAfter=mesh.vertices[after].position;
                const auto a1=static_cast<std::uint32_t>(mesh.vertices.size());
                mesh.vertices.push_back({Add(Mul(pA,1-amount),Mul(pPrev,amount)),{}});
                const auto b1=static_cast<std::uint32_t>(mesh.vertices.size());
                mesh.vertices.push_back({Add(Mul(pB,1-amount),Mul(pAfter,amount)),{}});
                bridge.push_back(a1); bridge.push_back(b1);
                f.vertices.erase(f.vertices.begin()+static_cast<std::ptrdiff_t>(next));
                f.vertices.erase(f.vertices.begin()+static_cast<std::ptrdiff_t>(pos));
                f.vertices.insert(f.vertices.begin()+static_cast<std::ptrdiff_t>(pos),{a1,b1});
            }
            if(bridge.size()==4) faces.push_back({{bridge[0],bridge[1],bridge[3],bridge[2]},{}});
        }
        mesh.faces=std::move(faces); mesh.ClearSelection(); mesh.RebuildTopology();
        if(!mesh.Validate()) {mesh=before;return false;}
        return true;
    }
}
