#include "GPlatform/Modeling/Geometry/PrimitiveFactory.hpp"
#include <cstdlib>
#include <limits>
#include <string>
namespace { void Require(bool v){if(!v)std::abort();} }
int main(){using namespace GPlatform::Modeling;
 const PrimitiveType types[]={PrimitiveType::Cube,PrimitiveType::Plane,PrimitiveType::Circle,PrimitiveType::UVSphere,PrimitiveType::Cylinder,PrimitiveType::Cone,PrimitiveType::Torus,PrimitiveType::Capsule};
 for(auto t:types){PrimitiveSettings s;s.type=t;s.segments=16;s.rings=8;Mesh m;std::string e;Require(PrimitiveFactory::Validate(s,&e));Require(PrimitiveFactory::TryCreate(s,m,&e));Require(e.empty()&&!m.vertices.empty()&&m.Validate());Require(m.indices.empty()==(t==PrimitiveType::Circle));}
 PrimitiveSettings s;s.type=PrimitiveType::UVSphere;s.segments=24;s.rings=12;s.radius=2.5f;Mesh out;std::string e;Require(PrimitiveFactory::TryCreate(s,out,&e));Require(out.vertices.size()==24u*13u);
 Mesh keep=PrimitiveFactory::Cube(3);Require(!PrimitiveFactory::TryCreate(PrimitiveSettings{PrimitiveType::Cylinder,1,32,16,-1},keep,&e));Require(keep.vertices.size()==8&&!e.empty());
 s.radius=std::numeric_limits<float>::quiet_NaN();Require(!PrimitiveFactory::Validate(s,&e));s.type=PrimitiveType::Torus;s.majorRadius=1;s.minorRadius=1;Require(!PrimitiveFactory::Validate(s,&e));
 s.type=PrimitiveType::Capsule;s.radius=.5f;s.cylinderHeight=-1;Require(!PrimitiveFactory::Validate(s,&e));s.type=PrimitiveType::UVSphere;s.segments=513;s.rings=8;s.radius=1;Require(!PrimitiveFactory::Validate(s,&e));
 auto editable=PrimitiveFactory::Cube();editable.SelectVertex(0);auto old=editable.vertices[0].position;editable.TransformSelected({1,0,0},{0,0,0},{1,1,1},SelectionMode::Vertex);Require(editable.vertices[0].position.x==old.x+1);return 0;}
