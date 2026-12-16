# Failure and recovery
Listener and middleware exceptions are converted to EventResult failures; they do not unwind through the publisher. Queue saturation returns QueueFull in reject mode or blocks the producer in block mode. Shutdown(drain=true) stops accepting new work and drains queued tasks; Shutdown(false) discards pending tasks.

The dead-letter container is bounded and memory-only. It does not persist across process restart. Automatic retry, dead-letter routing and replay authorization remain integration work and must not be described as active guarantees until implemented and tested.

## Implemented retry path
`EventDeliveryExecutor` invokes a delivery callback, applies `EventRetryPolicy` delays through `EventRetryScheduler`, and sends exhausted failures to the configured `EventFailureHandler` / in-memory `DeadLetterQueue`. Retries are process-local and are lost on process termination. The callback must be safe to invoke more than once; this API does not provide exactly-once delivery.

## Journal format and replay
`EventJournal` appends versioned binary records containing a monotonically increasing sequence, event type, payload bytes and CRC32 checksum. `EventPersistenceStore` exposes append and ordered replay; `EventRecoveryManager` replays records through an application-supplied callback. A truncated or checksum-invalid record is reported as a recovery error. The caller is responsible for serializing event payloads and for making replay handlers idempotent.

The journal flushes the C++ stream after each append. It does not currently issue platform-specific fsync/FlushFileBuffers calls, implement compaction, or provide transactional coupling between journal append and listener side effects. Do not treat this as a power-loss durability or exactly-once guarantee.

## Remaining work
The persistent dead-letter store is now implemented as a dedicated journal-backed store. It must use its own journal file because it interprets every journal record as a dead-letter operation. Event-bus automatic journaling, route-aware replay, schema migrations, and network/TLS transport remain unimplemented. Transport/security interfaces alone are not a TLS implementation.
