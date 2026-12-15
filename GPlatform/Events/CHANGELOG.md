# Changelog
## 1.0.0 — Initial in-process core
- Typed thread-safe subscriptions with RAII cancellation and one-shot listeners.
- Synchronous publication and bounded asynchronous dispatch.
- Schema validation hooks, ordered middleware, lifecycle snapshots and atomic metrics.
- Bounded queue, retry delay policy, in-memory dead-letter storage.
- Length-bounded distributed frame codec and transport/security provider contracts.
- No built-in network transport, cryptographic implementation, durable persistence or exactly-once guarantee is claimed.
