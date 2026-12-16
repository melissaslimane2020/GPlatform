# GPlatform Job System

The JobSystem library owns worker lifecycle, priority queues, worker affinity, work stealing, bounded queue admission, failure reporting and optional worker scaling. Public headers live under `Public/GPlatform/Core`; implementation units live under `Source`.

## Core contracts
- `JobSystem::Start` starts a fixed or configured worker pool; `Shutdown` stops admission and drains queued work before joining workers.
- `Submit` returns a standard future. Callable exceptions remain observable through that future and are also sent to the configured failure handler.
- `JobGroup` tracks submitted, completed, failed and outstanding work and provides cooperative stop tokens.
- `RuntimeTaskCoordinator` executes dependency/resource-safe batches and rejects unknown dependencies and cycles.
- Synchronization primitives expose blocking, timed and cooperative-cancellation waits where applicable.

See ARCHITECTURE.md and THREADING_MODEL.md for ownership and scheduling semantics.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
