# Scene Runtime Synchronization (System 32)

## Authority

This directory is the sole authoritative home of GPlatform's Scene Runtime Synchronization system. It owns the runtime synchronization coordinator, its public interface, focused integration tests, build registration, and system documentation.

No second implementation, copied header, duplicate test, or parallel documentation for this system may be maintained elsewhere in the repository. Runtime clients integrate through the public header in this module.

## Responsibilities

- Deliver full scene-state resynchronization when a consumer is first registered, a scene generation changes, or the ECS change journal can no longer provide a complete incremental range.
- Deliver differential ECS journal batches to registered runtime consumers.
- Maintain an independent acknowledgement cursor for every consumer.
- Retain and retry a failed consumer's unacknowledged changes without blocking consumers that have already succeeded.
- Run at the final scheduler priority on the owning world thread, with active-scene/world identity checks.
- Expose synchronization statistics and publish the runtime synchronization event through the existing GameSessionController integration.

## Layout

- `include/GPlatform/Scene/SceneRuntimeSynchronization.hpp`: sole public implementation and API.
- `tests/SceneRuntimeSynchronizationTests.cpp`: focused integration test.
- `docs/SCENE_RUNTIME_SYNCHRONIZATION.md`: architecture, contracts, and limitations.
- `CMakeLists.txt`: module include registration and optional test target.

## Ownership boundaries

The coordinator consumes the ECS change journal; it does not own ECS/World or cross-thread command application. `WorldStateSynchronization/` remains the authoritative system for committing cross-thread world mutations on the ECS owner thread. `SceneManager/` remains the owner of scene lifecycle and management. `GameSessionController` is a runtime client and integration point, not a second implementation.

The renderer and audio systems may consume synchronization notifications, but this module does not claim that their complete backend synchronization is implemented by the coordinator.
