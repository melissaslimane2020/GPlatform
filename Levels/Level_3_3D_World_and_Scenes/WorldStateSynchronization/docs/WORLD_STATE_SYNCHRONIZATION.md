# World State Synchronization

`Levels/Level_3_3D_World_and_Scenes/WorldStateSynchronization/include/GPlatform/Scene/WorldStateSynchronization.hpp` provides a bounded cross-thread command queue for the ECS world.

## Threading contract

- Any producer thread may submit a mutation command. Submission is serialized by a mutex and receives a monotonically increasing transaction ID.
- The first `Drain` call pins the synchronization instance to that thread. Later drains from other threads are rejected.
- The synchronization system never gives worker threads direct access to the live ECS world. Mutations execute only while the owning thread drains the queue.
- `RegisterWith` connects the drain operation to `SystemScheduler`; register it before scheduler execution begins.
- Queue capacity is bounded. A full queue rejects new submissions with an explicit exception; it does not silently drop accepted commands.

## Versions and conflict handling

- Every successfully executed mutation advances the world version exactly once.
- A producer may submit an expected version. If the current version differs when the command reaches the owner thread, the command is rejected as a conflict without invoking its mutation.
- `Submit(mutation, expectedVersion, maxConflictRetries)` enables explicit, bounded conflict retries. The default is zero, preserving strict optimistic-concurrency behavior. A retry refreshes the expected version to the current committed version, retains the original transaction ID, and is placed at the front of the queue so later commands cannot overtake it. Only conflicts are retried; rejected or failed mutations are never replayed.
- Commands without an expected version are applied to the latest committed state.
- Each successful command captures and atomically publishes an immutable application-defined snapshot. Readers use `ReadSnapshot()` without reading ECS storage concurrently.
- Snapshot capture is supplied by the application because component serialization policy is application-specific. A capture failure is reported as `Failed`; the already-executed ECS mutation is not rolled back. The prior immutable snapshot remains published.

## Mutation contract and integration

Mutation callbacks execute on the owner thread. They must validate all preconditions before making changes and must not return false or throw after partially mutating the world. This API serializes commands and rejects stale versions; it does not provide automatic rollback for arbitrary ECS mutations.

```cpp
struct RuntimeSnapshot
{
    std::size_t entityCount = 0;
};

WorldStateSynchronization<RuntimeSnapshot> synchronization(
    [](const World& world, RuntimeSnapshot& snapshot, std::string&)
    {
        snapshot.entityCount = world.EntityCount();
        return true;
    });

const auto token = synchronization.RegisterWith(*lifecycle.GetScheduler());

synchronization.Submit([](World& world, std::string&)
{
    (void)world.CreateEntity("created-from-worker-command");
    return true;
});
```

Call `Submit` from worker threads, but keep the synchronization object alive as long as its scheduler callback is registered. The snapshot type must be safe for concurrent immutable readers.

## Diagnostics and tests

`Stats()` reports submitted, applied, conflicted, retried, rejected, and pending work. `WorldSyncResult::retryCount` reports retries for a completed transaction. `TakeResult()` retrieves individual completion results. The `GPlatform.WorldStateSynchronization` test covers concurrent producers, owner-thread enforcement, bounded queue behavior, optimistic conflicts, bounded conflict retries, command/result ordering across drain budgets, accepted-command delivery, immutable snapshot publication, and scheduler integration.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
