#include "GPlatform/Modeling/Geometry/MeshOperations.hpp"

// Compile-time contract guard: these planned algorithms must not be advertised by
// the public API until a real implementation and algorithm-specific tests exist.
namespace
{
using namespace GPlatform::Modeling;
template<class Operations,class MeshType>
concept HasBooleanUnion=requires(MeshType& a,const MeshType& b){Operations::BooleanUnion(a,b);};
template<class Operations,class MeshType>
concept HasSubdivision=requires(MeshType& a){Operations::Subdivide(a,1u);};
template<class Operations,class MeshType>
concept HasRemeshing=requires(MeshType& a,float voxel){Operations::Remesh(a,voxel);};
static_assert(!HasBooleanUnion<MeshOperations,Mesh>);
static_assert(!HasSubdivision<MeshOperations,Mesh>);
static_assert(!HasRemeshing<MeshOperations,Mesh>);
}
int main(){return 0;}
