# Delivery guarantees
Synchronous Publish attempts each active listener in the dispatch snapshot once. It does not guarantee successful listener completion. Async PublishAsync guarantees only that the task was accepted into the process-local queue; it does not guarantee survival across process termination.

There is no exactly-once guarantee, persistent queue, acknowledgement protocol, automatic retry loop, or automatic DLQ transfer in this initial core. EventRetryPolicy computes bounded backoff delays and DeadLetterQueue stores caller-submitted failure records in memory; the application must explicitly connect those policies to its recovery flow.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
