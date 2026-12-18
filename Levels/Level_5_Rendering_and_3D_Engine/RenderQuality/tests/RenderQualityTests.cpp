#include "GPlatform/Renderer/RenderQuality.hpp"
#include <cassert>
#include <cmath>
#include <limits>
using namespace GPlatform::Renderer::Quality;
int main(){
 LinearHdrFrame hdr{2,1,{{2,1,.5f},{.25f,.25f,.25f}}};assert(hdr.IsValid());assert((!LinearHdrFrame{2,2,{{1,1,1}}}.IsValid()));
 DirectionalLight light{};light.direction={0,-1,0};light.radiance={2,2,2};light.intensity=3;Surface surface{};
 const Vec3 lit=EvaluateLighting(surface,light,1);assert(lit.x>5.9f);const Vec3 dark=EvaluateLighting(surface,light,0);assert(dark.x<lit.x&&dark.x>0);
 assert(EvaluateLighting(surface,light,NAN).x==0);
 ShadowMap map{3,3,std::vector<float>(9,.2f)};assert(map.IsValid());assert(map.Visibility(.5f,.5f,.8f)==0);assert(map.Visibility(.5f,.5f,.1f)==1);assert(map.Visibility(-1,.5f,.5f)==1);
 PostProcessSettings settings{};settings.exposureEv=1;settings.encodeSrgb=false;auto mapped=ApplyPostProcessing(hdr,settings);assert(mapped.IsValid());assert(mapped.pixels[0].x>mapped.pixels[1].x);assert(mapped.pixels[0].x<=1);
 assert((!ApplyPostProcessing(hdr,PostProcessSettings{NAN}).IsValid()));
 auto metrics=MeasureQuality(mapped);assert(metrics.allFinite&&metrics.pixelCount==2&&metrics.meanLuminance>0&&metrics.highClippedRatio==0);
 assert(std::isinf(PeakSignalToNoiseRatio(mapped,mapped)));auto changed=mapped;changed.pixels[0].x*=.5f;assert(PeakSignalToNoiseRatio(mapped,changed)>0);
 assert(PeakSignalToNoiseRatio(mapped,LinearHdrFrame{1,1,{{0,0,0}}})==0);
 auto invalid=hdr;invalid.pixels[0].y=NAN;assert(!MeasureQuality(invalid).allFinite);assert((!ApplyPostProcessing(invalid,settings).IsValid()));
 return 0;
}
