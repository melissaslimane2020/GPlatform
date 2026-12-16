# Scene Runtime Synchronization

`include/GPlatform/Scene/SceneRuntimeSynchronization.hpp` coordinates scene lifecycle changes and incremental ECS world changes with runtime consumers.

## Runtime integration

`GameSessionController` owns the coordinator and integrates it with the actual fixed-step runtime scheduler:

- It registers the runtime event bridge during construction.
- When a play session starts, it registers the coordinator against that session's isolated runtime `Scene` and a monotonically increasing session generation.
- The scheduler invokes the coordinator at `INT_MAX` priority, after core gameplay and plugin systems with lower priorities.
- The coordinator publishes `RuntimeSceneSynchronizedEvent` through the same EventBus used by runtime systems. The event contains the scene ID, session generation, frame number, full-resynchronization flag, and incremental ECS journal batch.
- Stopping the session unregisters the scheduler callback before destroying the runtime scene. Starting another session establishes a new generation and triggers full resynchronization for every consumer.

Consumers can subscribe to `RuntimeSceneSynchronizedEvent` to update scene-side caches. The standalone `SceneManager` overload remains available for editor or other SceneManager-owned scheduler loops. Register any additional consumers before the first scheduler update, and keep the coordinator and scene alive until its scheduler callback is unregistered.

## Guarantees

- The scheduler callback verifies that the updated `World` is the exact world owned by the active runtime `Scene`. The SceneManager overload applies the equivalent active-scene check for editor-owned loops.
- Each consumer owns an independent world-change journal cursor. After dispatch, the coordinator acknowledges only the prefix reached by every registered consumer, so a slow or failed consumer retains its retry window without allowing the journal to grow indefinitely.
- All runtime consumers of this journal must register through the coordinator; it owns the acknowledgement boundary for that World.
- First registration and every scene-generation change trigger a full-resynchronization callback. Consumers must rebuild caches and invalidate old entity handles on this path.
- Normal frames deliver only records returned by `World::ReadChangesSince`. Runtime movement marks changed `TransformComponent` values, the transform cache marks changed derived matrices, and the camera system marks changed camera matrices/validity so those updates enter the same journal.
- Systems that directly edit an existing component's fields must call `World::MarkComponentChanged<T>(entityId)` (or `NotifyComponentChanged<T>`) after the edit. Mutating a component through a raw pointer/reference is not automatically observable by the ECS journal.
- If a consumer's journal cursor has fallen behind retained history, it receives a full-resynchronization request instead of an incomplete incremental batch.
- Consumers run synchronously on the scheduler/world-owning thread, after the systems with lower priorities.
- A throwing consumer is isolated; its cursor is not advanced, and its batch is retried on a later frame. Consumers must make processing idempotent because a callback may have partially applied work before throwing.
- Duplicate consumer names, empty callbacks, registration during dispatch, recursive dispatch, and use from a non-owner thread are rejected.
- `Stats()` reports frame count, delivered batches/changes, full resynchronizations, failures, and consumer count.

## Boundaries

This coordinator is the scene-to-runtime change-dispatch boundary. The current renderer consumes the active runtime scene during the host render callback, and runtime audio synchronization remains in its existing post-simulation/pre-render path. `RuntimeSceneSynchronizedEvent` is the extension point for additional scene-aware backends; it does not claim that a physics backend or a complete production renderer has been added. GPU calls must remain on the graphics-context owner thread. Cross-thread world mutations should continue to use `WorldStateSynchronization`, which commits commands on the ECS owner thread before this final synchronization stage. `Stats()` is intended to be queried on the scheduler owner thread.

## Verification status

The implementation is header-only and is integrated into `GameSessionController`. A focused `GPlatform.SceneRuntimeSynchronization` integration test is registered in the opt-in CMake test suite. The source and test have been committed to `main`, but the Windows/MSVC build and test have not been run in this environment; no successful build or runtime validation is claimed.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
