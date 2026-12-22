#include "../LightingSystem.hpp"
#include "../ClusteredLighting.hpp"
#include <cassert>
#include <cmath>
using namespace GPlatform::Lighting;
int main(){
 LightingSystem lights; LightError error=LightError::InvalidValue;
 DirectionalLight d{}; d.direction={0,-2,0}; assert(lights.AddDirectional(d,&error)); assert(error==LightError::None);
 PointLight p{}; p.position={1,2,3}; p.range=25; p.attenuation={1,.09F,.032F}; assert(lights.AddPoint(p));
 SpotLight s{}; s.position={0,4,0}; s.direction={0,-4,0}; s.innerAngle=.2F; s.outerAngle=.4F; assert(lights.AddSpot(s));
 auto gpu=lights.BuildGpuUpload(); assert(gpu.counts.x==1&&gpu.counts.y==1&&gpu.counts.z==1);
 assert(std::abs(gpu.directional[0].direction.y+1)<1e-6F);
 d.direction={1.0e30F,1.0e30F,0}; LightingSystem largeDirection; assert(largeDirection.AddDirectional(d)); auto normalized=largeDirection.BuildGpuUpload(); assert(std::abs(normalized.directional[0].direction.x-0.7071067F)<1e-5F); assert(gpu.point[0].positionRange.w==25);
 assert(std::abs(gpu.spot[0].directionOuterCos.w-std::cos(.4F))<1e-6F);
 assert(std::abs(gpu.spot[0].attenuationInnerCos.w-std::cos(.2F))<1e-6F);
 auto bad=d; bad.direction={}; assert(!lights.AddDirectional(bad,&error)&&error==LightError::InvalidValue);
 auto badAtt=p; badAtt.attenuation={0,0,0}; assert(!lights.AddPoint(badAtt,&error));
 auto off=p; off.enabled=false; assert(lights.AddPoint(off)); assert(lights.BuildGpuUpload().counts.y==1);
 LightingSystem limits;
 for(std::size_t i=0;i<MaxDirectionalLights;++i)assert(limits.AddDirectional(d));
 assert(!limits.AddDirectional(d,&error)&&error==LightError::CapacityExceeded);
 for(std::size_t i=0;i<MaxPointLights;++i)assert(limits.AddPoint(p));
 assert(!limits.AddPoint(p,&error)&&error==LightError::CapacityExceeded);
 for(std::size_t i=0;i<MaxSpotLights;++i)assert(limits.AddSpot(s));
 assert(!limits.AddSpot(s,&error)&&error==LightError::CapacityExceeded);
 limits.Clear(); auto empty=limits.BuildGpuUpload(); assert(empty.counts.x==0&&empty.counts.y==0&&empty.counts.z==0);
 assert(LightingSystem::GpuUploadContract().size()>32); return 0;
}

// Cluster assignment regression coverage is compiled into this owning test target.
