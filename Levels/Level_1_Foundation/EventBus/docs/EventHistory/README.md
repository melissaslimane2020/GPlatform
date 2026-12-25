# EventHistory

## 1. Purpose

`EventHistory.hpp` defines the EventBus's bounded, in-memory diagnostic history. It retains recent snapshots of event-processing outcomes so developers and operational tools can inspect recent activity, identify failures, correlate events, and understand delivery results.

EventHistory is deliberately **ephemeral and diagnostic**. It is not the event transport, queue, durable event store, replay engine, metrics system, or compliance audit database. Its availability or failure must never determine whether an event can be published or delivered.

This document defines the intended production contract of the component. It describes the guarantees the design must provide; it is not a claim that every requirement is already implemented in the current source revision.

## 2. Ownership and architecture

EventHistory belongs to **Level 1 — Foundation**, within EventBus.

| Responsibility | Owning component |
|---|---|
| Recent in-process diagnostic records | `EventHistory` |
| Event identity, sequence, timestamps, trace and classification metadata | `EventContext` |
| Processing outcome vocabulary | `EventStatus` / `EventResult` |
| Dispatch, listener execution and lifecycle | EventBus |
| Durable append-only audit metadata | `EventAuditSink`, such as `EventAuditStore` |
| Durable payload storage and replay | EventJournal / Outbox / durable-delivery components |
| Authentication and authorization for privileged audit access | `EventAccessController` and host application |

EventHistory must not own subscriber registrations, queue state, retry scheduling, durable payloads, audit retention, or persistent storage.

### Diagnostic history is not audit

- **EventHistory:** volatile, bounded, process-local, newest-record-oriented diagnostics. Records may be evicted or lost on process exit.
- **EventAuditSink:** independent durable audit path. Persistence, access control, retention, cursoring, recovery, and deletion belong to the sink implementation.
- **EventJournal / Outbox:** durable event-processing facilities. They are not substitutes for diagnostic history or audit storage.

A history query is never proof of durable retention, complete delivery history, legal compliance, or replay availability.

## 3. Public data model

### 3.1 EventHistoryRecord

A record is a value snapshot of one explicitly defined EventBus processing outcome.

| Member | Contract |
|---|---|
| `context` | Snapshot of the associated `EventContext`, captured at a documented lifecycle point. |
| `status` | The exact `EventStatus` represented by this record. It must not be silently normalized. |
| `delivered` | Number of subscribers whose delivery completed successfully for this outcome. It is not a subscriber identity list. |
| `reason` | Bounded, human-readable diagnostic explanation. Never a payload, secret, credential, or unrestricted exception dump. |
| `redacted` | Indicates that classification policy removed or transformed one or more fields before the record became queryable. |

Records must have value ownership. Mutating or destroying the caller's input after append must not mutate retained history. The component must not retain serialized payload bytes, arbitrary application objects, callbacks, credentials, authentication tokens, or externally owned references.

### 3.2 EventHistoryFilter

A filter is a conjunction of optional exact-match predicates. An empty/unset field means that dimension is not constrained. The intended dimensions are event identity, event type, source, tenant, workspace, channel, trace ID, correlation ID, status, and sequence lower bound.

`afterSequence` is exclusive: a record matches only when its sequence is strictly greater than the supplied value. An unset/zero lower bound applies no sequence constraint.

The result limit must be bounded by a documented implementation maximum. A zero limit returns an empty result without scanning or materializing records. Callers must never be able to request unbounded result allocation.

## 4. Required behavioral guarantees

### 4.1 Bounded retention

- Capacity is fixed for the lifetime of a history instance and configured by EventBus through `EventBusConfig::historyCapacity`.
- Capacity is a record-count bound, not a byte-budget guarantee; every retained field therefore needs an explicit size bound.
- When full, append replaces the oldest record and retains the newest records.
- Zero capacity is a valid disabled mode for the standalone container. EventBus may impose a stricter configuration rule.
- Size and capacity reporting must remain consistent with the retained state.
- Eviction is expected behavior, not durable deletion or audit purging.
- Configuration must reject capacities that exceed a documented safe maximum before allocating storage.

The implementation must prevent integer overflow in index arithmetic and memory-size calculations.

### 4.2 Ordering and queries

- Query results are newest-first, in append order.
- This is local append ordering, not a global ordering across processes or distributed nodes.
- Sequence comparisons use the sequence supplied in EventContext. The implementation must not assume every producer supplies a non-zero or globally unique sequence.
- Filtering and limiting must be deterministic for a stable retained snapshot.
- Query must never observe a partially initialized record.
- The API must document its concurrent-query visibility guarantee. The preferred contract is snapshot-like: each query observes one internally consistent retained window.
- Query returns caller-owned values. No pointer, reference, iterator, span, or view into internal storage may escape the synchronization boundary.

### 4.3 Append and failure isolation

History recording is observational. It must not alter publication, queue admission, dispatch, or delivery outcomes.

- Allocation or diagnostic-recording failure must not turn a successful event delivery into a failed delivery.
- EventBus must define a safe recording-failure policy, preferably a non-throwing boundary plus an observable counter or diagnostic signal for dropped history records.
- Append must not perform I/O, call user code, wait for remote services, or invoke the audit sink while holding the history lock.
- All input must be bounded and sanitized before it becomes observable.
- A public `noexcept` guarantee is valid only if every reachable operation genuinely satisfies it; mutex acquisition and allocation behavior must be considered explicitly.

### 4.4 Thread safety

EventBus workers may append while diagnostic clients query.

- All mutable ring-buffer state must use one coherent synchronization strategy.
- Readers must never observe an inconsistent head/size pair or a partially written slot.
- No internal storage reference may escape the lock.
- Query returns independent value snapshots.
- Lock scope must be bounded. No I/O, user callback, or external blocking operation may run under the history lock.
- Prefer a simple, correct synchronization model over speculative lock-free complexity. Any more complex design requires workload measurements, a documented memory model, and equivalent correctness tests.

## 5. Classification, privacy and redaction

Privacy is a correctness requirement.

Redaction must be applied before a record becomes queryable and must be monotonic: a more restrictive classification can only remove information, never reveal additional information.

The policy must define a field-by-field treatment for **every** EventContext member, not merely a subset of strings:

- **Public:** explicitly public metadata may be retained subject to size limits.
- **Internal:** operational metadata may be retained for authorized internal diagnostics; payloads and secrets remain prohibited.
- **Confidential:** identifying, producer, tracing, correlation, causation, idempotency, and free-form diagnostic details must be removed or irreversibly transformed according to the platform policy.
- **Restricted:** tenant/workspace/project/partition/channel scope and all other restricted identifiers must also be removed or irreversibly transformed.

The policy must consider numeric identifiers and timestamps where they can reveal identity or enable correlation. The field matrix should be centralized and aligned with EventAuditSink redaction where the data models overlap.

Additional mandatory rules:

1. Never retain serialized payloads or payload excerpts.
2. Never retain credentials, authorization headers, access tokens, private keys, or secret configuration.
3. Bound free-form text and sanitize control characters before display.
4. A `redacted` flag is not a substitute for actually removing sensitive values.
5. Redacted values must never be restored by query, formatting, export, or serialization.
6. The in-memory history is not an authorization system. Privileged diagnostic access must be controlled by the host/application boundary.
7. Tests must assert that sensitive values are absent from returned records, not merely that the redaction flag is set.

## 6. Resource and performance model

| Operation | Target complexity |
|---|---|
| Append without eviction | O(1) amortized |
| Append with oldest-record replacement | O(1) |
| Size / capacity | O(1) |
| Query | O(N) bounded scan initially, where N is retained capacity |
| Query result storage | O(K), where K is the bounded number of matches |

A fixed-capacity circular store is the preferred initial design. Secondary indexes are optional and must be justified by representative measurements; they add memory and complicate eviction, redaction, and synchronization.

The component must document safe maxima for capacity, field lengths, diagnostic reason length, query result count, and a conservative retained-memory estimate. Benchmarks should measure append throughput, query latency, memory use, and lock contention under concurrent readers and writers. Benchmark numbers must identify their environment and workload rather than claim universal performance.

## 7. EventBus integration contract

EventBus owns the EventHistory lifetime and configures its capacity through `EventBusConfig::historyCapacity`.

The integration must:

1. Capture the EventContext snapshot associated with the outcome.
2. Record at a documented lifecycle point.
3. Keep history recording independent of the dispatch result and listener exception path.
4. Preserve the exact status and delivered count represented by that lifecycle point.
5. Apply classification redaction before the record becomes queryable.
6. Expose snapshots through a stable diagnostic API, never internal storage.
7. Keep durable audit emission on the separate EventAuditSink path.

The EventBus subsystem documentation must enumerate which outcomes are recorded, including the applicable accepted, rejected, queue-admission, delivery, listener-failure, cancellation, and durable-delivery outcomes. It must also define whether one event can produce multiple lifecycle records or one consolidated record. That decision must be consistent across synchronous, asynchronous, queued, distributed, and durable paths.

History is not the source of truth for EventBus metrics. Metrics provide aggregate counts; history provides a bounded set of contextual examples. Neither should be reconstructed from the other.

## 8. API and compatibility principles

- Keep public types in `GPlatform::Events`.
- Keep the header self-contained and its dependencies minimal.
- Prefer value semantics and explicit field meanings/defaults.
- Do not expose ring-buffer internals or implementation-only synchronization details.
- Do not add persistence methods to EventHistory; durable audit is a separate abstraction.
- Treat changes to public fields, enum meanings, ordering, or redaction behavior as API-contract changes.
- Preserve source compatibility where practical and document migrations for security- or correctness-driven behavior changes.
- EventHistory must not depend on rendering, UI, project, network, or unrelated storage subsystems.

## 9. Verification requirements

The EventBus suite must include dedicated EventHistory tests for:

| Area | Required cases |
|---|---|
| Construction | Default/custom/zero capacity and excessive-capacity rejection |
| Retention | Empty, partial, exactly full, one overflow, repeated wraparound |
| Ordering | Newest-first before and after repeated eviction |
| Filtering | Every predicate, combined predicates, no match, exclusive sequence boundary |
| Limits | Zero, one, default, maximum, and above-maximum request |
| Ownership | Mutating the input after append cannot mutate retained data |
| Bounds | Oversized strings, embedded NUL/control characters, arithmetic boundaries |
| Classification | Full Public/Internal/Confidential/Restricted field matrix, including numeric and trace metadata |
| Failure isolation | History recording failure does not change publish/delivery result |
| Concurrency | Multiple appenders/readers, stable snapshots, wraparound under contention |
| Integration | Every documented outcome recorded at the documented lifecycle point |
| Separation | No payload retention; durable audit remains owned by EventAuditSink |

Tests must be deterministic. Concurrency correctness must not be inferred from timing sleeps. Use supported sanitizer profiles, especially ThreadSanitizer where available.

## 10. Operational interpretation and non-goals

EventHistory is intentionally ephemeral. Operators must expect old records to be overwritten and all retained records to disappear when the process exits.

It does not provide durable audit evidence, guaranteed complete timelines, event replay, exactly-once delivery, payload archival, cross-process global ordering, privileged-access control, or unlimited export.

Applications requiring durable, access-controlled audit records must configure an EventAuditSink implementation and follow that sink's storage, authorization, backup, recovery, and retention contract.

## 11. Definition of done

EventHistory is production-ready only when:

- Its public contract and EventBus lifecycle integration are documented consistently.
- Retention is strictly bounded and ordering remains correct through arbitrary wraparound.
- Queries are bounded, deterministic, thread-safe, and return independent snapshots.
- Classification redaction covers every sensitive field, including numeric and correlation metadata.
- No event payload or secret can enter retained records.
- Diagnostic failures cannot change event publication or delivery outcomes.
- Unit, integration, concurrency, and supported sanitizer coverage is complete.
- EventHistory and EventAuditSink remain separate in ownership, persistence, authorization, and operational guarantees.
- The public API, tests, and EventBus subsystem README describe the same behavior.

## 12. Related source files

- `include/GPlatform/Events/EventHistory.hpp` — public record, filter, and history container.
- `include/GPlatform/Events/EventContext.hpp` — identity, sequence, trace, scope, timestamps, and classification.
- `include/GPlatform/Events/EventResult.hpp` — EventStatus vocabulary and delivery result.
- `include/GPlatform/Events/EventBusConfig.hpp` — history capacity and EventBus policy.
- `include/GPlatform/Events/EventSecurity.hpp` — audit record and EventAuditSink abstraction.
- `include/GPlatform/Events/EventAuditStore.hpp` — durable audit store, separate from EventHistory.
- `include/GPlatform/Events/detail/EventBusCore.hpp` — EventBus ownership and integration boundary.
- `tests/EventHistoryTests.cpp` — focused history behavior tests.
- `tests/EventAuditStoreTests.cpp` — durable audit and separation tests.
- `tests/CMakeLists.txt` — EventBus test registration.
- `README.md` — subsystem-wide EventBus architecture and operational guidance.
