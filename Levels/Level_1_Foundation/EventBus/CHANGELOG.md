# Changelog
## 1.0.0 — Initial in-process core
- Typed thread-safe subscriptions with RAII cancellation and one-shot listeners.
- Synchronous publication and bounded asynchronous dispatch.
- Schema validation hooks, ordered middleware, lifecycle snapshots and atomic metrics.
- Bounded queue, retry delay policy, in-memory dead-letter storage.
- Length-bounded distributed frame codec and transport/security provider contracts.
- No built-in network transport, cryptographic implementation, durable persistence or exactly-once guarantee.

## Unreleased
- Defined EventBus subscription lifecycle semantics: per-publication snapshots, stable priority ordering, non-blocking cancellation of already-admitted callbacks, one-shot admission, and shutdown quiescence behavior.
- Added focused lifecycle coverage for RAII/move/reset, reentrant subscribe/unsubscribe/publish, concurrent one-shot delivery, concurrent subscription churn, listener failure isolation, shutdown racing with an in-flight callback, and shutdown reentered from a listener.
- Delayed retry scheduling, retrying delivery execution, and failure forwarding to the in-memory dead-letter queue.
- Versioned append-only event journal, persistence-store wrapper, checksum validation, and callback-driven recovery replay.
- Added explicit bounded-queue overflow modes: reject newest, drop oldest pending task, or block the producer.
- Added consistent queue snapshots for current depth, configured capacity, high-water mark, accepted/rejected/dropped tasks, blocked producers, and closure state. Forced non-draining shutdown counts discarded pending tasks as dropped.
- These additions do not claim durable retries, power-loss durability, exactly-once delivery, network transport, or TLS.

## GPlatform level architecture and canonical placement
- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within Levels/, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
