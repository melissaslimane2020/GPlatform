# Scene Runtime Synchronization (System 32)

## Authority

This directory is the sole authoritative home of GPlatform's Scene Runtime Synchronization system. It owns the runtime synchronization coordinator, its public interface, focused integration tests, build registration, and system documentation.

No second implementation, copied header, duplicate test, or parallel documentation for this system may be maintained elsewhere in the repository. Runtime clients integrate through the public facade in this module.

## Responsibilities

- Deliver full scene-state resynchronization when a consumer is first registered, a scene generation changes, or the ECS change journal can no longer provide a complete incremental range.
- Deliver differential ECS journal batches to registered runtime consumers.
- Maintain an independent acknowledgement cursor for every consumer.
- Retain and retry a failed consumer's unacknowledged changes without blocking consumers that have already succeeded.
- Capture optional immutable, owned full-snapshot payloads at an explicitly identified World journal cursor.
- Run at the final scheduler priority on the owning world thread, with active-scene/world identity checks.
- Expose aggregate statistics and detached per-consumer diagnostics.

## Layout

- `include/GPlatform/Scene/SceneRuntimeSynchronization.hpp`: stable public facade and scheduler integration.
- `include/GPlatform/Scene/SceneRuntimeSyncTypes.hpp`: public context, immutable snapshot envelope, recovery reason and statistics types.
- `include/GPlatform/Scene/SceneRuntimeSyncDispatcher.hpp`: consumer registration, owner-thread dispatch, acknowledgement and callback isolation.
- `include/GPlatform/Scene/SceneRuntimeSyncRecovery.hpp`: initial/generation/gap detection and full-resynchronization cursor selection.
- `include/GPlatform/Scene/SceneRuntimeSyncDiagnostics.hpp`: detached aggregate and per-consumer diagnostic value types, including classified failures.
- `SceneRuntimeSyncTypes.hpp` and the public facade expose cooperative cancellation tokens, per-delivery steady-clock deadlines, and typed retryable/permanent consumer failures.
- `tests/SceneRuntimeSynchronizationTests.cpp`: focused integration and recovery regression tests.
- `docs/SCENE_RUNTIME_SYNCHRONIZATION.md`: current runtime architecture, contracts, and limitations.
- `docs/SCENE_RUNTIME_SYNCHRONIZATION_MASTER_PLAN.md`: target architecture, audit findings, roadmap, and production-readiness criteria.
- `CMakeLists.txt`: module include registration and optional test target.

## Snapshot contract

A consumer may install a `SnapshotProvider` through `SetSnapshotProvider`. The provider runs synchronously on the World-owning thread and must return a non-null, independently owned `shared_ptr<const T>` payload. The coordinator records the scene ID, scene generation, World ID, frame, and journal cursor in a `SceneRuntimeSyncSnapshot`; all full-resynchronization consumers in that dispatch share the same immutable envelope and payload.

The provider must capture the complete consumer-relevant state represented by exactly that journal cursor. The coordinator checks that the World ID and journal cursor remain unchanged across provider execution. It cannot inspect or prove the semantic completeness of a type-erased payload; that responsibility belongs to the provider and its tests. A failed, empty, or boundary-invalid snapshot is not delivered and does not advance affected consumer cursors. The next scheduler frame retries full synchronization.

The snapshot payload is optional for source compatibility. Without a configured provider, existing consumers continue to receive the legacy `const World&` callback and full-resynchronization context. Such callbacks must treat the synchronous callback window as a read-only view, not as an owned immutable snapshot.

## Ownership boundaries

The coordinator consumes the ECS change journal; it does not own ECS/World or cross-thread command application. `WorldStateSynchronization/` remains the authoritative system for committing cross-thread world mutations on the ECS owner thread. `SceneManager/` remains the owner of scene lifecycle and management. `GameSessionController` is a runtime client and integration point, not a second implementation.

The coordinator owns the journal fan-out boundary. Each consumer acknowledges independently; the journal releases only the prefix reached by every active consumer. If no consumers are registered, all current journal entries are acknowledged because a later consumer is initialized by full synchronization. Renderer, physics, and audio backend synchronization remain their respective systems' responsibilities.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
