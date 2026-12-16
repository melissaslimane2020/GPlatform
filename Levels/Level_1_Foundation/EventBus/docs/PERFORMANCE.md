# Performance
The current implementation uses a type_index lookup, copies a shared-pointer subscriber snapshot per publication, stable-sorts that snapshot by listener priority, and invokes callbacks without holding the registry lock. Async work uses a bounded mutex/condition-variable queue and a configurable worker count.

No throughput or latency target is claimed. Benchmarks must report compiler, build mode, CPU, worker count, queue capacity, event size, subscriber count, warm-up, repetitions and percentile latency. Avoid publishing performance claims based on a single local run.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
