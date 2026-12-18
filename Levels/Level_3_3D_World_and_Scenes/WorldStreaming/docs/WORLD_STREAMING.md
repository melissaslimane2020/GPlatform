# World Streaming System

`GPlatform/Scene/WorldStreamingSystem.hpp` provides region-based streaming for the live ECS `World`.

## Runtime behavior

- The focus position is mapped to integer X/Z region coordinates with floor-based handling of negative coordinates.
- A square load window is generated around the focus and sorted nearest-first. Per-update and concurrent-load limits prevent bursts.
- Region providers run with `std::async(std::launch::async)` against a private staging `World`. They never mutate the live ECS world from a worker thread.
- Completed loads are committed by `Update` on the caller/game thread. Entity IDs, enabled state, and copyable registered components are restored; duplicate IDs and non-copyable components reject the commit.
- Regions outside the unload radius are copied into a staging world and passed to the persistence provider asynchronously. Live entities are destroyed only after persistence succeeds. A failed save keeps the live entities resident and reports a failure event/counter.
- `WorldRegionLoadedEvent`, `WorldRegionUnloadedEvent`, and `WorldRegionStreamingFailedEvent` expose observable transitions.
- `maxResidentRegions`, `maxConcurrentLoads`, and `maxLoadsPerUpdate` bound resident region count and I/O pressure.

## Cancellation, persistence races, and memory admission

- Prefer the cancellable loader overload. Its cancellation flag is raised when a region leaves the desired focus window; providers should check it between I/O, decompression, validation, and staging steps and stop promptly. The legacy three-argument loader remains source-compatible, but it cannot stop work already running: its late result is discarded and never committed.
- A load failure is not retried every frame. It remains blocked until the focus leaves and later re-enters that region, preventing a hot retry loop against a failing disk or asset source.
- Every unload snapshot captures the live world's change-journal cursor and entity handles. After persistence succeeds, the streamer checks for changes or handle recycling before destroying anything. A changed region, or a journal window that overflowed before completion, remains resident and is not considered unloaded. The focus must leave and re-enter before a failed/stale save is retried.
- Mutate components during asynchronous saves through World::UpdateComponent, World::MarkComponentChanged, World::NotifyComponentChanged, or World::NotifyEntityChanged. Direct writes through a mutable component pointer do not publish journal records and therefore cannot be detected by this guard.
- maxResidentBytes enables a byte-admission budget. It requires estimateRegionBytes, which must return a conservative upper bound for each region. Both resident regions and in-flight load reservations count against the budget; oversized or currently inadmissible regions are deferred before invoking the loader.
- maxConcurrentSaves bounds simultaneous snapshot writes. maxSaveSnapshotBytes independently bounds the aggregate estimated memory held by save snapshots and also requires the same conservative estimator. Snapshot work is deferred when either limit is reached. These are estimator-backed admission bounds, not hardware measurements of actual RAM/VRAM, and providers must keep estimates conservative.
- WaitForIo() waits for provider jobs but does not commit results; call Update() on the owning thread to process completions. Destruction requests cancellation and waits for outstanding I/O before releasing callback state.

## Scheduler integration

Create the streamer with real scene/asset persistence providers, then register it while the scheduler is mutable (before the world starts):

```cpp
WorldStreamingSystem streaming(
    loadRegionFromSceneAndAssets,
    saveRegionToSceneStorage,
    config);

const auto token = streaming.RegisterWith(
    *lifecycle.GetScheduler(),
    [](const World& world) {
        // Resolve the active player or camera TransformComponent here.
        return std::array<float, 3>{playerX, playerY, playerZ};
    });
```

The streamer object must outlive the scheduler callback. Keep the focus provider connected to the active player/camera transform. Call `WaitForIo()` during controlled shutdown before destroying the streamer.

## Provider contract and current boundaries

The load provider must construct a complete region in the supplied staging `World`, including its entity components. The save provider must durably persist the supplied snapshot before returning true; it is the integration point for the existing scene serializer and asset/resource store. Both callbacks run on worker threads and must not touch the live `World` or thread-affine GPU APIs.

Only entities with `TransformComponent` are assigned to spatial regions. Entities without transforms remain global. Component snapshots require copyable component types. Region payloads with entity IDs that collide with currently live entities are rejected. GPU resource creation/destruction must be marshalled by the provider to the renderer's owning thread; the streaming worker must not issue graphics API calls.

The resident-region budget is a region-count bound, not a byte-accurate GPU/CPU memory estimator. Cross-region entity references held inside arbitrary user components remain the responsibility of those component serializers/providers.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
