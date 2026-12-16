# Additive Scene Loading

`GPlatform/Scene/AdditiveSceneManager.hpp` adds scene composition without replacing the active base scene.

## Runtime composition

- `AdditiveSceneManager::AddScene` merges a parsed `Scene` into the active base world's ECS storage.
- Source entity IDs are remapped to fresh destination IDs, preventing collisions with the base scene and other additive layers.
- All registered component pools are copied through `World::CopyEntityComponentsTo`. Non-copyable component data rejects the merge.
- Entity enabled state and parent/child relationships are reconstructed after entity creation.
- Merged entities live in the active base scene's actual `World`, so existing world queries, simulation systems, and render consumers that read that world see the composed entities without a second render-only scene list.
- A failed merge rolls back the entities created for that layer.
- `RemoveScene(id)` removes only the selected layer's entities; the base scene and other layers remain.
- Replacing or closing the base scene invalidates the additive layer index so stale entity IDs are never used against a different world.
- Layer listing, entity counts, capacity checks, error reporting, and load/unload events are exposed as runtime APIs.

## Concurrent file loading

`AsyncAdditiveSceneLoader` submits each file parse/validation task to the existing `Core::JobSystem`. Multiple requests can be in flight simultaneously. Worker threads build isolated `Scene` candidates and do not touch the active world. Call `Pump(additiveManager, maxCommits)` from the owning runtime/editor thread to merge completed candidates.

Each request supports:
- request IDs and state/progress/path/error status;
- cooperative cancellation serialized against the final merge;
- bounded owner-thread commits per pump;
- pending request counts and completed-record cleanup with `Forget`.

Example:

```cpp
Core::JobSystem jobs;
if (!jobs.Start(2))
    throw std::runtime_error("Could not start scene workers.");

SceneManager scenes;
(void)scenes.NewScene(L"Persistent Base");
AdditiveSceneManager composition(scenes);
AsyncAdditiveSceneLoader loader(jobs);

const auto lighting = loader.Request("Scenes/Lighting.gscene");
const auto environment = loader.Request("Scenes/Environment.gscene");

// Each frame, on the SceneManager owner thread:
(void)loader.Pump(composition, 2);
```

Keep the JobSystem alive longer than the loader. GPU resource creation remains on the renderer's owning thread; this system merges ECS scene data and preserves asset GUID references, but does not create graphics resources on worker threads.

## Tests

`GPlatform.AdditiveSceneLoading` covers multi-layer composition, entity hierarchy/component copying, selective unload, simultaneous asynchronous file preparation, owner-thread commit, request cleanup, and base-scene replacement. The test target is registered in CMake. No build or runtime result is claimed until it is run on a supported Windows/MSVC environment.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
