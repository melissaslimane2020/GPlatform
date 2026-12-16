# Memory & Resource Management — Level 1 Foundation

This directory is the single source of truth for GPlatform memory allocation,
arenas, resource registries, ownership handles, integration adapters, tests,
benchmarks, and subsystem documentation.

## Ownership

- Public API: `include/Engine/Memory`, `include/GPlatform/Scene`, and the
  centrally owned audio fixed-block pool at `include/GPlatform/Audio/FixedMemoryPool.hpp`
- Implementations: `src/Memory`
- Subsystem integration: `integrations/Subsystems`
- Tests: `Tests/Unit`, `Tests/Integration`, `Tests/Security`
- Benchmarks: `Benchmarks`
- Architecture and user documentation: this directory

The audio fixed-block pool is header-only and retains the public
`GPlatform::Audio::FixedMemoryPool` API. Audio targets consume its public
header through this directory's include root; the core memory library does not
link against Audio. The standalone audio-only package explicitly installs this
header into the existing `include/GPlatform/Audio` include location.

The build target `GPlatformLevel1MemoryResources` is the sole implementation
library. `EngineMemory` and `EngineMemory::EngineMemory` are compatibility
aliases to that same target.
