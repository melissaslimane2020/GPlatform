# Threading
ThreadPool uses a fixed worker set, a guarded FIFO queue, and a condition variable. Shutdown prevents new work and drains queued work before joining workers. TaskGraph submits independent ready tasks concurrently. TaskScheduler provides cooperative cancellation tokens. AsyncEventQueue has one dedicated consumer thread and bounded queue policies. EventBus copies subscriber callables under its mutex and invokes them after unlocking. Logger, Profiler, Metrics, TrackingAllocator, and PoolAllocator protect shared state. ConfigWatcher invokes callbacks on its own polling thread. EngineRuntime lifecycle and tick are owner-thread operations and are not internally synchronized.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
