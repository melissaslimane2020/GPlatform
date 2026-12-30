#pragma once

#include "Engine/Events/EventBus.hpp"

namespace Engine
{
    // Advanced dispatch is the same canonical dispatcher with the full Level 1
    // routing, schema, middleware and durable-delivery contract.
    using AdvancedEventBus = EventBus;
}
