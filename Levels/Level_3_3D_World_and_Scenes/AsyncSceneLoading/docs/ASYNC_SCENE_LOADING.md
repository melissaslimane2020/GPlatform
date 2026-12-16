# Asynchronous Scene Loading

`include/GPlatform/Scene/AsyncSceneLoader.hpp` implements asynchronous scene preparation using the engine's existing `Core::JobSystem`.

## Execution and ownership

- The editor's File → Open Scene command submits scene file parsing and validation through `Request(path)` to a high-priority worker job. The worker builds a private `Scene` candidate and never reads or mutates the active scene.
- The editor's frame timer polls the loader and commits completed candidates before viewport rendering. It reports failures without replacing the current scene, cancels stale requests when a new scene/project is selected, and blocks Play mode until a pending scene activation completes.
- The active scene remains usable while the candidate is being loaded. No live ECS storage, editor state, EventBus, or renderer resource is accessed from the worker.
- `Pump(sceneManager, maxCommits)` is polled from the editor/runtime owner thread. It checks ready futures without blocking and commits only fully loaded candidates.
- `SceneManager::ActivateLoadedScene` performs the owner-thread activation, binds the scene EventBus, updates the saved path and generation, and publishes the normal close/activation lifecycle events. It supports both an empty manager and replacement of an existing scene.
- Parsing/validation failures leave the active scene and generation unchanged. The request exposes a failure state and diagnostic.
- Cancellation is cooperative. A file parse already in progress may finish, but its candidate is discarded. A per-request commit mutex serializes cancellation against the final activation so a successful cancellation cannot race with a scene swap.
- Request status exposes request ID, state, progress estimate, source path, and error. Completed records can be released with `Forget`; `PendingCount` reports queued, loading, and ready-to-commit requests.

## Integration

Keep the JobSystem alive longer than the loader. Start the pool before submitting requests, and call `Pump` regularly from the same thread that owns the SceneManager:

```cpp
Core::JobSystem jobs;
if (!jobs.Start(2))
    throw std::runtime_error("Could not start scene worker pool.");

Scene::AsyncSceneLoader loader(jobs);
const auto requestId = loader.Request(scenePath);

// Each editor/runtime frame:
(void)loader.Pump(sceneManager, 1);

Scene::AsyncSceneLoadStatus status;
if (loader.GetStatus(requestId, status))
{
    // Display status.progress and status.error in the editor if desired.
}
```

Do not call `SceneSerializer::Load`, `SceneManager::ActivateLoadedScene`, or GPU APIs from the loading worker. GPU resource creation remains the responsibility of the renderer's owning thread after scene activation.

## Verification

`GPlatform.WorldLifecycle` includes integration coverage for worker-thread parsing, preserving the old active scene until owner-thread commit, successful scene activation, invalid-file failure reporting, cancellation, and request cleanup. The Windows/MSVC test executable must be built and run on a supported Windows toolchain; no build or runtime result is claimed by this source change alone.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
