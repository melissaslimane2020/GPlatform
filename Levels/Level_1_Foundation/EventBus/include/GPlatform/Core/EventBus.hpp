#pragma once

#include "GPlatform/Events/EventBus.hpp"

namespace GPlatform::Core
{
    // Compatibility name only. Event storage, dispatch, subscriptions and lifecycle
    // remain owned by the Level 1 Events::EventBus implementation.
    using EventBus = ::GPlatform::Events::EventBus;
}
