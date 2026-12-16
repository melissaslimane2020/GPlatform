# Memory & Resource Management Architecture

Level 1 owns allocation, tracking, budgets, pools, linear and scoped arenas,
resource registration, generation handles, strong/weak references, leases,
and world-level resource ownership. It also owns the header-only
`GPlatform::Audio::FixedMemoryPool` API while preserving its audio namespace
and keeping the core memory library independent of the Audio target.

Dependency direction: engine/runtime and higher-level systems consume this
module. The Audio target may consume the fixed-pool public header through its
include directory, but the Level 1 memory implementation target must not link
against Audio. This module must not depend on renderer, editor, audio, or scene
runtime implementations except for explicitly isolated integration adapters.

The implementation currently contains multiple API families retained under
their public include namespaces: the allocator/manager family, typed resource
registry/arena family, and the audio fixed-block pool. They share one ownership
directory; the header-only pool does not become a link dependency of the core
memory library.
