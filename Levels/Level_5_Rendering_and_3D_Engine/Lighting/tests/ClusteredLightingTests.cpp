#include "../ClusteredLighting.hpp"
#include <cassert>
#include <cmath>
#include <vector>

using namespace GPlatform::Lighting;

int main() {
    ClusterGridConfig config;
    config.viewportWidth = 640;
    config.viewportHeight = 360;
    config.tilesX = 8;
    config.tilesY = 4;
    config.depthSlices = 8;
    config.nearPlane = 0.1F;
    config.farPlane = 100.0F;
    config.verticalFovRadians = 1.57079632679F;
    config.maxLightsPerCluster = 2;

    std::vector<ClusterLight> lights{
        {{0, 0, 10}, 2, 17, LocalLightType::Point},
        {{0, 0, 10}, 2, 18, LocalLightType::Spot},
        {{0, 0, 10}, 2, 19, LocalLightType::Point},
        {{1000, 0, 10}, 1, 20, LocalLightType::Point},
        {{0, 0, -5}, 1, 21, LocalLightType::Point}
    };
    ClusteredLightGrid grid;
    ClusterBuildError error = ClusterBuildError::InvalidLight;
    assert(ClusteredLighting::Build(lights, config, grid, &error));
    assert(error == ClusterBuildError::None);
    assert(grid.ClusterCount() == 8U * 4U * 8U);
    const auto z = static_cast<std::uint32_t>(
        std::log(10.0F / config.nearPlane) /
        std::log(config.farPlane / config.nearPlane) * config.depthSlices);
    const auto* center = grid.At(4, 2, z);
    assert(center != nullptr);
    assert(center->lights.size() == 2);
    assert(center->lights[0].lightIndex == 17);
    assert(center->lights[1].type == LocalLightType::Spot);
    assert(center->overflowCount == 1);
    assert(grid.OverflowedClusterCount() > 0);
    assert(grid.At(8, 0, 0) == nullptr);
    assert(grid.At(0, 0, 8) == nullptr);

    auto invalid = config;
    invalid.nearPlane = 0;
    assert(!ClusteredLighting::Build(lights, invalid, grid, &error));
    assert(error == ClusterBuildError::InvalidConfiguration);
    assert(grid.ClusterCount() == 0);

    invalid = config;
    invalid.tilesX = 2048;
    invalid.tilesY = 2048;
    invalid.depthSlices = 256;
    assert(!ClusteredLighting::Build({}, invalid, grid, &error));
    assert(error == ClusterBuildError::GridTooLarge);

    lights[0].range = -1;
    assert(!ClusteredLighting::Build(lights, config, grid, &error));
    assert(error == ClusterBuildError::InvalidLight);
    assert(ClusteredLighting::ForwardBaseline().find("320 local") !=
           std::string_view::npos);
    return 0;
}
