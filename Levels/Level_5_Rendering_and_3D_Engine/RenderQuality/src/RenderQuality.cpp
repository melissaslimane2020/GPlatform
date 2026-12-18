#include "GPlatform/Renderer/RenderQuality.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace GPlatform::Renderer::Quality {
namespace {
constexpr float Epsilon = 1.0e-6f;
bool Finite(const Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
float Saturate(float v) noexcept { return std::clamp(v, 0.0f, 1.0f); }
float Luminance(const Vec3& v) noexcept { return .2126f*v.x + .7152f*v.y + .0722f*v.z; }
float EncodeSrgb(float v) noexcept {
    v = std::max(v, 0.0f);
    return v <= .0031308f ? 12.92f*v : 1.055f*std::pow(v, 1.0f/2.4f)-.055f;
}
float ToneMap(float v, ToneMapper mapper) noexcept {
    v = std::max(v, 0.0f);
    switch (mapper) {
    case ToneMapper::None: return v;
    case ToneMapper::Reinhard: return v/(1.0f+v);
    case ToneMapper::Aces: return Saturate(v*(2.51f*v+.03f)/(v*(2.43f*v+.59f)+.14f));
    }
    return v;
}
Vec3 Add(Vec3 a, Vec3 b) noexcept { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
Vec3 Scale(Vec3 a, float s) noexcept { return {a.x*s,a.y*s,a.z*s}; }
Vec3 Multiply(Vec3 a, Vec3 b) noexcept { return {a.x*b.x,a.y*b.y,a.z*b.z}; }
}
bool LinearHdrFrame::IsValid() const noexcept {
    return width>0 && height>0 && static_cast<std::uint64_t>(width)*height==pixels.size();
}
bool ShadowMap::IsValid() const noexcept {
    return width>0 && height>0 && static_cast<std::uint64_t>(width)*height==depth.size() &&
        std::all_of(depth.begin(),depth.end(),[](float d){return std::isfinite(d)&&d>=0&&d<=1;});
}
float ShadowMap::Visibility(float u,float v,float receiverDepth,float bias) const noexcept {
    if (!IsValid() || !std::isfinite(u) || !std::isfinite(v) || !std::isfinite(receiverDepth) ||
        !std::isfinite(bias) || receiverDepth<0 || receiverDepth>1 || bias<0 || u<0 || u>1 || v<0 || v>1) return 1.0f;
    const int cx=std::clamp(static_cast<int>(u*static_cast<float>(width)),0,static_cast<int>(width)-1);
    const int cy=std::clamp(static_cast<int>(v*static_cast<float>(height)),0,static_cast<int>(height)-1);
    float lit=0;
    for(int oy=-1;oy<=1;++oy) for(int ox=-1;ox<=1;++ox) {
        const int x=std::clamp(cx+ox,0,static_cast<int>(width)-1);
        const int y=std::clamp(cy+oy,0,static_cast<int>(height)-1);
        const float stored=depth[static_cast<std::size_t>(y)*width+static_cast<std::size_t>(x)];
        if(receiverDepth-bias<=stored) lit+=1.0f;
    }
    return lit/9.0f;
}
Vec3 EvaluateLighting(const Surface& surface,const DirectionalLight& light,float shadowVisibility) noexcept {
    if(!Finite(surface.albedo)||!Finite(surface.normal)||!Finite(light.direction)||!Finite(light.radiance)||
       !std::isfinite(light.intensity)||!std::isfinite(surface.ambientOcclusion)||
       !std::isfinite(shadowVisibility)||light.intensity<0) return {};
    const float nl=std::sqrt(surface.normal.x*surface.normal.x+surface.normal.y*surface.normal.y+surface.normal.z*surface.normal.z);
    const float ll=std::sqrt(light.direction.x*light.direction.x+light.direction.y*light.direction.y+light.direction.z*light.direction.z);
    if(nl<=Epsilon||ll<=Epsilon) return {};
    const Vec3 n=Scale(surface.normal,1.0f/nl), l=Scale(light.direction,-1.0f/ll);
    const float diffuse=Saturate(n.x*l.x+n.y*l.y+n.z*l.z);
    const Vec3 ambient=Scale(surface.albedo,.03f*Saturate(surface.ambientOcclusion));
    const Vec3 direct=Scale(Multiply(surface.albedo,light.radiance),light.intensity*diffuse*Saturate(shadowVisibility));
    return Add(ambient,direct);
}
LinearHdrFrame ApplyPostProcessing(const LinearHdrFrame& input,const PostProcessSettings& settings) {
    if(!input.IsValid()||!std::isfinite(settings.exposureEv)||!std::isfinite(settings.bloomThreshold)||
       !std::isfinite(settings.bloomIntensity)||settings.bloomThreshold<0||settings.bloomIntensity<0) return {};
    LinearHdrFrame output{input.width,input.height,std::vector<Vec3>(input.pixels.size())};
    const float exposure=std::exp2(settings.exposureEv);
    for(std::uint32_t y=0;y<input.height;++y) for(std::uint32_t x=0;x<input.width;++x) {
        const std::size_t index=static_cast<std::size_t>(y)*input.width+x;
        const Vec3 source=input.pixels[index];
        if(!Finite(source)) return {};
        Vec3 bloom{};
        float weight=0;
        if(settings.bloomIntensity>0) {
            for(int oy=-1;oy<=1;++oy) for(int ox=-1;ox<=1;++ox) {
                const int sx=std::clamp(static_cast<int>(x)+ox,0,static_cast<int>(input.width)-1);
                const int sy=std::clamp(static_cast<int>(y)+oy,0,static_cast<int>(input.height)-1);
                const Vec3 sample=input.pixels[static_cast<std::size_t>(sy)*input.width+static_cast<std::size_t>(sx)];
                if(!Finite(sample)) return {};
                bloom=Add(bloom,Scale(sample,std::max(0.0f,Luminance(sample)-settings.bloomThreshold)));
                weight+=1.0f;
            }
            bloom=Scale(bloom,settings.bloomIntensity/weight);
        }
        Vec3 color=Scale(Add(source,bloom),exposure);
        color={ToneMap(color.x,settings.toneMapper),ToneMap(color.y,settings.toneMapper),ToneMap(color.z,settings.toneMapper)};
        if(settings.encodeSrgb) color={EncodeSrgb(color.x),EncodeSrgb(color.y),EncodeSrgb(color.z)};
        output.pixels[index]=color;
    }
    return output;
}
QualityMetrics MeasureQuality(const LinearHdrFrame& frame,float clippingEpsilon) noexcept {
    QualityMetrics metrics{};
    if(!frame.IsValid()||!std::isfinite(clippingEpsilon)||clippingEpsilon<0) { metrics.allFinite=false; return metrics; }
    metrics.pixelCount=frame.pixels.size();
    double sum=0,minValue=std::numeric_limits<double>::infinity(),maxValue=0;
    std::size_t low=0,high=0;
    for(const Vec3& pixel:frame.pixels) {
        if(!Finite(pixel)) { metrics.allFinite=false; continue; }
        const double y=std::max(0.0f,Luminance(pixel));
        sum+=y; minValue=std::min(minValue,y); maxValue=std::max(maxValue,y);
        if(y<=clippingEpsilon) ++low;
        if(y>=1.0-clippingEpsilon) ++high;
    }
    if(!metrics.allFinite||metrics.pixelCount==0) return metrics;
    metrics.meanLuminance=sum/metrics.pixelCount;
    metrics.minLuminance=minValue; metrics.maxLuminance=maxValue;
    metrics.lowClippedRatio=static_cast<double>(low)/metrics.pixelCount;
    metrics.highClippedRatio=static_cast<double>(high)/metrics.pixelCount;
    metrics.dynamicRangeStops=minValue>clippingEpsilon&&maxValue>0?std::log2(maxValue/minValue):0;
    return metrics;
}
double PeakSignalToNoiseRatio(const LinearHdrFrame& reference,const LinearHdrFrame& candidate,float peak) noexcept {
    if(!reference.IsValid()||!candidate.IsValid()||reference.width!=candidate.width||
       reference.height!=candidate.height||!std::isfinite(peak)||peak<=0) return 0;
    double error=0;
    for(std::size_t i=0;i<reference.pixels.size();++i) {
        if(!Finite(reference.pixels[i])||!Finite(candidate.pixels[i])) return 0;
        const Vec3 d{reference.pixels[i].x-candidate.pixels[i].x,
                     reference.pixels[i].y-candidate.pixels[i].y,
                     reference.pixels[i].z-candidate.pixels[i].z};
        error+=static_cast<double>(d.x)*d.x+static_cast<double>(d.y)*d.y+static_cast<double>(d.z)*d.z;
    }
    const double mse=error/(reference.pixels.size()*3.0);
    return mse==0?std::numeric_limits<double>::infinity():10.0*std::log10(static_cast<double>(peak)*peak/mse);
}
}
