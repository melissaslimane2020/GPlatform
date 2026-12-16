# GPlatform Job System

The JobSystem library owns worker lifecycle, priority queues, worker affinity, work stealing, bounded queue admission, failure reporting and optional worker scaling. Public headers live under `Public/GPlatform/Core`; implementation units live under `Source`.

## Core contracts
- `JobSystem::Start` starts a fixed or configured worker pool; `Shutdown` stops admission and drains queued work before joining workers.
- `Submit` returns a standard future. Callable exceptions remain observable through that future and are also sent to the configured failure handler.
- `JobGroup` tracks submitted, completed, failed and outstanding work and provides cooperative stop tokens.
- `RuntimeTaskCoordinator` executes dependency/resource-safe batches and rejects unknown dependencies and cycles.
- Synchronization primitives expose blocking, timed and cooperative-cancellation waits where applicable.

See ARCHITECTURE.md and THREADING_MODEL.md for ownership and scheduling semantics.