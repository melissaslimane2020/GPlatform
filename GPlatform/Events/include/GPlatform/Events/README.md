# Public API

Public headers for the unified event library belong here and use the namespace `GPlatform::Events`.

Headers must expose stable contracts and keep implementation details in `src/` where practical. Template dispatch primitives may remain header-defined when required by C++ compilation.

Planned API units: Event, EventTypes, EventSchema, EventFilter, EventSubscription, EventRouting, EventMiddleware, EventDispatcher, EventBus, AsyncEventQueue, EventReliability, EventRetryPolicy, DeadLetterQueue, EventStore, EventReplay, EventDiagnostics, and EventSecurity.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
