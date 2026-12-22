#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace GPlatform::Lighting {
struct Float3 { float x{0}, y{0}, z{0}; };
struct Attenuation { float constant{1}, linear{0}, quadratic{0}; };
struct DirectionalLight { Float3 direction{0,-1,0}; Float3 color{1,1,1}; float intensity{1}; bool enabled{true}; };
struct PointLight { Float3 position{}; Float3 color{1,1,1}; float intensity{1}; float range{10}; Attenuation attenuation{}; bool enabled{true}; };
struct SpotLight { Float3 position{}; Float3 direction{0,-1,0}; Float3 color{1,1,1}; float intensity{1}; float range{10}; float innerAngle{0.35F}; float outerAngle{0.55F}; Attenuation attenuation{}; bool enabled{true}; };

inline constexpr std::size_t MaxDirectionalLights=4, MaxPointLights=256, MaxSpotLights=64;
enum class LightError : std::uint8_t { None, InvalidValue, CapacityExceeded };

// GPU records are explicit float4s. Do not upload CPU Float3/Light structs.
struct alignas(16) GpuFloat4 { float x{0}, y{0}, z{0}, w{0}; };
struct alignas(16) GpuDirectionalLight { GpuFloat4 direction, colorIntensity, metadata; };
struct alignas(16) GpuPointLight { GpuFloat4 positionRange, colorIntensity, attenuation; };
struct alignas(16) GpuSpotLight { GpuFloat4 positionRange, directionOuterCos, colorIntensity, attenuationInnerCos; };
struct alignas(16) GpuLightingUpload {
    GpuFloat4 counts; // directional, point, spot, reserved
    std::array<GpuDirectionalLight,MaxDirectionalLights> directional{};
    std::array<GpuPointLight,MaxPointLights> point{};
    std::array<GpuSpotLight,MaxSpotLights> spot{};
};
static_assert(sizeof(GpuFloat4)==16 && sizeof(GpuDirectionalLight)==48);
static_assert(sizeof(GpuPointLight)==48 && sizeof(GpuSpotLight)==64);
static_assert(alignof(GpuLightingUpload)==16);

class LightingSystem final {
public:
    [[nodiscard]] bool AddDirectional(const DirectionalLight& l, LightError* e=nullptr) noexcept {
        if(!ValidDirection(l.direction)||!ValidColor(l.color)||!Finite(l.intensity)||l.intensity<0) return Fail(LightError::InvalidValue,e);
        if(directionalCount_==directional_.size()) return Fail(LightError::CapacityExceeded,e);
        directional_[directionalCount_++]=l; return Succeed(e);
    }
    [[nodiscard]] bool AddPoint(const PointLight& l, LightError* e=nullptr) noexcept {
        if(!ValidVector(l.position)||!ValidColor(l.color)||!Finite(l.intensity)||l.intensity<0||!Finite(l.range)||l.range<=0||!ValidAttenuation(l.attenuation)) return Fail(LightError::InvalidValue,e);
        if(pointCount_==point_.size()) return Fail(LightError::CapacityExceeded,e);
        point_[pointCount_++]=l; return Succeed(e);
    }
    [[nodiscard]] bool AddSpot(const SpotLight& l, LightError* e=nullptr) noexcept {
        constexpr float halfPi=1.57079632679F;
        if(!ValidVector(l.position)||!ValidDirection(l.direction)||!ValidColor(l.color)||!Finite(l.intensity)||l.intensity<0||!Finite(l.range)||l.range<=0||!Finite(l.innerAngle)||!Finite(l.outerAngle)||l.innerAngle<0||l.innerAngle>l.outerAngle||l.outerAngle>=halfPi||!ValidAttenuation(l.attenuation)) return Fail(LightError::InvalidValue,e);
        if(spotCount_==spot_.size()) return Fail(LightError::CapacityExceeded,e);
        spot_[spotCount_++]=l; return Succeed(e);
    }
    void Clear() noexcept { directionalCount_=pointCount_=spotCount_=0; }
    [[nodiscard]] std::size_t DirectionalCount() const noexcept{return directionalCount_;}
    [[nodiscard]] std::size_t PointCount() const noexcept{return pointCount_;}
    [[nodiscard]] std::size_t SpotCount() const noexcept{return spotCount_;}

    // Complete deterministic snapshot; disabled lights are omitted. No GPU API calls.
    [[nodiscard]] GpuLightingUpload BuildGpuUpload() const noexcept {
        GpuLightingUpload out{}; std::size_t d=0,p=0,s=0;
        for(std::size_t i=0;i<directionalCount_;++i){const auto& l=directional_[i];if(!l.enabled)continue;auto n=Normalize(l.direction);
            out.directional[d++]={{n.x,n.y,n.z,0},{l.color.x,l.color.y,l.color.z,l.intensity},{1,0,0,0}};}
        for(std::size_t i=0;i<pointCount_;++i){const auto& l=point_[i];if(!l.enabled)continue;
            out.point[p++]={{l.position.x,l.position.y,l.position.z,l.range},{l.color.x,l.color.y,l.color.z,l.intensity},{l.attenuation.constant,l.attenuation.linear,l.attenuation.quadratic,0}};}
        for(std::size_t i=0;i<spotCount_;++i){const auto& l=spot_[i];if(!l.enabled)continue;auto n=Normalize(l.direction);
            out.spot[s++]={{l.position.x,l.position.y,l.position.z,l.range},{n.x,n.y,n.z,std::cos(l.outerAngle)},{l.color.x,l.color.y,l.color.z,l.intensity},{l.attenuation.constant,l.attenuation.linear,l.attenuation.quadratic,std::cos(l.innerAngle)}};}
        out.counts={static_cast<float>(d),static_cast<float>(p),static_cast<float>(s),0}; return out;
    }
    [[nodiscard]] static constexpr std::string_view GpuUploadContract() noexcept {
        return "16-byte float4 records; counts=(directional,point,spot,0); capacities=(4,256,64); attenuation=(constant,linear,quadratic,0); spot cone=(cos outer, cos inner); complete snapshot upload.";
    }
private:
    static bool Finite(float v) noexcept{return std::isfinite(v);}
    static bool ValidVector(Float3 v) noexcept{return Finite(v.x)&&Finite(v.y)&&Finite(v.z);}
    static bool ValidColor(Float3 c) noexcept{return ValidVector(c)&&c.x>=0&&c.y>=0&&c.z>=0;}
    static bool ValidDirection(Float3 v) noexcept{return ValidVector(v)&&(v.x*v.x+v.y*v.y+v.z*v.z)>1.0e-12F;}
    static bool ValidAttenuation(Attenuation a) noexcept{return Finite(a.constant)&&Finite(a.linear)&&Finite(a.quadratic)&&a.constant>=0&&a.linear>=0&&a.quadratic>=0&&(a.constant+a.linear+a.quadratic)>0;}
    static Float3 Normalize(Float3 v) noexcept{float n=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);return {v.x/n,v.y/n,v.z/n};}
    static bool Fail(LightError v,LightError* e) noexcept{if(e)*e=v;return false;}
    static bool Succeed(LightError* e) noexcept{if(e)*e=LightError::None;return true;}
    std::array<DirectionalLight,MaxDirectionalLights> directional_{};
    std::array<PointLight,MaxPointLights> point_{};
    std::array<SpotLight,MaxSpotLights> spot_{};
    std::size_t directionalCount_{0},pointCount_{0},spotCount_{0};
};
}
