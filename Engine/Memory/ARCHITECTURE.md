# Architecture

Dependency direction is one-way: Engine subsystems depend on EngineMemory; EngineMemory does not depend on renderer, physics, ECS, audio, editor or UI. Allocation is provided by the existing IAllocator family. EngineResourceGovernor and MemoryManager enforce global/category budgets and named pools. Arenas provide bounded bulk lifetimes. ResourceManager provides generation-checked typed identities and shared lifetime pins. TrackingAllocator and GuardedAllocator provide allocation diagnostics and guard/quarantine checks.

The upstream allocator and governor must outlive adapters. Arena reset/rewind must not race with users of memory invalidated by that operation.
