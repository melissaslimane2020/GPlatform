#pragma once

// Compatibility surface for GPlatform systems that use the Core namespace.
// The allocator implementation remains owned by Level_1_Foundation/MemoryResources.
#include "Engine/Memory/LinearArena.hpp"

namespace GPlatform::Core
{
    using LinearArena = ::Engine::LinearArena;
}
