#include "ClusteredLighting.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace GPlatform::Lighting {
namespace {
constexpr float Pi = 3.14159265358979323846F;
constexpr std::size_t MaxClusterCount = 1'048'576;

bool Finite(float value) noexcept { return std::isfinite(value); }

bool Valid(const ClusterGridConfig& c) noexcept {
    return c.viewportWidth > 0 && c.viewportHeight > 0 &&
        c.tilesX > 0 && c.tilesY > 0 && c.depthSlices > 0 &&
        c.maxLightsPerCluster > 0 && c.maxLightsPerCluster <= 4096 &&
        Finite(c.nearPlane) && Finite(c.farPlane) &&
        c.nearPlane > 0.0F && c.farPlane > c.nearPlane &&
        Finite(c.verticalFovRadians) && c.verticalFovRadians > 0.0F &&
        c.verticalFovRadians < Pi;
}

std::uint32_t DepthSlice(float depth, const ClusterGridConfig& c) noexcept {
    const float denominator = std::log(c.farPlane / c.nearPlane);
    const float normalized = std::log(std::clamp(depth, c.nearPlane, c.farPlane) /
                                      c.nearPlane) / denominator;
    const auto slice = static_cast<std::uint32_t>(
        normalized * static_cast<float>(c.depthSlices));
    return std::min(slice, c.depthSlices - 1);
}

std::uint32_t Tile(float normalized, std::uint32_t count) noexcept {
    const auto value = static_cast<std::uint32_t>(
        std::clamp(normalized, 0.0F, 0.99999994F) * static_cast<float>(count));
    return std::min(value, count - 1);
}

bool Fail(ClusterBuildError value, ClusterBuildError* error) noexcept {
    if (error) *error = value;
    return false;
}
} // namespace

const LightCluster* ClusteredLightGrid::At(std::uint32_t x, std::uint32_t y,
                                           std::uint32_t z) const noexcept {
    if (x >= config.tilesX || y >= config.tilesY || z >= config.depthSlices)
        return nullptr;
    const std::size_t index = (static_cast<std::size_t>(z) * config.tilesY + y) *
                              config.tilesX + x;
    return index < clusters.size() ? &clusters[index] : nullptr;
}

std::size_t ClusteredLightGrid::OverflowedClusterCount() const noexcept {
    return static_cast<std::size_t>(std::count_if(
        clusters.begin(), clusters.end(),
        [](const LightCluster& cluster) { return cluster.overflowCount != 0; }));
}

bool ClusteredLighting::Build(std::span<const ClusterLight> lights,
                              const ClusterGridConfig& config,
                              ClusteredLightGrid& output,
                              ClusterBuildError* error) {
    output = {};
    if (!Valid(config)) return Fail(ClusterBuildError::InvalidConfiguration, error);

    const std::uint64_t clusterCount =
        static_cast<std::uint64_t>(config.tilesX) * config.tilesY * config.depthSlices;
    if (clusterCount > MaxClusterCount)
        return Fail(ClusterBuildError::GridTooLarge, error);

    for (const auto& light : lights) {
        if (!Finite(light.viewPosition.x) || !Finite(light.viewPosition.y) ||
            !Finite(light.viewPosition.z) || !Finite(light.range) ||
            light.range <= 0.0F)
            return Fail(ClusterBuildError::InvalidLight, error);
    }

    output.config = config;
    output.clusters.resize(static_cast<std::size_t>(clusterCount));
    const float tanHalfFov = std::tan(config.verticalFovRadians * 0.5F);
    const float aspect = static_cast<float>(config.viewportWidth) /
                         static_cast<float>(config.viewportHeight);

    for (const auto& light : lights) {
        const float depth = light.viewPosition.z;
        const float radius = light.range;
        const float minDepth = depth - radius;
        const float maxDepth = depth + radius;
        if (maxDepth < config.nearPlane || minDepth > config.farPlane)
            continue;

        float minU = 0.0F, maxU = 1.0F, minV = 0.0F, maxV = 1.0F;
        // A sphere crossing the near plane can cover the entire viewport. Full-screen
        // assignment is conservative and avoids unstable perspective division.
        if (minDepth > config.nearPlane) {
            const float safeDepth = std::max(depth, config.nearPlane);
            const float centerX = light.viewPosition.x /
                                  (safeDepth * tanHalfFov * aspect);
            const float centerY = light.viewPosition.y / (safeDepth * tanHalfFov);
            const float radiusX = radius /
                ((safeDepth - radius) * tanHalfFov * aspect);
            const float radiusY = radius /
                ((safeDepth - radius) * tanHalfFov);
            minU = centerX * 0.5F + 0.5F - radiusX * 0.5F;
            maxU = centerX * 0.5F + 0.5F + radiusX * 0.5F;
            minV = 0.5F - centerY * 0.5F - radiusY * 0.5F;
            maxV = 0.5F - centerY * 0.5F + radiusY * 0.5F;
            if (maxU < 0.0F || minU > 1.0F || maxV < 0.0F || minV > 1.0F)
                continue;
        }

        const auto x0 = Tile(minU, config.tilesX);
        const auto x1 = Tile(maxU, config.tilesX);
        const auto y0 = Tile(minV, config.tilesY);
        const auto y1 = Tile(maxV, config.tilesY);
        const auto z0 = DepthSlice(std::max(minDepth, config.nearPlane), config);
        const auto z1 = DepthSlice(std::min(maxDepth, config.farPlane), config);
        const ClusterLightReference reference{light.lightIndex, light.type};

        for (std::uint32_t z = z0; z <= z1; ++z) {
            for (std::uint32_t y = y0; y <= y1; ++y) {
                for (std::uint32_t x = x0; x <= x1; ++x) {
                    auto& cluster = output.clusters[
                        (static_cast<std::size_t>(z) * config.tilesY + y) *
                        config.tilesX + x];
                    if (cluster.lights.size() < config.maxLightsPerCluster) {
                        cluster.lights.push_back(reference);
                    } else if (cluster.overflowCount !=
                               std::numeric_limits<std::uint32_t>::max()) {
                        ++cluster.overflowCount;
                    }
                }
            }
        }
    }

    if (error) *error = ClusterBuildError::None;
    return true;
}

} // namespace GPlatform::Lighting
