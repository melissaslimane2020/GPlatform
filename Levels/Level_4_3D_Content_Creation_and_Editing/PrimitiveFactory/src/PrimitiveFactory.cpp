#include "GPlatform/Modeling/Geometry/PrimitiveFactory.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace GPlatform::Modeling
{
 namespace {
 constexpr float Pi=3.14159265358979323846f;
 std::uint32_t ClampSegments(std::uint32_t v,std::uint32_t min=3){return (std::max)(min,(std::min)(v,512u));}
 void AddQuad(Mesh& m,std::uint32_t a,std::uint32_t b,std::uint32_t c,std::uint32_t d){m.faces.push_back({{a,b,c,d},{}});}
 void AddTriangle(Mesh& m,std::uint32_t a,std::uint32_t b,std::uint32_t c){m.faces.push_back({{a,b,c},{}});}
 bool Positive(float v){return std::isfinite(v)&&v>0.0f;}
 bool Fail(std::string* out,const char* msg){if(out)*out=msg;return false;}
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

 bool PrimitiveFactory::Validate(const PrimitiveSettings& s,std::string* reason)
 {
  switch(s.type){
  case PrimitiveType::Cube: case PrimitiveType::Plane: if(!Positive(s.size))return Fail(reason,"Size must be finite and positive."); break;
  case PrimitiveType::Circle: if(s.segments<3||s.segments>512||!Positive(s.radius))return Fail(reason,"Circle requires 3..512 segments and a finite positive radius."); break;
  case PrimitiveType::UVSphere: if(s.segments<3||s.segments>512||s.rings<2||s.rings>256||!Positive(s.radius))return Fail(reason,"Sphere requires segments 3..512, rings 2..256, and a finite positive radius."); break;
  case PrimitiveType::Cylinder: case PrimitiveType::Cone: if(s.segments<3||s.segments>512||!Positive(s.radius)||!Positive(s.height))return Fail(reason,"Cylinder/cone dimensions or segment count are invalid."); break;
  case PrimitiveType::Torus: if(s.segments<3||s.segments>512||s.rings<3||s.rings>512||!Positive(s.majorRadius)||!Positive(s.minorRadius)||s.minorRadius>=s.majorRadius)return Fail(reason,"Torus requires segment counts 3..512 and 0 < minor radius < major radius."); break;
  case PrimitiveType::Capsule: if(s.segments<3||s.segments>512||s.rings<2||s.rings>128||!Positive(s.radius)||!std::isfinite(s.cylinderHeight)||s.cylinderHeight<0)return Fail(reason,"Capsule dimensions or tessellation are invalid."); break;
  default:return Fail(reason,"Unknown primitive type.");
  }
  if(reason)reason->clear(); return true;
 }
 bool PrimitiveFactory::TryCreate(const PrimitiveSettings& s,Mesh& output,std::string* reason)
 {
  if(!Validate(s,reason))return false;
  Mesh candidate;
  switch(s.type){
  case PrimitiveType::Cube:candidate=Cube(s.size);break;
  case PrimitiveType::Plane:candidate=Plane(s.size);break;
  case PrimitiveType::Circle:candidate=Circle(s.segments,s.radius);break;
  case PrimitiveType::UVSphere:candidate=UVSphere(s.segments,s.rings,s.radius);break;
  case PrimitiveType::Cylinder:candidate=Cylinder(s.segments,s.radius,s.height);break;
  case PrimitiveType::Cone:candidate=Cone(s.segments,s.radius,s.height);break;
  case PrimitiveType::Torus:candidate=Torus(s.segments,s.rings,s.majorRadius,s.minorRadius);break;
  case PrimitiveType::Capsule:candidate=Capsule(s.segments,s.rings,s.radius,s.cylinderHeight);break;
  default:return Fail(reason,"Unknown primitive type.");
  }
  output=std::move(candidate); if(reason)reason->clear(); return true;
 }
}
