# World State Synchronization

The sole authoritative implementation of cross-thread world-state synchronization in GPlatform.

## Responsibilities

- Accept world mutation transactions from worker threads through a bounded queue.
- Execute queued mutations only on the world-owning thread.
- Detect optimistic concurrency conflicts using expected world versions, with opt-in bounded retries that preserve FIFO command order.
- Preserve accepted command identity and completion order across bounded drain budgets.
- Publish immutable application-defined snapshots after successful mutations.
- Expose transaction results and queue/application diagnostics.
- Integrate with the world system scheduler.

## Authoritative layout

- `include/GPlatform/Scene/WorldStateSynchronization.hpp`: public implementation.
- `tests/WorldStateSynchronizationTests.cpp`: concurrency, ordering, accepted-command delivery, capacity, conflict/retry, ownership, and scheduler tests.
- `docs/WORLD_STATE_SYNCHRONIZATION.md`: threading and integration contract.
- `CMakeLists.txt`: module interface target; the repository root `CMakeLists.txt` registers the test executable with CTest.

No implementation, test, or documentation copy is maintained elsewhere in the repository.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
