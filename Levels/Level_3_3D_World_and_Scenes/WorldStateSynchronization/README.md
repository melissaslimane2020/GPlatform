# World State Synchronization

The sole authoritative implementation of cross-thread world-state synchronization in GPlatform.

## Responsibilities

- Accept world mutation transactions from worker threads through a bounded queue.
- Execute queued mutations only on the world-owning thread.
- Detect optimistic concurrency conflicts using expected world versions.
- Publish immutable application-defined snapshots after successful mutations.
- Expose transaction results and queue/application diagnostics.
- Integrate with the world system scheduler.

## Authoritative layout

- `include/GPlatform/Scene/WorldStateSynchronization.hpp`: public implementation.
- `tests/WorldStateSynchronizationTests.cpp`: concurrency, capacity, conflict, ownership, and scheduler tests.
- `docs/WORLD_STATE_SYNCHRONIZATION.md`: threading and integration contract.
- `CMakeLists.txt`: module target and test integration.

No implementation, test, or documentation copy is maintained elsewhere in the repository.
