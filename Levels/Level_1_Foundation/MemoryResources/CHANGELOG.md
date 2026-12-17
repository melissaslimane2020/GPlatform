# Changelog

## Unreleased
- Added an external install-consumer CTest that installs only the EngineMemory component, compiles every installed public header independently, and links/runs the installed package.
- Removed the MemoryResources build/install dependency on the Level 6 EngineRuntime Error.hpp by introducing the Level 1-owned MemoryResult/MemoryErrorCode contract.
- Connected MemoryConfig global budget/default arena capacity and max resource count to the concrete managers, including manager-owned arenas charged through tracking and governance; removed unused diagnostics switches.
- Added PMR-aware ResourceManager storage using the injected memory resource for slot vectors and allocate_shared control blocks; control blocks retain the shared PMR resource beyond registry lifetime. PmrMemoryResource can retain a shared upstream allocator.
- Added upstream allocator injection for Linear/Stack/Frame/DoubleBuffered/ThreadLocal arenas and PoolAllocator; pool occupancy metadata is allocated from the same upstream and included in its governor reservation. MemoryManager now owns governed default-sized arenas and reports pool current/peak block and byte use plus exhaustion attempts.
- Hardened FixedMemoryPool lifecycle with a callback-operation gate, serialized control operations, and optional governed backing allocation; callback acquire/release remain bounded and allocation-free.
- Added process-unique registry identity to typed resource handles and reject cross-registry get/destroy operations.
- Backed Governor reservations with a shared accounting control block so reservations can safely outlive the governor facade; snapshots now distinguish cumulative and active reservations.
- Registered MemoryModule, BudgetAllocator, MemoryIntegration, and MemorySafety executables with CTest and kept assertions enabled in Release configurations.
- Removed the duplicate Level 7 FixedMemoryPool header; Audio now consumes and installs the canonical Level 1 header.
- Excluded the Scene lifecycle ownership adapter from the standalone EngineMemory package and documented its in-tree integration boundary.
- Hardened LinearArena address/alignment arithmetic and PoolAllocator capacity rounding against size overflow.
- Fixed EngineMemory public build/install include paths and exported it as a separate CMake package with the legacy headers it requires; EngineConfig now resolves that dependency.
- Added FrameArena, DoubleBufferedArena, and thread-confined ThreadLocalArena, exposed through Memory.hpp.
- Added ResourceRef, WeakResourceRef, and ResourceLease APIs and integrated acquisition/weak/lease operations into ResourceManager.
- Expanded memory module tests for arena boundaries, frame rotation, thread ownership, concurrent resource lifetime pinning, and resource leases.
- Synchronized MemoryManager's default general-category quota when the global budget changes.
- Retired resource slots at generation exhaustion instead of wrapping to a potentially stale handle generation.
- Extracted memory implementation sources into a separately built EngineMemory static target.
- Added shared memory contracts, checked stack arena with scoped rewind, and typed generation-checked resource registry.
- Added umbrella header and installable package metadata.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
