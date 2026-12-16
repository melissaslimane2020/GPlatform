# Public API

Public headers for the unified event library belong here and use the namespace `GPlatform::Events`.

Headers must expose stable contracts and keep implementation details in `src/` where practical. Template dispatch primitives may remain header-defined when required by C++ compilation.

Planned API units: Event, EventTypes, EventSchema, EventFilter, EventSubscription, EventRouting, EventMiddleware, EventDispatcher, EventBus, AsyncEventQueue, EventReliability, EventRetryPolicy, DeadLetterQueue, EventStore, EventReplay, EventDiagnostics, and EventSecurity.
