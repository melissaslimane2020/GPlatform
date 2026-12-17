# Memory & Resource Management — Level 1 Foundation

This directory is the single source of truth for GPlatform memory allocation,
arenas, resource registries, ownership handles, integration adapters, tests,
benchmarks, and subsystem documentation.

## Ownership

- Standalone EngineMemory package API: `include/Engine/Memory` and the
  centrally owned audio fixed-block pool at `include/GPlatform/Audio/FixedMemoryPool.hpp`
- In-tree Scene integration: `include/GPlatform/Scene/WorldResourceOwnership.hpp`;
  it is deliberately excluded from the standalone EngineMemory install because
  its dependency `GPlatform/Scene/WorldLifecycleManager.hpp` belongs to the
  Scene lifecycle layer and is not part of this package's dependency closure.
- Implementations: `src/Memory`
- Subsystem integration: `integrations/Subsystems`
- Tests: `Tests/Unit`, `Tests/Integration`, `Tests/Security`, `Tests/PackageInstall`
- Benchmarks: `Benchmarks`
- Architecture and user documentation: this directory

The audio fixed-block pool is header-only and retains the public
`GPlatform::Audio::FixedMemoryPool` API. Audio targets consume its public
header through this directory's include root; the core memory library does not
link against Audio. The standalone audio-only package explicitly installs this
header and its minimal `Engine/Memory/IAllocator.hpp` dependency into their
canonical include locations. `FixedMemoryPool` currently requires lock-free
64-bit atomics and supports at most 64 blocks; platforms without that atomic
guarantee are not supported by this implementation.

The build target `GPlatformLevel1MemoryResources` is the sole implementation
library. Its `EngineMemory` install component is exercised by an external CMake
consumer that compiles each installed public header in its own translation unit
and links/runs a real MemoryManager, ResourceManager, and FixedMemoryPool path. The public memory API uses `MemoryResult`/`MemoryErrorCode` owned by
Level 1; it does not import the higher-level EngineRuntime error contract. `LinearArena`, `StackArena`, `FrameArena`, `DoubleBufferedArena`,
and `ThreadLocalArena` accept an injected `IAllocator` for their backing
storage. The default constructors use a private heap allocator and therefore
are not charged to a MemoryManager budget. `MemoryManager::create_arena` owns
its arenas and creates their backing storage through the manager’s tracked,
governed allocator, using `MemoryConfig::default_arena_size` when no explicit
capacity is supplied. These arenas are destroyed before the manager’s allocator
and governor. The injected allocator must outlive
the arena. `MemoryManager::create_pool` reserves the complete pool backing
size before allocating it. `ResourceManager` accepts a shared
`std::pmr::memory_resource`; its slot vectors and resource objects/control
blocks use that resource. The shared allocator retained by each control block
keeps the PMR resource alive when a `ResourceRef` or lease outlives the registry
facade. The supplied PMR resource must support concurrent calls. The default
PMR resource is process-default and is not charged to a MemoryManager budget;
inject a governed PMR resource when registry accounting is required.
`PmrMemoryResource` also has a shared-allocator constructor so the PMR adapter
can retain its upstream allocator. `pool_snapshot` reports capacity, current/peak
block use, backing bytes, and exhaustion attempts. `EngineMemory` and `EngineMemory::EngineMemory` are compatibility
aliases to that same target.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
