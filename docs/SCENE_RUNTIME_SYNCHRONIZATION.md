# Scene Runtime Synchronization

`GPlatform/Scene/SceneRuntimeSynchronization.hpp` coordinates scene lifecycle changes and incremental ECS world changes with runtime consumers.

## Runtime integration

The coordinator is registered as the final system in the scene's `SystemScheduler`. Register it after simulation and render-preparation systems so consumers observe the completed state for that frame:

```cpp
#include "GPlatform/Scene/SceneRuntimeSynchronization.hpp"

Scene::SceneRuntimeSynchronization synchronization;
synchronization.RegisterConsumer("renderer-scene-cache",
    [](const Scene::World& world, const Scene::SceneRuntimeSyncContext& context)
    {
        if (context.fullResynchronization)
        {
            // Rebuild the renderer's scene-side cache from the active world.
            RebuildSceneCache(world, context.sceneId, context.sceneGeneration);
            return;
        }

        for (const auto& change : context.changes.changes)
            ApplySceneChange(world, change);
    });

const auto syncToken = synchronization.RegisterWith(systemScheduler, sceneManager);

// Each frame, update the active scene's scheduler. The synchronization callback
// runs after earlier-priority systems and dispatches their world changes.
if (const auto* active = sceneManager.GetCurrentScene())
    systemScheduler.Update(const_cast<Scene::World&>(active->world), deltaSeconds);

// Before destroying the coordinator, unregister its callback while the scheduler
// is mutable and before either referenced object is destroyed.
synchronization.UnregisterFrom(systemScheduler);
```

The example's `RebuildSceneCache` and `ApplySceneChange` are application-owned consumer functions; the coordinator itself supplies the real scene/world data and dispatch lifecycle.

## Guarantees

- The scheduler callback verifies that the updated `World` is the current `SceneManager` world. It does not dispatch changes from an unrelated or stale world.
- Each consumer owns an independent world-change journal cursor. A consumer cannot acknowledge changes for another consumer.
- First registration and every scene-generation change trigger a full-resynchronization callback. Consumers must rebuild caches and invalidate old entity handles on this path.
- Normal frames deliver only records returned by `World::ReadChangesSince`.
- If a consumer's journal cursor has fallen behind retained history, it receives a full-resynchronization request instead of an incomplete incremental batch.
- Consumers run synchronously on the scheduler/world-owning thread, after the systems with lower priorities.
- A throwing consumer is isolated; its cursor is not advanced, and its batch is retried on a later frame. Consumers must make processing idempotent because a callback may have partially applied work before throwing.
- Duplicate consumer names, empty callbacks, registration during dispatch, recursive dispatch, and use from a non-owner thread are rejected.
- `Stats()` reports frame count, delivered batches/changes, full resynchronizations, failures, and consumer count.

## Boundaries

This coordinator is the scene-to-runtime change-dispatch boundary; it does not pretend that renderer, physics, or audio backends exist when they are not implemented. Each backend must register a consumer that applies the delivered changes to its actual resources. GPU calls must remain on the graphics-context owner thread. Cross-thread world mutations should continue to use `WorldStateSynchronization`, which commits commands on the ECS owner thread before this final synchronization stage.

## Verification status

The implementation is header-only and is included by consumers explicitly. It has been committed to `main`. A Windows/MSVC compile and runtime test has not been run in this environment; no successful build or runtime validation is claimed.
