#include "GPlatform/DependencyGraph/GraphEvents.hpp"

static_assert(GPlatform::DependencyGraph::GraphEventBus{}.PendingCount() == 0,
    "A new graph event bus must begin with an empty delivery queue.");
