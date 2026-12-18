# World Streaming

System 30 — the single authoritative implementation of region-based world streaming.

## Responsibilities

- Resolve the active focus (player/camera) in world space.
- Map focus coordinates to deterministic X/Z region keys, including negative coordinates.
- Load nearby regions asynchronously into isolated staging worlds and commit them on the ECS owner thread.
- Persist a complete region snapshot before removing its entities from the live world.
- Retain live entities when persistence fails; expose load/unload/failure events and runtime statistics.
- Bound load concurrency, per-update work, resident-region count, optional estimator-backed resident/in-flight bytes, and concurrent save snapshots.
- Cancel obsolete loads, discard late results, and preserve live changes that race an asynchronous save.

## Layout

- `include/GPlatform/Scene/WorldStreamingSystem.hpp`: streaming orchestration and lifecycle.
- `include/GPlatform/Scene/WorldRegionKey.hpp`: canonical spatial region identity shared by streaming consumers.
- `tests/WorldStreamingSystemTests.cpp`: streaming and region-key integration coverage.
- `docs/WORLD_STREAMING.md`: runtime/provider contract and integration guidance.

The loader and saver providers are the persistence boundary. The saver must durably commit the snapshot before returning success. Prefer the cancellable loader overload; legacy loaders remain compatible but cannot stop in-flight work. Save completion is guarded by world change-journal cursors and entity generations. Use managed World mutation APIs during saves so changes are journaled. Optional resident/load and save-snapshot byte budgets require a conservative estimateRegionBytes callback; the save path also has a concurrent-job limit. GPU resource work must be marshalled to the renderer thread.

## Build

The root CMake project adds this module and exposes its include directory together with the ECS World and System Scheduler module headers through the `GPlatformWorldStreaming` interface target.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.

## Architecture assessment and production roadmap

See [WORLD_STREAMING_PROFESSIONAL_ARCHITECTURE_ROADMAP.md](docs/WORLD_STREAMING_PROFESSIONAL_ARCHITECTURE_ROADMAP.md) for the audited current capabilities, concrete gaps, correctness risks, target architecture, proposed module boundaries, implementation phases, test matrix, performance metrics, and production-readiness criteria. Planned capabilities in that document are explicitly distinguished from implemented behavior.
