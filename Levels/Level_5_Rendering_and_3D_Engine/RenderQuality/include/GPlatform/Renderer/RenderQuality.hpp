#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
namespace GPlatform::Renderer::Quality {
struct Vec3 { float x=0, y=0, z=0; };
struct LinearHdrFrame { std::uint32_t width=0,height=0; std::vector<Vec3> pixels; [[nodiscard]] bool IsValid() const noexcept; };
struct DirectionalLight { Vec3 direction{0,-1,0},radiance{1,1,1}; float intensity=1; };
struct Surface { Vec3 albedo{1,1,1},normal{0,1,0}; float ambientOcclusion=1; };
struct ShadowMap { std::uint32_t width=0,height=0; std::vector<float> depth; [[nodiscard]] bool IsValid() const noexcept; [[nodiscard]] float Visibility(float u,float v,float receiverDepth,float bias=0.001f) const noexcept; };
enum class ToneMapper { None,Reinhard,Aces };
struct PostProcessSettings { float exposureEv=0,bloomThreshold=1,bloomIntensity=0; ToneMapper toneMapper=ToneMapper::Aces; bool encodeSrgb=true; };
struct QualityMetrics { bool allFinite=true; std::size_t pixelCount=0; double meanLuminance=0,minLuminance=0,maxLuminance=0,lowClippedRatio=0,highClippedRatio=0,dynamicRangeStops=0; };
[[nodiscard]] Vec3 EvaluateLighting(const Surface&,const DirectionalLight&,float shadowVisibility) noexcept;
[[nodiscard]] LinearHdrFrame ApplyPostProcessing(const LinearHdrFrame&,const PostProcessSettings&);
[[nodiscard]] QualityMetrics MeasureQuality(const LinearHdrFrame&,float clippingEpsilon=1.0e-4f) noexcept;
[[nodiscard]] double PeakSignalToNoiseRatio(const LinearHdrFrame&,const LinearHdrFrame&,float peak=1.0f) noexcept;
}
