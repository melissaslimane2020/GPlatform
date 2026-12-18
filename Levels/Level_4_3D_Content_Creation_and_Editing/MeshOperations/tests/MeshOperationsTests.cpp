#include "GPlatform/Modeling/Geometry/MeshOperations.hpp"
#include "GPlatform/Modeling/Geometry/PrimitiveFactory.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <unordered_map>

namespace
{
using namespace GPlatform::Modeling;
void Require(bool value){if(!value)std::abort();}
bool Same(const Vec3&a,const Vec3&b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
bool Same(const Mesh&a,const Mesh&b)
{
    if(a.name!=b.name||a.vertices.size()!=b.vertices.size()||a.edges!=b.edges||a.indices!=b.indices||
       a.selectedVertices!=b.selectedVertices||a.selectedEdges!=b.selectedEdges||a.selectedFaces!=b.selectedFaces||
       a.faces.size()!=b.faces.size()||a.selectionMode!=b.selectionMode)return false;
    for(std::size_t i=0;i<a.vertices.size();++i)
        if(!Same(a.vertices[i].position,b.vertices[i].position)||!Same(a.vertices[i].normal,b.vertices[i].normal))return false;
    for(std::size_t i=0;i<a.faces.size();++i)
        if(a.faces[i].vertices!=b.faces[i].vertices||!Same(a.faces[i].normal,b.faces[i].normal))return false;
    return true;
}
std::unordered_map<std::uint64_t,std::size_t> EdgeUse(const Mesh&m)
{
    std::unordered_map<std::uint64_t,std::size_t> uses;
    for(const auto&f:m.faces)for(std::size_t i=0;i<f.vertices.size();++i)
    {
        auto a=f.vertices[i],b=f.vertices[(i+1)%f.vertices.size()];
        if(a>b)std::swap(a,b);
        ++uses[(static_cast<std::uint64_t>(a)<<32)|b];
    }
    return uses;
}
bool ClosedManifold(const Mesh&m)
{
    const auto uses=EdgeUse(m);
    return !uses.empty()&&std::all_of(uses.begin(),uses.end(),[](const auto&e){return e.second==2;});
}
bool FiniteMesh(const Mesh&m)
{
    for(const auto&v:m.vertices)
        if(!std::isfinite(v.position.x)||!std::isfinite(v.position.y)||!std::isfinite(v.position.z)||
           !std::isfinite(v.normal.x)||!std::isfinite(v.normal.y)||!std::isfinite(v.normal.z))return false;
    for(const auto&f:m.faces)
        if(!std::isfinite(f.normal.x)||!std::isfinite(f.normal.y)||!std::isfinite(f.normal.z))return false;
    return true;
}
template<class Operation>void RequireAtomicFailure(Mesh&m,Operation operation)
{
    const Mesh before=m;Require(!operation());Require(Same(m,before));
}
}
int main()
{
    using namespace GPlatform::Modeling;
    auto extruded=PrimitiveFactory::Cube();extruded.SelectFace(1);
    Require(MeshOperations::ExtrudeFaces(extruded,0.5f));
    Require(extruded.Validate()&&extruded.faces.size()==10&&ClosedManifold(extruded)&&FiniteMesh(extruded));
    Require(extruded.selectedFaces.size()==5);
    for(const auto faceIndex:extruded.selectedFaces)
    {
        bool generated=false;
        for(const auto vertexIndex:extruded.faces[faceIndex].vertices)generated=generated||vertexIndex>=8;
        Require(generated);
    }

    auto inset=PrimitiveFactory::Cube();inset.SelectFace(1);
    Require(MeshOperations::InsetFaces(inset,0.2f));
    Require(inset.Validate()&&inset.faces.size()==10&&ClosedManifold(inset)&&FiniteMesh(inset));

    auto cut=PrimitiveFactory::Cube();cut.SelectFace(1);
    Require(MeshOperations::LoopCut(cut));
    Require(cut.Validate()&&cut.faces.size()==7&&ClosedManifold(cut)&&FiniteMesh(cut));

    auto composite=PrimitiveFactory::Cube();composite.SelectFace(1);
    Require(MeshOperations::ExtrudeFaces(composite,0.25f)&&ClosedManifold(composite));
    composite.SelectFace(0);
    Require(MeshOperations::InsetFaces(composite,0.15f)&&ClosedManifold(composite));
    composite.SelectFace(0);
    Require(MeshOperations::LoopCut(composite,0.4f)&&ClosedManifold(composite)&&FiniteMesh(composite));

    auto bevel=PrimitiveFactory::Cube();bevel.SelectEdge(0);
    const bool bevelApplied=MeshOperations::BevelSelectedEdges(bevel,0.1f);
    if(bevelApplied)Require(bevel.Validate()&&ClosedManifold(bevel)&&FiniteMesh(bevel));
    else Require(ClosedManifold(bevel));

    auto badFace=PrimitiveFactory::Cube();badFace.selectedFaces.push_back(static_cast<std::uint32_t>(badFace.faces.size()+2));
    RequireAtomicFailure(badFace,[&]{return MeshOperations::ExtrudeFaces(badFace,0.5f);});
    auto badEdge=PrimitiveFactory::Cube();badEdge.selectedEdges.push_back(static_cast<std::uint32_t>(badEdge.edges.size()+1));
    RequireAtomicFailure(badEdge,[&]{return MeshOperations::BevelSelectedEdges(badEdge,0.1f);});
    auto badExtrude=PrimitiveFactory::Cube();badExtrude.SelectFace(1);
    RequireAtomicFailure(badExtrude,[&]{return MeshOperations::ExtrudeFaces(badExtrude,std::numeric_limits<float>::infinity());});
    RequireAtomicFailure(badExtrude,[&]{return MeshOperations::ExtrudeFaces(badExtrude,0.0f);});
    auto badInset=PrimitiveFactory::Cube();badInset.SelectFace(1);
    RequireAtomicFailure(badInset,[&]{return MeshOperations::InsetFaces(badInset,0.0f);});
    RequireAtomicFailure(badInset,[&]{return MeshOperations::InsetFaces(badInset,1.0f);});
    auto badCut=PrimitiveFactory::Cube();badCut.SelectFace(1);
    RequireAtomicFailure(badCut,[&]{return MeshOperations::LoopCut(badCut,std::numeric_limits<float>::quiet_NaN());});
    auto multiCut=PrimitiveFactory::Cube();multiCut.SelectFace(1);multiCut.SelectFace(3,true);
    RequireAtomicFailure(multiCut,[&]{return MeshOperations::LoopCut(multiCut);});
    auto disconnectedExtrude=PrimitiveFactory::Cube();disconnectedExtrude.SelectFace(0);disconnectedExtrude.SelectFace(1,true);
    Require(MeshOperations::ExtrudeFaces(disconnectedExtrude,0.2f)&&ClosedManifold(disconnectedExtrude));
    Require(disconnectedExtrude.selectedFaces.size()==10);
    for(const auto faceIndex:disconnectedExtrude.selectedFaces)
    {
        bool generated=false;
        for(const auto vertexIndex:disconnectedExtrude.faces[faceIndex].vertices)generated=generated||vertexIndex>=8;
        Require(generated);
    }
    auto adjacentExtrude=PrimitiveFactory::Cube();adjacentExtrude.SelectFace(0);adjacentExtrude.SelectFace(2,true);
    RequireAtomicFailure(adjacentExtrude,[&]{return MeshOperations::ExtrudeFaces(adjacentExtrude,0.2f);});
    auto adjacentInset=PrimitiveFactory::Cube();adjacentInset.SelectFace(0);adjacentInset.SelectFace(2,true);
    RequireAtomicFailure(adjacentInset,[&]{return MeshOperations::InsetFaces(adjacentInset,0.2f);});
    auto empty=PrimitiveFactory::Cube();
    RequireAtomicFailure(empty,[&]{return MeshOperations::ExtrudeFaces(empty,0.2f);});
    return 0;
}
