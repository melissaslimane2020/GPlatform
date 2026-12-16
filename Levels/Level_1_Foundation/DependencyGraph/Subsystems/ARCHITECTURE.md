# Architecture
The registry stores descriptors under a mutex. The resolver snapshots and validates dependencies, versions and platform capabilities. The graph uses consumer-to-provider edges; deterministic topological sorting emits providers first. The lifecycle orchestrator executes the plan synchronously, rolls back successful initialization in reverse order and shuts down in reverse order. Graph independence is not assumed to imply thread safety; startup is not implicitly parallelized.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
