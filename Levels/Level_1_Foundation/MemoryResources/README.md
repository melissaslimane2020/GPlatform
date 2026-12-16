# Memory & Resource Management — Level 1 Foundation

This directory is the single source of truth for GPlatform memory allocation,
arenas, resource registries, ownership handles, integration adapters, tests,
benchmarks, and subsystem documentation.

## Ownership

- Public API: `include/Engine/Memory` and `include/GPlatform/Scene`
- Implementations: `src/Memory`
- Subsystem integration: `integrations/Subsystems`
- Tests: `Tests/Unit`, `Tests/Integration`, `Tests/Security`
- Benchmarks: `Benchmarks`
- Architecture and user documentation: this directory

The build target `GPlatformLevel1MemoryResources` is the sole implementation
library. `EngineMemory` and `EngineMemory::EngineMemory` are compatibility
aliases to that same target, not separate libraries.
