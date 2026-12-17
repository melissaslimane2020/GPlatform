# Memory & Resource Management Architecture

Level 1 owns allocation, tracking, budgets, pools, linear and scoped arenas,
resource registration, generation handles, strong/weak references, leases,
and world-level resource ownership. It also owns the header-only
`GPlatform::Audio::FixedMemoryPool` API while preserving its audio namespace
and keeping the core memory library independent of the Audio target.

Dependency direction: engine/runtime and higher-level systems consume this
module. The Audio target consumes the canonical fixed-pool public header from the
Level 1 include root; the former Level 7 duplicate has been removed. The Level 1
memory implementation target must not link against Audio. The World ownership
adapter remains an in-tree integration because it depends on Scene lifecycle
types; it is excluded from the standalone EngineMemory install package. This module must not depend on renderer, editor, audio, or scene
runtime implementations except for explicitly isolated integration adapters.

The implementation currently contains multiple API families retained under
their public include namespaces: the allocator/manager family, typed resource
registry/arena family, and the audio fixed-block pool. They share one ownership
directory; the header-only pool does not become a link dependency of the core
memory library.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
