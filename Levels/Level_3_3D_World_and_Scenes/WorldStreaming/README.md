# World Streaming

System 30 — the single authoritative implementation of region-based world streaming.

## Responsibilities

- Resolve the active focus (player/camera) in world space.
- Map focus coordinates to deterministic X/Z region keys, including negative coordinates.
- Load nearby regions asynchronously into isolated staging worlds and commit them on the ECS owner thread.
- Persist a complete region snapshot before removing its entities from the live world.
- Retain live entities when persistence fails; expose load/unload/failure events and runtime statistics.
- Bound load concurrency, per-update work, and resident-region count.

## Layout

- `include/GPlatform/Scene/WorldStreamingSystem.hpp`: streaming orchestration and lifecycle.
- `include/GPlatform/Scene/WorldRegionKey.hpp`: canonical spatial region identity shared by streaming consumers.
- `tests/WorldStreamingSystemTests.cpp`: streaming and region-key integration coverage.
- `docs/WORLD_STREAMING.md`: runtime/provider contract and integration guidance.

The loader and saver providers are the persistence boundary. The saver must durably commit the snapshot before returning success. GPU resource work must be marshalled to the renderer thread.

## Build

The root CMake project adds this module and exposes its include directory together with the ECS World and System Scheduler module headers through the `GPlatformWorldStreaming` interface target.
