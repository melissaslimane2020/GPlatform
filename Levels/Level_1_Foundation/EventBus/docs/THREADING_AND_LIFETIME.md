# Threading and lifetime
The subscription registry, queue, metrics and schema registry synchronize their shared state. Listener callbacks are not invoked while the registry mutex is held. A per-subscription recursive gate serializes invocations for that subscription and makes Reset wait for an active callback; recursive locking permits self-cancellation from within the callback.

With multiple workers, different subscriptions and different events may execute concurrently. A listener must synchronize its own mutable state. Async publication owns its event value, but any pointers or references stored inside that value remain the publisher's lifetime responsibility.

Call Shutdown from any thread; if called from a worker callback, that worker detaches itself and exits after the callback returns. Avoid blocking queue overflow from inside a listener when all workers could be occupied by producers.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
