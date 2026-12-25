# EventFailureHandler — Target Architecture and Engineering Contract

> **Document scope:** This document specifies what `EventFailureHandler.hpp` is required to represent as a public EventBus component. It is a normative design contract, not a claim that every capability described here is already implemented by the current header or source file.

## 1. Purpose

`EventFailureHandler` is the EventBus boundary responsible for converting a terminal event-delivery failure into a well-formed, traceable, policy-compliant failure record and transferring that record to the configured dead-letter destination.

It exists to ensure that a failure which cannot be resolved by the normal delivery and retry path is not silently discarded. It gives operations, recovery tooling, and authorized operators enough trustworthy context to understand what failed, why it failed, how far processing progressed, and what recovery actions are safe.

The handler is not a listener dispatcher, retry engine, event publisher, general-purpose logger, or business-workflow executor. Its responsibility begins when another EventBus component has decided that a failure is terminal (or has explicitly requested dead-lettering) and ends when the failure record has been accepted by the selected dead-letter destination or a recording failure has been surfaced to the caller.

## 2. Architectural ownership and boundaries

The component belongs to **Level 1 — Foundation**, inside the EventBus subsystem.

| Component | Owns | Must not be delegated to EventFailureHandler |
|---|---|---|
| EventDispatcher / EventBus delivery core | Invoking eligible consumers, isolating callback failures, producing delivery outcomes | Choosing business recovery actions |
| EventRetryPolicy | Retry limits, delay calculation, backoff and jitter rules | Persisting dead letters or scheduling work |
| EventRetryScheduler | Scheduling, cancellation and execution of delayed retry tasks | Deciding whether a failure is permanent |
| EventFailureHandler | Normalizing a terminal failure and recording it in the selected dead-letter destination | Running retries, invoking consumers, or publishing replacement events |
| DeadLetterQueue | Bounded in-memory retention for process-local failure records | Claiming restart durability |
| EventDeadLetterStore | Durable dead-letter records, indexing, retention, audit and controlled redrive operations | Deciding the semantic meaning of a consumer failure |
| EventJournal / recovery facilities | Journal integrity, replay and recovery primitives | Hiding failed persistence from the caller |
| EventMetrics / EventHistory / audit facilities | Operational measurements and event history | Replacing the authoritative dead-letter record |

The handler should depend on narrow, stable contracts. It must not depend on EventBus internals, concrete consumer callback types, renderer/editor systems, project-management services, or higher-level product modules. Level 1 must remain usable without depending on Levels 2–11.

## 3. Inputs and failure identity

A failure record must be tied to the original event identity. At minimum, the handler needs:

- The immutable event identifier.
- The canonical event type and schema version.
- The terminal `EventStatus` and a stable failure category.
- A bounded, sanitized diagnostic reason.
- The total number of delivery attempts, with an unambiguous definition of whether this means event attempts, consumer attempts, or both.
- The original event context or a validated immutable snapshot of its relevant metadata.
- The payload or a reference to a safely retained payload, subject to classification and storage policy.
- The identity of the failed consumer or delivery target when failure is consumer-specific.
- Correlation, trace, span and causation identifiers where available.
- A timestamp representing when terminal failure was recorded.

An event-level identifier alone is not sufficient to describe every partial-delivery failure. If one consumer succeeds and another fails, the record must preserve the failure scope and successful-delivery information. Redriving the entire event indiscriminately can repeat side effects for consumers that already succeeded. The preferred recovery unit is therefore the failed consumer/delivery unit whenever the EventBus contract supports that distinction.

The handler must not fabricate missing metadata. Unknown values remain explicitly unknown; they must not be represented as valid identifiers or inferred from unrelated fields.

## 4. When a failure may be recorded

Dead-lettering is a terminal recovery decision, not a substitute for the retry policy.

The caller must first apply the configured retry and classification policy. Examples of terminal conditions include:

- A transient delivery failure whose permitted retry budget has been exhausted.
- A permanent consumer failure that policy explicitly marks as non-retryable.
- A delivery that cannot be safely retried because its schema, authorization, or target contract is no longer valid.
- An explicit operator or system decision to quarantine an event.

The handler must reject outcomes that the EventResult contract considers accepted. It must not convert successful, accepted, accepted-queued, stored, or no-subscriber outcomes into dead letters merely because no callback ran. A no-subscriber result is a distinct delivery outcome and must be handled by routing/subscription policy, not silently reclassified as a listener failure.

The caller must distinguish a failure of the event from a failure to record that failure. These are separate operational facts.

## 5. Failure classification

A stable category should be recorded independently of free-form diagnostic text. The category vocabulary should be centrally defined and versioned, and should cover at least:

- Consumer/listener execution failure.
- Retry exhaustion.
- Consumer admission or overload rejection.
- Middleware or pipeline failure.
- Schema incompatibility or validation failure.
- Authorization or policy rejection.
- Serialization/deserialization failure.
- Transport or remote-delivery failure.
- Persistence/recovery failure.
- Explicit administrative quarantine.
- Unknown or unclassified failure.

Classification must not be based solely on parsing exception messages. Diagnostic text is for investigation; the category is for deterministic policy, filtering, metrics and automation.

A policy may declare some categories non-retryable, some retryable, and some requiring operator review. The handler records the classification it receives; it does not independently override the retry policy.

## 6. Dead-letter destination selection

The destination must be explicit and deterministic.

### In-memory destination

The in-memory `DeadLetterQueue` is appropriate for bounded, process-local diagnostics or deployments that explicitly accept loss of records on process termination. Its capacity must be finite. A full queue must cause a visible recording failure; the handler must not evict an unrelated record or report success when the new record was not retained.

### Persistent destination

The `EventDeadLetterStore` is the appropriate destination when restart recovery, operational inspection, retention, audit, or controlled redrive is required. Its durability guarantee is bounded by the journal and filesystem guarantees documented by that store and deployment.

When both destinations are configured, precedence and fallback must be explicit configuration, not an accidental consequence of pointer checks. A persistent-write failure must not silently fall back to volatile memory and then be reported as durable success. If a fallback mode is intentionally supported, the result must identify that the record is volatile and that restart durability was not achieved.

The handler must not create, compact, restore, or delete store files itself. Those lifecycle operations belong to the store and its operational controls.

## 7. Record integrity and idempotency

A dead-letter record must be internally consistent before it is submitted:

- Event ID is valid and event type is non-empty.
- Schema version is valid.
- Attempt counters have defined semantics and do not overflow.
- Timestamps use a documented clock domain and are not confused with monotonic scheduling timestamps.
- Failure category and status are valid enum values.
- Context fields respect the same bounds and validation rules as EventContext.
- Payload size is within configured limits.
- Classification and redaction metadata agree with the actual stored payload.
- Trace and correlation metadata are copied without mutation.
- The record describes the original event; it must not silently rewrite the event payload or schema.

Repeated handling of the same terminal failure must have deterministic behavior. The event identity (and, where needed, consumer/delivery identity plus failure generation) should provide an idempotency key. Duplicate calls must not create unbounded duplicate records or erase a newer failure state. The exact upsert/conflict semantics must be defined by the destination contract.

The handler must preserve the distinction between a repeated observation of the same failure and a genuinely new delivery attempt that ended in a new terminal failure.

## 8. Payload privacy and data classification

Payload retention is a security decision, not a convenience default.

The handler must honor `DataClassification` and the persistent store's configured maximum persisted classification. It must never bypass redaction rules to make debugging easier. If payload retention is disallowed, the stored record should retain:

- The original payload byte count.
- An explicit redacted marker.
- The event identity, schema and safe context needed for investigation.
- A safe diagnostic explanation that payload content was intentionally omitted.

A redacted record must not contain residual payload bytes. The original payload size must not be mistaken for retained payload size.

Diagnostics must be bounded and sanitized. Secrets, credentials, access tokens, private user content and unrestricted payload dumps must not be copied into reason strings, logs, or audit details. Any payload fingerprinting feature must use a documented cryptographic and privacy policy and must not expose sensitive content.

## 9. Concurrency and lifetime safety

The handler may be called concurrently by independent delivery workers. Its own state must therefore be immutable after construction or protected by a clearly defined synchronization strategy. It must not retain references to temporary EventResult, EventContext, strings, payload buffers, or callback-owned memory.

The handler should avoid holding internal locks while performing potentially blocking journal or filesystem operations unless the destination contract explicitly requires that lock scope. Lock ordering between the handler, queue and store must be documented to prevent deadlocks.

Destruction and shutdown must not invalidate a destination while a concurrent Handle operation is using it. Destination lifetime is owned by the containing EventBus/service composition root and must outlive all in-flight handler calls. The public contract must make this ownership rule explicit.

The handler must not spawn detached threads or create hidden retry workers. Scheduling belongs to EventRetryScheduler and lifecycle management belongs to EventBus.

## 10. Error reporting contract

A boolean result is insufficient for a production-grade failure boundary because it cannot explain whether a record was persisted, retained only in memory, rejected by validation, rejected by capacity, or lost because storage failed.

The target API should return a structured outcome with, at minimum:

- Whether the failure record was accepted.
- Which destination accepted it (persistent, volatile, or none).
- A stable recording status/category.
- A bounded diagnostic message.
- The original event ID and, if available, the stored record identity.
- Whether durability is guaranteed by the selected destination contract.

The exact public type should be shared with the EventBus error/result model rather than introducing a competing status vocabulary.

A failed recording operation must be observable by the caller and reflected in appropriate metrics/history. The handler must never swallow exceptions from its own dependencies and then claim success. If the public API is non-throwing, it must convert dependency exceptions into an explicit failed recording outcome.

If dead-letter recording itself fails, the caller must retain responsibility for a higher-level recovery path (for example, a durable outbox/checkpoint or an explicit critical diagnostic). The handler cannot promise recovery after the only copy of an event has already been lost.

## 11. Relationship to partial delivery

EventBus can deliver to multiple consumers, and an aggregate result may contain both successful deliveries and failed callbacks. The handler must not erase this distinction.

A robust failure envelope should include:

- Total eligible consumers.
- Successful consumer count or identities, subject to privacy policy.
- Failed consumer identity/identities and attempt counts.
- Whether delivery was partial or wholly unsuccessful.
- Whether retry is scoped to the failed consumer or to the complete event.
- Any idempotency requirement for redrive.

If the current caller only has an aggregate EventResult and cannot identify the failed consumer, it must record that limitation explicitly. It must not invent a consumer ID or imply that replaying the whole event is duplicate-safe.

## 12. Observability and audit

The handler should expose or contribute to counters and timings that make failure handling measurable:

- Terminal failures observed.
- Dead-letter records accepted.
- Persistent writes and volatile writes.
- Rejections due to invalid input, capacity or policy.
- Recording failures by destination and category.
- Redacted versus retained payload counts/bytes.
- Duplicate/idempotent submissions.
- Time spent recording failures.

Metrics must use bounded label cardinality. Event IDs, trace IDs, project IDs and arbitrary exception strings must not become metric labels.

The authoritative lifecycle audit of dead-letter operations belongs to `EventDeadLetterStore`. The handler should not duplicate its audit journal. It should ensure that the failure record contains enough correlation data to connect to the store's audit history.

## 13. Recovery and redrive boundary

The handler records the terminal failure. It does not execute redrive.

Authorized recovery tooling should use the persistent store's audited redrive interface and must apply current schema compatibility, authorization, idempotency and consumer availability checks before invoking delivery. A successful callback is not sufficient to delete the original record unless the store can verify that the record has not changed concurrently and that the removal is durably committed.

Failed redrive must retain the original dead letter and append a failed audit outcome. Operator deletion, retention expiry, compaction and backup restoration must remain explicit store operations with their own audit and backup policies.

## 14. Public API design expectations

The public header should remain a small, self-contained declaration of the component's stable contract.

It should:

- Include only the types required by its public signatures.
- Prefer a validated failure input/envelope over a long list of loosely related primitive parameters.
- Make destination ownership and lifetime requirements explicit.
- Expose structured recording outcomes.
- Define whether the handler is safe for concurrent calls.
- Avoid exposing store internals or journal implementation details.
- Avoid hidden global state and implicit singleton destinations.
- Keep implementation details in the corresponding source file.
- Preserve source compatibility deliberately when evolving the API.

The public API should receive enough context to construct a complete failure record. A signature that accepts only event ID, type, aggregate result, attempt count and raw payload cannot, by itself, preserve all EventContext metadata, consumer-specific failure scope, classification, retry policy, or redaction provenance. Those details must be supplied by a richer validated input contract or explicitly documented as unavailable.

## 15. Required behavioral invariants

The implementation is correct only when all of the following hold:

1. Accepted EventResult values are never dead-lettered.
2. Invalid event identity or event type is rejected before destination mutation.
3. A terminal failure is recorded at most once according to the defined idempotency key.
4. A persistent destination failure is never reported as durable success.
5. Volatile fallback, if enabled, is reported as volatile.
6. A full in-memory queue produces an explicit recording failure.
7. Payload redaction is enforced before persistence and is internally consistent.
8. Context, trace and correlation metadata are preserved without fabrication.
9. Partial delivery is not misrepresented as total delivery failure.
10. The handler does not run retries or invoke consumer callbacks.
11. Concurrent calls cannot corrupt records, destination state or object lifetime.
12. Dependency exceptions cannot escape unnoticed or be converted into false success.
13. Metrics and diagnostics do not leak payloads or create unbounded cardinality.
14. Recovery and deletion remain auditable operations owned by the store.

## 16. Verification and test strategy

Tests should verify externally observable behavior, not private implementation details.

### Unit tests

- Reject invalid EventId and empty event type.
- Reject every accepted EventStatus, including `NoSubscribers`.
- Record each supported terminal failure category.
- Preserve attempt count, status, reason and all supplied EventContext metadata.
- Bound and sanitize diagnostic text.
- Handle empty and maximum-size payloads.
- Apply classification-based payload redaction correctly.
- Reject inconsistent redaction metadata.
- Preserve partial-delivery information and failed-consumer scope.
- Return an explicit failure when the in-memory queue is full.
- Return an explicit failure when persistent storage rejects or throws.
- Verify persistent destination precedence and any configured fallback semantics.
- Verify duplicate submissions and idempotency behavior.
- Verify no retries, callbacks, or background tasks are started by the handler.

### Integration tests

- Exhaust a consumer retry policy and verify one terminal dead-letter record is produced.
- Verify a successful consumer is not replayed when another consumer failed, where per-consumer recovery is supported.
- Persist a dead letter, recreate the store, and verify the record and metadata survive restart.
- Verify redrive success removes the original only after durable completion.
- Verify redrive failure retains the original and records an audit outcome.
- Verify schema incompatibility and authorization failures follow their configured terminal policies.
- Verify storage-full, journal-corruption and I/O failure paths remain visible to EventBus recovery logic.

### Concurrency and resilience tests

- Call the handler concurrently with distinct and duplicate event identities.
- Race recording against queue capacity and store retention boundaries.
- Inject allocation, serialization and filesystem failures where the test platform permits.
- Run ThreadSanitizer where supported.
- Fuzz validation and serialization boundaries through the store's parser/fuzzer test surface.
- Verify shutdown/lifetime behavior with in-flight calls.

Tests should be deterministic: use injectable clocks or controlled timestamps where time affects assertions, avoid arbitrary sleeps, and isolate filesystem state in per-test temporary directories.

## 17. Build and integration expectations

The EventBus module is a C++20 library and its production target is `GPlatformLevel1EventBus` (also exported through the documented EventBus aliases). The handler implementation is compiled from `src/EventFailureHandler.cpp`.

The EventBus CMake configuration exposes independent switches for unit tests, stress tests, fuzzers, benchmarks, examples and sanitizer selection. The normal test suite includes `EventFailureRecoveryTests` and `EventDeadLetterStoreTests`; the existence of those targets does not, by itself, prove every invariant in this document is covered.

Any change to this header must preserve the public include layout and installed-header contract. New public types must be included in the installed `GPlatform/Events` headers and covered by the EventBus test configuration.

## 18. Current implementation observations (non-normative)

The current public declaration offers constructors for either `DeadLetterQueue` or `EventDeadLetterStore`, and a `Handle` operation receiving `EventId`, event type, `EventResult`, attempt count and an optional byte payload. The current source rejects accepted results and invalid identity/type, derives a fallback reason, constructs a `DeadLetter`, then writes to the persistent store when configured or otherwise to the in-memory queue.

That is a useful minimal starting point, but it is not the complete target contract above. In particular, the current signature does not receive a complete `EventContext`, explicit failure category, failed-consumer identity, or a separately structured recording outcome. The current implementation also does not itself define retry exhaustion, payload classification/redaction policy, or per-consumer redrive semantics. Those are requirements for the surrounding architecture and future API evolution, not capabilities to assume from this header.

The current `EventFailureRecoveryTests` exercises listener exception isolation and bounded `DeadLetterQueue` capacity directly. It does not establish full end-to-end integration between `EventFailureHandler`, retry exhaustion, persistent dead-letter recording and redrive. Additional tests are required before claiming those guarantees.

## 19. Related EventBus contracts

- `EventResult.hpp` — delivery status and accepted-result semantics.
- `EventContext.hpp` — event identity, schema, source, classification and trace metadata.
- `EventRetryPolicy.hpp` — retry limits and backoff/jitter calculation.
- `EventRetryScheduler.hpp` — delayed retry task lifecycle.
- `EventDispatcher.hpp` and the EventBus delivery core — consumer invocation and aggregate outcomes.
- `DeadLetterQueue.hpp` — bounded volatile dead-letter destination.
- `EventDeadLetterStore.hpp` — persistent storage, retention, filtering, audit and redrive.
- `EventJournal.hpp` — journal persistence primitives.
- `EventFailureRecoveryTests.cpp` and `EventDeadLetterStoreTests.cpp` — existing recovery-related test entry points.

---

**Design principle:** EventFailureHandler must make terminal failure explicit, complete, safe to retain, and recoverable where the configured destination promises durability. It must never hide a failed recording operation behind a successful-looking result.
