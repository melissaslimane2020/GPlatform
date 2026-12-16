# Architecture

`GPlatformJobSystem` is the single compiled owner of the scheduler. Public API types are separated from implementation. JobSystem owns worker threads and per-worker priority deques; each queued entry carries an allowed-worker bit mask. A worker consumes its own queue first and may steal only jobs whose affinity mask includes it.

JobGroup is a scoped submission/cancellation layer over JobSystem, not a second thread pool. RuntimeTaskCoordinator builds a directed acyclic execution graph from explicit dependencies and resource hazards. Read/read access is compatible; any write conflict introduces a registration-order edge. Ready nodes execute as a batch and all futures in a batch are joined before dependent work is admitted.

Synchronization helpers are concrete primitives built from standard C++ synchronization facilities.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
