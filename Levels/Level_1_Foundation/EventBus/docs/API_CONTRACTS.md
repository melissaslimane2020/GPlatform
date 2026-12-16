# API contracts
- Subscribe<T> callbacks must accept const T&. The returned EventSubscription is move-only and cancels on destruction.
- Publish<T> dispatches synchronously and returns EventResult. Listener exceptions are contained and represented as ListenerFailed; remaining listeners still run.
- PublishAsync<T> copies/moves an owned event value into the bounded queue and returns immediately with queue acceptance or QueueFull/Stopped.
- SubscribeFiltered<T> evaluates its predicate immediately before invoking the listener.
- EventSchema<T> may be specialized; Register<T> installs the validator for the bus. A false result rejects publication before any listener is invoked.
- Middleware is composed in registration order and must call next at most once. A middleware may return an explicit rejection result.
- EventPriority orders listeners of the same event type; it does not currently schedule queue jobs by priority.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
