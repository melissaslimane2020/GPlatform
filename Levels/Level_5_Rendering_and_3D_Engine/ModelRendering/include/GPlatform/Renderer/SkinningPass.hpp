#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
namespace GPlatform::Renderer {
struct SkinningInfluence final { std::array<std::uint32_t,4> joints{}; std::array<float,4> weights{}; };
struct SkinningVertex final { std::array<float,3> position{}; std::array<float,3> normal{}; std::array<float,4> tangent{1.0f,0.0f,0.0f,1.0f}; };
class SkinningPass final {
public:
 static constexpr std::uint32_t MaxGpuBoneCount=64;
 static constexpr std::uint32_t MaxCpuBoneCount=1024;
 [[nodiscard]] static bool ValidateInfluences(std::size_t vertexCount,const std::vector<SkinningInfluence>& influences,std::size_t jointCount) noexcept;
 [[nodiscard]] static bool BuildBonePalette(const std::vector<std::array<float,16>>& inverseBindMatrices,const std::vector<std::array<float,16>>& jointGlobalPose,std::vector<std::array<float,16>>& outputPalette) noexcept;
 [[nodiscard]] static bool SkinCpu(const std::vector<SkinningVertex>& sourceVertices,const std::vector<SkinningInfluence>& influences,const std::vector<std::array<float,16>>& bonePalette,std::vector<SkinningVertex>& outputVertices) noexcept;
};
}
