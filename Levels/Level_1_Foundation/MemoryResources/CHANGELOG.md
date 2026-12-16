# Changelog

## Unreleased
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
