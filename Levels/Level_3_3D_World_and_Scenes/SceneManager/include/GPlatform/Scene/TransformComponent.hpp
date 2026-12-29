#pragma once

#include "GPlatform/Transform/TransformComponent.hpp"

namespace GPlatform::Scene
{
    // Scene-facing compatibility name for the transform component owned by TransformSystem.
    // ECSWorld remains independent of the higher-level Transform module.
    using TransformComponent = GPlatform::Transform::TransformComponent;
}
