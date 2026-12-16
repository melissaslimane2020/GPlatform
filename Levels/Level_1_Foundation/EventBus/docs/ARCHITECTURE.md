# Architecture
The library is an in-process typed event service. Producers publish immutable-by-convention values; subscribers receive const references during callback execution. The bus owns the asynchronous queue and worker threads. Domain event structures remain owned by their domain modules (Scene, Resources, Runtime), not by this transport library.

Dispatch path: publish -> optional schema validation -> middleware chain -> stable priority-ordered subscriber snapshot -> callbacks -> atomic metrics. Subscriber registry locks are not held while user callbacks execute. Each subscription has a cancellation gate so Reset waits for an in-flight callback and prevents a later invocation. A one-shot subscription is deactivated before its callback begins.

Asynchronous publication stores an owned event value in a bounded queue. Queue closure either drains pending tasks or discards them according to Shutdown(drain). This is an in-process mechanism, not a durable message broker.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
