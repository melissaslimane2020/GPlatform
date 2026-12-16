# Scene Profiling & Diagnostics

GPlatform exposes a per-scene profiler through `SceneManager::GetSceneProfiler()`.

## Runtime integration

The scene/game loop reports measured durations; the profiler never invents timings:

```cpp
const auto started = std::chrono::steady_clock::now();
RunSceneFrame(scene);
const double elapsed = std::chrono::duration<double, std::milli>(
    std::chrono::steady_clock::now() - started).count();
sceneManager.RecordSceneFrame(scene, elapsed);
sceneManager.RecordScenePhase(scene.id, "Update", updateMilliseconds);
sceneManager.RecordScenePhase(scene.id, "Render", renderMilliseconds);
sceneManager.AttachSceneScheduler(scene.id, scheduler); // once after scheduler setup
```

Use `GetSceneProfiler().Snapshot(scene.id)` to read the bounded history, average/P95 frame duration, instantaneous FPS, phase last/average timings, ECS counts, resource-reference counts, estimated CPU memory and frame-budget alerts. `TrackedScenes()` lists scenes with samples; `ForgetScene(id)` clears a scene's retained history.

## Measurement boundaries

- Frame and phase durations are measured by the caller around actual work.
- Entity, archetype, component-type, model/material/texture reference and audio-source counts come from the live scene World.
- `estimatedCpuBytes` is a deliberately labeled estimate of known scene-owned CPU structures and string capacities. It is not a process heap profiler and does not claim complete accounting for arbitrary component allocations.
- GPU memory remains unavailable until a renderer backend supplies actual allocation telemetry; no fabricated GPU values are reported.
- History is bounded per scene; over-budget frames generate scene-specific alerts.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
