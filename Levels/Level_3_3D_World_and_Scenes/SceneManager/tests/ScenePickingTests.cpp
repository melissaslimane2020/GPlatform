#include "GPlatform/Scene/RayIntersection.hpp"

#include <cassert>
#include <cmath>

int main()
{
    using GPlatform::Scene::IntersectRayTriangle;
    using GPlatform::Scene::Ray3;

    const Ray3 forward{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    const std::array<float, 3> a{-1.0f, -1.0f, 5.0f};
    const std::array<float, 3> b{ 1.0f, -1.0f, 5.0f};
    const std::array<float, 3> c{ 0.0f,  1.0f, 5.0f};
    float distance = -1.0f;
    assert(IntersectRayTriangle(forward, a, b, c, distance));
    assert(std::abs(distance - 5.0f) < 0.0001f);

    const Ray3 outside{{3.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    assert(!IntersectRayTriangle(outside, a, b, c, distance));

    const Ray3 parallel{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}};
    assert(!IntersectRayTriangle(parallel, a, b, c, distance));

    const Ray3 behind{{0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 1.0f}};
    assert(!IntersectRayTriangle(behind, a, b, c, distance));

    const Ray3 reverse{{0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, -1.0f}};
    assert(IntersectRayTriangle(reverse, a, b, c, distance));
    assert(std::abs(distance - 5.0f) < 0.0001f);
    return 0;
}
