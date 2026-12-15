# Scene Runtime Synchronization

`GPlatform/Scene/SceneRuntimeSynchronization.hpp` coordinates scene lifecycle changes and incremental ECS world changes with runtime consumers.

## Runtime integration

`GameSessionController` owns the coordinator and integrates it with the actual fixed-step runtime scheduler:

- It registers the runtime event bridge during construction.
- When a play session starts, it registers the coordinator against that session's isolated runtime `Scene` and a monotonically increasing session generation.
- The scheduler invokes the coordinator at `INT_MAX` priority, after core gameplay and plugin systems with lower priorities.
- The coordinator publishes `RuntimeSceneSynchronizedEvent` through the same EventBus used by runtime systems. The event contains the scene ID, session generation, frame number, full-resynchronization flag, and incremental ECS journal batch.
- Stopping the session unregisters the scheduler callback before destroying the runtime scene. Starting another session establishes a new generation and triggers full resynchronization for every consumer.

Consumers can subscribe to `RuntimeSceneSynchronizedEvent` to update scene-side caches. The standalone `SceneManager` overload remains available for editor or other SceneManager-owned scheduler loops. Register any additional consumers before the first scheduler update, and keep the coordinator and scene alive until its scheduler callback is unregistered.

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
