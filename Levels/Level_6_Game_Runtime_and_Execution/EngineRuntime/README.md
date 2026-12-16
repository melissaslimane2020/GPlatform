# System 51 — Engine Runtime

**Sole authoritative implementation:** this directory is the single owner of the engine lifecycle and its cross-platform operating-system integration.

## Ownership
- Engine lifecycle orchestration: initialize, start, update/tick, stop, shutdown and resource release.
- Runtime state, lifecycle transitions, deterministic update contracts and failure handling.
- System/service registration, dependency ordering, initialization rollback and reverse-order shutdown.
- Platform abstraction and capability discovery, native filesystem access and OS-specific integration boundaries.
- Runtime observability, snapshots/recovery, threading/task execution and runtime plugin lifecycle/security.
- Public engine interfaces, implementation, tests, packaging helpers, examples and lifecycle documentation.

## Layout
- `CoreEngineRuntime/` — GPlatform core engine lifecycle, orchestration, snapshots, observability and integration tests previously under Level 1.
- `StandaloneEngine/` — the standalone C++20 Engine library, including public headers, platform adapters, services, task/thread infrastructure, plugins, recovery, tests, examples, tools and release documentation previously under the repository-root `Engine/`.

## Platform integration contract
Platform-specific behavior is isolated behind the Engine platform interfaces. The runtime owns capability discovery and lifecycle coordination; platform adapters provide native facilities without creating a second lifecycle owner. Host-specific differences must not change the shared lifecycle contract.

## Boundaries
- Level 1 continues to own reusable foundation services (jobs, events, memory/resources, configuration, diagnostics and dependency primitives); this system consumes them.
- Level 6 game-specific execution systems consume this engine lifecycle and must not create a competing engine lifecycle manager.
- Level 5 owns rendering and presentation, not engine lifecycle.
- The game-facing runtime facade is not a second owner of engine startup/shutdown.

## Authority rule
No implementation, copy, fallback implementation or competing lifecycle owner for System 51 may remain outside this directory. All source, public interfaces, tests, examples, build metadata and documentation that implement this system are consolidated here. Historical Git history is retained, but the active tree has one authoritative location.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
