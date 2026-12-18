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
- `docs/SCENE_RUNTIME_SYNCHRONIZATION.md`: current runtime architecture, contracts, and limitations.
- `docs/SCENE_RUNTIME_SYNCHRONIZATION_MASTER_PLAN.md`: authoritative target architecture, audit findings, implementation roadmap, and production-readiness criteria.
- `CMakeLists.txt`: module include registration and optional test target.

## Ownership boundaries

The coordinator consumes the ECS change journal; it does not own ECS/World or cross-thread command application. `WorldStateSynchronization/` remains the authoritative system for committing cross-thread world mutations on the ECS owner thread. `SceneManager/` remains the owner of scene lifecycle and management. `GameSessionController` is a runtime client and integration point, not a second implementation.

The renderer and audio systems may consume synchronization notifications, but this module does not claim that their complete backend synchronization is implemented by the coordinator.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
