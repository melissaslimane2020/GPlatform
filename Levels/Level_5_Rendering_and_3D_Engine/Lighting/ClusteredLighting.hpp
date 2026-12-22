#pragma once

#include "LightingSystem.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace GPlatform::Lighting {

enum class LocalLightType : std::uint8_t { Point, Spot };

struct ClusterGridConfig {
    std::uint32_t viewportWidth{1920};
    std::uint32_t viewportHeight{1080};
    std::uint32_t tilesX{16};
    std::uint32_t tilesY{9};
    std::uint32_t depthSlices{24};
    float nearPlane{0.1F};
    float farPlane{1000.0F};
    float verticalFovRadians{1.04719755F};
    std::uint32_t maxLightsPerCluster{64};
};

struct ClusterLight {
    // Position is in view space. The caller owns world-to-view transformation.
    Float3 viewPosition{};
    float range{1.0F};
    std::uint32_t lightIndex{0};
    LocalLightType type{LocalLightType::Point};
};

struct ClusterLightReference {
    std::uint32_t lightIndex{0};
    LocalLightType type{LocalLightType::Point};
};

struct LightCluster {
    std::vector<ClusterLightReference> lights;
    std::uint32_t overflowCount{0};
};

struct ClusteredLightGrid {
    ClusterGridConfig config{};
    std::vector<LightCluster> clusters;

    [[nodiscard]] const LightCluster* At(std::uint32_t x, std::uint32_t y,
                                         std::uint32_t z) const noexcept;
    [[nodiscard]] std::size_t ClusterCount() const noexcept { return clusters.size(); }
    [[nodiscard]] std::size_t OverflowedClusterCount() const noexcept;
};

enum class ClusterBuildError : std::uint8_t {
    None, InvalidConfiguration, InvalidLight, GridTooLarge
};

class ClusteredLighting final {
public:
    // Builds conservative sphere-to-cluster assignments in view space. No GPU API
    // calls are made; graphics backends own upload, binding and synchronization.
    [[nodiscard]] static bool Build(std::span<const ClusterLight> lights,
                                    const ClusterGridConfig& config,
                                    ClusteredLightGrid& output,
                                    ClusterBuildError* error = nullptr);
    [[nodiscard]] static constexpr std::string_view ForwardBaseline() noexcept {
        return "Forward baseline capacities: 4 directional + 256 point + 64 spot; "
               "clustered assignment indexes the 320 local point/spot lights.";
    }
};

} // namespace GPlatform::Lighting
