# Public API

Public headers for the unified event library belong here and use the namespace `GPlatform::Events`.

Headers must expose stable contracts and keep implementation details in `src/` where practical. Template dispatch primitives may remain header-defined when required by C++ compilation.

Planned API units: Event, EventTypes, EventSchema, EventFilter, EventSubscription, EventRouting, EventMiddleware, EventDispatcher, EventBus, AsyncEventQueue, EventReliability, EventRetryPolicy, DeadLetterQueue, EventStore, EventReplay, EventDiagnostics, and EventSecurity.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
