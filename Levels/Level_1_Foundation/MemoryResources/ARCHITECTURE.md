# Memory & Resource Management Architecture

Level 1 owns allocation, tracking, budgets, pools, linear and scoped arenas,
resource registration, generation handles, strong/weak references, leases,
and world-level resource ownership.

Dependency direction: engine/runtime and higher-level systems consume this
module. This module must not depend on renderer, editor, audio, or scene runtime
implementations except for explicitly isolated integration adapters.

The implementation currently contains two API families retained under one
public include namespace: the allocator/manager family and the typed
ResourceManager/arena family. They share one owning library and one directory.
