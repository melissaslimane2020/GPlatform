#pragma once

#include <array>
#include <cmath>

namespace GPlatform::Scene
{
    struct Ray3
    {
        std::array<float, 3> origin{};
        std::array<float, 3> direction{0.0f, 0.0f, 1.0f};
    };

    // Moller-Trumbore ray/triangle intersection. Returns the nearest non-negative
    // distance along the supplied ray; back faces are selectable as well.
    [[nodiscard]] inline bool IntersectRayTriangle(const Ray3& ray,
        const std::array<float, 3>& a, const std::array<float, 3>& b,
        const std::array<float, 3>& c, float& distance) noexcept
    {
        const std::array<float, 3> edge1{b[0]-a[0], b[1]-a[1], b[2]-a[2]};
        const std::array<float, 3> edge2{c[0]-a[0], c[1]-a[1], c[2]-a[2]};
        const std::array<float, 3> p{
            ray.direction[1]*edge2[2]-ray.direction[2]*edge2[1],
            ray.direction[2]*edge2[0]-ray.direction[0]*edge2[2],
            ray.direction[0]*edge2[1]-ray.direction[1]*edge2[0]};
        const float determinant = edge1[0]*p[0] + edge1[1]*p[1] + edge1[2]*p[2];
        if (!std::isfinite(determinant) || std::abs(determinant) < 1.0e-7f) return false;
        const float inverseDeterminant = 1.0f / determinant;
        const std::array<float, 3> t{
            ray.origin[0]-a[0], ray.origin[1]-a[1], ray.origin[2]-a[2]};
        const float u = (t[0]*p[0] + t[1]*p[1] + t[2]*p[2]) * inverseDeterminant;
        if (u < 0.0f || u > 1.0f) return false;
        const std::array<float, 3> q{
            t[1]*edge1[2]-t[2]*edge1[1],
            t[2]*edge1[0]-t[0]*edge1[2],
            t[0]*edge1[1]-t[1]*edge1[0]};
        const float v = (ray.direction[0]*q[0] + ray.direction[1]*q[1] + ray.direction[2]*q[2]) * inverseDeterminant;
        if (v < 0.0f || u + v > 1.0f) return false;
        const float hitDistance = (edge2[0]*q[0] + edge2[1]*q[1] + edge2[2]*q[2]) * inverseDeterminant;
        if (!std::isfinite(hitDistance) || hitDistance < 0.0f) return false;
        distance = hitDistance;
        return true;
    }
}
