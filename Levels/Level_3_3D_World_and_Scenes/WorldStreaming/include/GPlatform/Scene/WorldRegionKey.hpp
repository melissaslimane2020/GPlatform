#pragma once

#include <cstdint>

namespace GPlatform::Scene
{
    struct WorldRegionKey
    {
        std::int32_t x = 0;
        std::int32_t z = 0;

        friend bool operator==(const WorldRegionKey&, const WorldRegionKey&) = default;
        friend bool operator<(const WorldRegionKey& a, const WorldRegionKey& b) noexcept
        {
            return a.x < b.x || (a.x == b.x && a.z < b.z);
        }
    };
}
