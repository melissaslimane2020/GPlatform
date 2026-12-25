# EventOutbox.hpp — Durable Event Outbox Contract

> **Document type:** Normative public-API, durability, lifecycle, retention, and reliability specification  
> **Product:** GPlatform  
> **Level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Public header:** `include/GPlatform/Events/EventOutbox.hpp`  
> **Implementation boundary:** `src/EventOutbox.cpp`  
> **Primary test:** `tests/EventOutboxTests.cpp`  
> **Related retry coordinator:** `DistributedOutboxRetryWorker.hpp` / `src/DistributedOutboxRetryWorker.cpp`  
> **Namespace:** `GPlatform::Events`  
> **Language baseline:** C++20

This document specifies the contract that a production-grade `EventOutbox` must provide. It describes the intended behavior, invariants, and integration rules, rather than treating the current source as the definition of the product or claiming that every requirement is already satisfied. Implementations, tests, operational procedures, and callers must converge on this contract.

---

## 1. Product definition and architectural authority

`EventOutbox` is the durable local hand-off point between event production and a later delivery attempt. It records an event before the producer considers the event safely queued for asynchronous or distributed delivery. It retains that event and its retry state until the authoritative acknowledgement or a defined terminal-retention transition has been durably recorded.

The Outbox implements the persistence half of the transactional-outbox pattern. It reduces the failure window between accepting an event locally and attempting to send it to another process or peer. It does not, by itself, create a transaction spanning an application database and the Outbox. A producer that needs atomic business-state-plus-event publication must use a transaction integration that commits both records within one authoritative transaction boundary.

### 1.1 Responsibilities owned by EventOutbox

EventOutbox owns:

- durable append of accepted event envelopes;
- recovery of pending events and their persisted retry metadata;
- stable event identity within one Outbox journal;
- duplicate admission decisions for pending and recently acknowledged identities;
- durable acknowledgement and expiration transitions;
- bounded retention of acknowledged identities;
- journal compaction and maintenance-health reporting;
- consistent snapshots of pending records;
- serialization compatibility for Outbox-owned journal records.

### 1.2 Responsibilities explicitly outside EventOutbox

EventOutbox is not:

- an event broker, network transport, socket manager, or remote peer;
- a business database or a cross-database transaction coordinator;
- the authority that decides whether a remote consumer has processed an event;
- a consumer checkpoint store or a distributed consensus mechanism;
- a retry-policy calculator or background scheduler;
- a dead-letter store or a business-specific quarantine handler;
- an encryption-at-rest service, credential vault, or authorization policy engine;
- a guarantee of exactly-once external side effects.

The Outbox must not acquire application-specific dependencies from Levels 2–10. Its event payload remains opaque. Project, asset, scene, editor, rendering, and application behavior belong to their owning systems.

## 2. Core reliability model

The intended lifecycle is:

```text
Producer
   |
   | validate and append
   v
Durable Outbox journal
   |
   | recover / enumerate eligible records
   v
Retry coordinator
   |
   | invoke injected sender
   v
Transport / remote peer
   |
   | authoritative application acknowledgement
   v
Outbox acknowledgement append
   |
   v
Pending record removed; identity retained for deduplication
```

The append is the local acceptance boundary. A successful `Append` means the Outbox journal reports a committed durable record according to the underlying `EventJournal` contract. It does not mean the event has been sent, received, processed, or acknowledged remotely.

The acknowledgement is a separate durable transition. Until that transition is committed, the event remains eligible for recovery and may be delivered again. A crash after a remote side effect but before the local acknowledgement can therefore cause redelivery. Receivers must be idempotent or maintain their own durable deduplication state.

**Required delivery claim:** the Outbox supports durable at-least-once delivery when combined with a retry coordinator, an acknowledgement path, and an idempotent receiver. It must never advertise unconditional exactly-once delivery.

## 3. Public data model

### 3.1 OutboxEvent

`OutboxEvent` is the immutable logical event envelope plus Outbox-owned delivery metadata. Producers should finish constructing its event identity, routing context, timestamps, schema identity, classification, and payload before admission. Retry state is updated by the Outbox and its retry coordinator, not by arbitrary producers.

| Field | Contract |
|---|---|
| `id` | Required nonzero `EventId`; the primary identity used by this Outbox journal. |
| `type` | Required stable event type name. It must not be empty. |
| `source` | Logical producer or originating component. |
| `producerId` | Stable producer identity where the deployment defines one. |
| `tenantId`, `workspaceId`, `projectId` | Scope metadata used by authorized routing and receiver logic. |
| `channel` | Logical event channel or stream name. |
| `partitionKey` | Stable partitioning key when the destination requires scoped ordering. |
| `idempotencyKey` | Application-level idempotency metadata. It is persisted and forwarded, but it is not a substitute for the Outbox's `EventId` identity check. |
| `traceIdHex`, `spanId`, `parentSpanId`, `traceFlags` | Distributed-tracing context. These values are diagnostic metadata, not identity or ordering keys. |
| `destinationPeer`, `destinationTopic` | Destination metadata for distributed delivery. The Outbox stores these values; transport policy remains elsewhere. |
| `schemaVersion` | Nonzero event-schema version. |
| `correlationId`, `causationId` | Application correlation and causality metadata. They are not journal sequence numbers. |
| `sequence` | Producer/stream sequence metadata where the event contract defines one. It is not interchangeable with `EventId` or the journal's physical record sequence. |
| `createdAtUnixMs`, `publishedAtUnixMs` | Event creation and publication timestamps in Unix milliseconds. Zero may represent an unspecified timestamp; negative values are invalid. |
| `priority` | Event priority within the EventBus-defined range 0–4. |
| `classification` | Data-classification value within the EventBus-defined range 0–3. |
| `expiresAtUnixMs` | Optional expiration instant in Unix milliseconds; zero means no Outbox expiry. |
| `payload` | Opaque event bytes. The Outbox must preserve the exact byte sequence and must not interpret or mutate it. |
| `retryAttempts` | Number of persisted delivery attempts. Managed by retry-state transitions. |
| `lastAttemptAtUnixMs` | Time of the most recently recorded attempt. |
| `ackDeadlineUnixMs` | Deadline associated with the current attempt's acknowledgement window. |
| `nextAttemptAtUnixMs` | Earliest timestamp at which another attempt may be considered eligible. |
| `lastError` | Bounded, non-secret diagnostic detail for the latest retry failure or administrative reset. |

All timestamp fields use Unix milliseconds, not local time, a monotonic clock, or a serialized `steady_clock` value. A retry worker may use a monotonic clock for in-process deadlines, but persisted scheduling timestamps must use a documented wall-clock representation and must validate arithmetic against signed overflow.

### 3.2 OutboxMaintenanceMetrics

`OutboxMaintenanceMetrics` is a point-in-time maintenance snapshot:

- `journalBytes`: physical bytes currently reported by the underlying journal;
- `acknowledgementsSinceCompaction`: acknowledged/expired transitions accumulated since the last successful compaction;
- `compactions`: successful compactions observed by this Outbox instance;
- `retainedEventIdentities`: number of identities currently retained by the Outbox, including pending IDs and acknowledgement/expiry tombstones.

These are storage/maintenance metrics, not process RSS, delivery throughput, network health, or a measure of remote consumer progress.

## 4. Public API contract

The public header must remain a declaration boundary. It must be independently includable by a C++20 translation unit, expose no implementation-only serialization helpers, and avoid leaking journal internals or mutable container references.

| API | Required behavior |
|---|---|
| `EventOutbox(path)` | Own the journal at the supplied path, acquire exclusive journal ownership, recover and validate the complete Outbox state, and fail construction if recovery cannot establish a valid state. |
| `Append(event, inserted)` | Validate and durably append a new event. Set `inserted` to false before work; set it true only when a new record is committed. An identical already-pending event is an idempotent success with `inserted == false`; a conflicting reuse of the ID is rejected. |
| `Acknowledge(id)` | Durably record acknowledgement before removing a pending event from the in-memory pending set. Repeating an acknowledgement for a retained known identity is idempotent. An unknown or invalid identity is rejected. |
| `Expire(nowUnixMs)` | Durably transition all pending events whose nonzero expiry is at or before the supplied time into expired/tombstoned identities. Return the number successfully removed; partial progress must never be reported as complete. |
| `CompactRetention(error)` | Force a retention-aware journal rewrite. Return true only when the replacement is committed according to the journal's durability contract; clear the error on success and provide a useful bounded diagnostic on failure. |
| `RetentionCompactionHealthy()` | Report the health of Outbox retention compaction. This is not a complete health report for the transport, sender, remote peer, or every journal operation. |
| `MaintenanceMetrics()` | Return a consistent value snapshot without exposing internal containers. |
| `RecordAttempt(id, now, ackDeadline, nextAttempt)` | Persist the next attempt transition before the sender is invoked. Enforce valid nonnegative timestamps, `ackDeadline >= now`, `nextAttempt >= ackDeadline`, and attempt-counter overflow protection. |
| `ScheduleRetry(id, nextAttempt, lastError)` | Persist a retry schedule and bounded diagnostic for an existing pending event. A scheduled retry must not erase the accumulated attempt count. |
| `ResetRetry(id, now, reason)` | Perform an explicit administrative retry reset: clear the attempt count and current attempt/ack deadline, set the next eligible time, and persist the supplied reason. |
| `Pending()` | Return value copies of currently pending, non-expired events. Never expose references into internal maps or journal buffers. |
| `Replay(visitor)` | Visit a stable pending snapshot in deterministic order; stop and return false if the visitor is empty or rejects an item. Do not hold the Outbox mutex while invoking application callbacks. |
| `Size()` | Return the current logical pending count, excluding expired records. |

The exact API names and signatures are defined by `EventOutbox.hpp`; this table defines their semantic contract and does not authorize callers to depend on private implementation details.

### 4.1 Boolean results and durability honesty

The Outbox's boolean convenience methods must not claim success before the underlying durable transition is committed. A false result must be treated as a failed operation, not automatically as proof that no bytes reached storage.

The underlying `EventJournal` distinguishes `Committed`, `NotCommitted`, and `DurabilityUncertain`. Because the current Outbox convenience API exposes boolean results rather than the full journal status, callers must not blindly create a second logical event with a new ID after an uncertain append outcome. The safe recovery procedure is to stop using the affected instance, reopen the journal through the owning lifecycle, replay it, and reconcile by the original event identity.

A committed ACK remains committed even if a later opportunistic compaction fails. In that case the acknowledgement operation remains successful, while `RetentionCompactionHealthy()` reports the maintenance failure. Maintenance failure must not retroactively turn a committed state transition into a failed acknowledgement.

## 5. Admission, identity, and idempotency

### 5.1 Identity scope

The primary duplicate key is `EventId`, scoped to one Outbox journal. It is not a global uniqueness service. Two independent Outbox journals may contain the same numeric ID without sharing a deduplication domain.

The `idempotencyKey` field is business/application metadata. It must be preserved across persistence and delivery, but the Outbox's current identity ledger is based on `EventId`. Applications that require deduplication by a business key must enforce that policy in the producer transaction or receiver's durable idempotency store.

### 5.2 Duplicate admission rules

1. A new valid ID may be admitted if all validation, quota, and durable-append requirements pass.
2. Re-appending the same ID with the same immutable event content while it is pending is an idempotent success and must not create a second logical pending event.
3. Reusing a pending ID with different event content is a conflict and must be rejected.
4. An acknowledged or expired ID remains reserved during the configured idempotency-retention window.
5. An ID whose tombstone has become eligible for removal may be reused only after a successful durable retention compaction has removed the old identity.
6. The Outbox must never evict an unexpired identity merely to admit a new event.

The retention window is measured from the durable acknowledgement or expiry timestamp. The configured contract is seven days (`IdempotencyRetentionMs`). The retained-identity ceiling is one million (`MaxRetainedEventIdentities`). If the ceiling is reached and no eligible tombstones can be safely reclaimed, admission must fail with backpressure rather than weakening duplicate protection.

### 5.3 Admission validation and resource ceilings

Admission must reject, before durable state mutation:

- a zero/invalid EventId;
- an empty event type;
- a zero schema version;
- negative persisted timestamps;
- priority or classification values outside their defined ranges;
- a payload larger than the configured per-record ceiling;
- metadata strings larger than their documented encoding limit;
- a serialized record that exceeds the underlying journal record limit;
- an event that conflicts with a pending or retained identity;
- a new identity that would exceed the retained-identity quota.

The EventJournal currently defines a maximum journal file size of 8 GiB and a maximum record payload of 64 MiB. The Outbox event encoding adds metadata around the event payload, so the maximum accepted event payload is necessarily lower than the raw journal record ceiling by the encoded metadata overhead. The Outbox must enforce the effective serialized-record bound, not merely the payload vector length.

Quota rejection must not append a partial record, mutate the pending index, discard a protected tombstone, or silently truncate event content.

## 6. Persistence model and recovery

EventOutbox stores typed records in an `EventJournal`. The Outbox owns the meaning of its record kinds and payload encoding; EventJournal owns the physical journal envelope, record sequence, checksums, process lock, append durability, replay validation, and atomic rewrite.

### 6.1 Logical record kinds

The Outbox journal uses distinct record kinds for:

- `OutboxPut`: the immutable event envelope;
- `OutboxRetry`: the latest persisted attempt/retry state;
- `OutboxRetryReset`: an explicit reset of retry state;
- `OutboxAck`: acknowledgement or expiry transition;
- `OutboxTombstone`: retained identity after ACK/expiry or during a compacted snapshot.

Record payloads are versioned and length-bounded. Decoding must validate the complete payload, including exact consumption of all bytes. Unknown record kinds, unsupported format versions, invalid lengths, malformed timestamps, impossible retry transitions, duplicate conflicting identities, and invalid state transitions must fail recovery closed.

### 6.2 Recovery invariants

Recovery must rebuild the same logical pending set and retry state that existed after the last committed journal transition. It must:

- replay records in journal sequence order;
- validate every event and retry record before applying it;
- reject retry metadata for an event that is not pending;
- reject an ACK for an event that is not pending unless the format explicitly defines an idempotent tombstone representation;
- preserve the event's immutable fields while applying retry-only updates;
- reject identity reuse while a tombstone is protected;
- preserve legacy-format compatibility only through explicit version-aware decoders;
- never silently skip a malformed complete record;
- never infer remote delivery from a local transport write;
- never synthesize an acknowledgement merely because a process restarted.

A legacy record without a trustworthy ACK timestamp must be migrated conservatively. The migration timestamp must be persisted before the legacy tombstone can become eligible for expiry. This prevents an upgrade from accidentally shortening the duplicate-protection window.

### 6.3 Process ownership

The underlying EventJournal holds an exclusive operating-system lock on the journal path for the lifetime of the journal instance. Only one live Outbox owner may mutate or recover a given journal at a time. A second owner must fail explicitly rather than racing the first owner or maintaining a divergent in-memory index.

The lock file is an ownership mechanism, not an event record and not a substitute for filesystem permissions. The host must protect the journal directory against unauthorized reads, writes, replacement, and deletion.

## 7. Retry state and delivery coordination

EventOutbox persists retry state; it does not decide when to run a worker or calculate a retry policy. `EventRetryPolicy` owns retry-budget and delay calculation. `DistributedOutboxRetryWorker` owns polling, sender invocation, cancellation/deadlines, and worker lifecycle.

### 7.1 Attempt transition

A retry coordinator must durably call `RecordAttempt` before invoking the sender. The record must include the attempt number, attempt timestamp, acknowledgement deadline, and next eligible retry time. If the attempt transition cannot be committed, the sender must not be invoked as though the attempt were safely recorded.

### 7.2 Failure transition

On a failed, cancelled, timed-out, or uncertain send, the coordinator must persist a retry schedule and a bounded diagnostic. It must not remove the event. Error text must not contain credentials, authentication proofs, encryption keys, or unrestricted payload fragments.

### 7.3 Successful transport write is not an ACK

A sender returning true means only what that sender's contract explicitly guarantees. In the standard distributed sender path, successful return indicates that the protected frame was accepted by the configured transport. It does not prove that the remote application durably processed the event.

The authoritative remote ACK handler must validate the acknowledgement against the expected peer, topic, event identity, and stream/sequence contract, then call `Acknowledge`. The retry worker must not acknowledge an event merely because its sender callback returned true.

### 7.4 Exhausted retry budget

When the retry budget is exhausted, a terminal handler may transfer the event to the authoritative dead-letter/quarantine owner. The transfer must be durable and auditable before the Outbox event is acknowledged. If quarantine fails, the event must remain recoverable in the Outbox and must not be silently discarded.

### 7.5 At-least-once consequences

The following cases can legitimately produce duplicate delivery:

- the remote side effect succeeds but the ACK is lost;
- the process stops after the send but before the ACK append;
- the sender times out after the remote side has accepted the frame;
- the local journal reports an uncertain outcome and recovery later finds the record committed.

Consumers must use stable event identity and an atomic receiver-side deduplication/side-effect boundary where duplicate side effects are unacceptable.

## 8. Expiration and retention

Expiration and idempotency retention are separate concepts:

- **Event expiry** controls how long an unacknowledged event remains eligible for delivery.
- **Identity retention** controls how long the Outbox remembers an ACKed/expired EventId to prevent accidental reuse.

A zero `expiresAtUnixMs` means the event has no Outbox expiry. A nonzero expiry is reached when `expiresAtUnixMs <= nowUnixMs`.

When an event expires, the Outbox must durably append the expiry transition before removing it from the pending set. Expiration is not proof that the remote peer cancelled work already received. It is a local policy transition and must be visible in diagnostics/metrics.

Acknowledged and expired identities are retained for seven days. A successful compaction may remove tombstones only after that window. If compaction fails, protected identities remain protected and new admissions must respect the retained-identity ceiling.

### 8.1 Compaction policy

Compaction is a storage-maintenance operation, not part of every ACK. The intended automatic batching policy is:

- consider normal batch compaction after at least 128 ACK/expiry transitions;
- require at least 4 MiB of journal bytes before normal threshold-driven compaction;
- compact earlier when expired tombstones must be reclaimed to preserve the retention contract or to make bounded admission possible;
- allow the host to request explicit `CompactRetention` during a controlled maintenance window;
- never discard pending, unexpired events or still-protected tombstones;
- preserve retry metadata for each retained pending event;
- replace the journal atomically through EventJournal's rewrite contract.

A successful compaction must remove expired payload bytes from the active journal while preserving live payloads and protected identity tombstones. A failed compaction must leave the previous committed journal usable or report an explicit unhealthy/uncertain state; it must never report a successful retention deletion that was not durably published.

### 8.2 Maintenance scheduling

The Outbox must not create hidden maintenance threads. The host's lifecycle/maintenance service should decide when to invoke explicit compaction, monitor `MaintenanceMetrics`, and surface `RetentionCompactionHealthy` failures. Maintenance must not run concurrently through multiple owners of the same journal.

## 9. Concurrency, callbacks, and lifecycle

- Public state transitions must be serialized so the journal and in-memory indexes cannot disagree after a committed operation.
- The Outbox must not expose mutable references to its maps or event payload storage.
- `Pending` and `Replay` must return or operate on value snapshots.
- User-provided replay callbacks must run without the Outbox mutex held, preventing callback re-entry from deadlocking the Outbox.
- The Outbox must not perform network I/O, call application business handlers, or invoke arbitrary user callbacks while holding its internal state lock.
- A caller must keep the Outbox alive until all retry workers and acknowledgement handlers have stopped using it.
- Shutdown must stop retry workers before destroying the Outbox and its journal lock.
- Reopen/recovery must happen only after the previous owner has released the journal lock.

A read API that enforces time-based expiry is logically a state-transition boundary even if its C++ signature is `const`. Such behavior must be documented and tested. Hosts should prefer an explicit maintenance cadence where deterministic scheduling and observability are required.

## 10. Security, privacy, and data handling

The Outbox persists the complete event payload required for later delivery. It is therefore a sensitive durable data store, not a harmless queue.

Required controls:

1. Restrict journal and lock-file access to the service identity that owns the Outbox.
2. Do not store authentication proofs, private keys, bearer tokens, or credentials in event metadata or payloads.
3. Treat payloads, metadata strings, and recovered bytes as untrusted input.
4. Validate every encoded length before allocation and every enum/range before use.
5. Apply event classification and destination authorization before admitting data to the Outbox.
6. Do not assume that a classification field encrypts or redacts the payload.
7. Use platform-managed encryption-at-rest or an explicitly governed encrypted payload store when policy requires it; EventOutbox itself does not provide encryption-at-rest.
8. Bound diagnostic strings and redact secrets before persistence or logging.
9. Treat backups and copied journals as containing the same sensitivity as the original event payloads.
10. Apply retention and secure-storage policy to backups as well as the active journal.

Compaction can remove expired/acknowledged payload bytes from the active journal, but it does not securely erase copies in backups, snapshots, filesystem journals, storage-device remanence, or external replicas.

## 11. Diagnostics and operational observability

The host should expose at least:

- pending event count;
- retained identity count and configured identity ceiling;
- journal bytes and configured file/record limits;
- ACK/expiry count since compaction;
- successful compaction count;
- compaction health and last failure detail;
- oldest pending event age, where the timestamp is trustworthy;
- retry attempts and next eligible retry time;
- expired event count;
- storage append/recovery failures;
- sender/transport failures from the retry worker as separate metrics.

Outbox storage health and transport health must remain separate. A healthy journal does not mean the network is healthy, and a healthy transport does not mean the ACK was durably committed.

Metrics must not expose payload contents, credentials, proofs, or unrestricted tenant data. Diagnostic identifiers should be scoped and access-controlled.

## 12. Serialization and compatibility

The Outbox owns its event and retry record formats. Every format must define:

- an explicit magic/version discriminator;
- fixed integer widths and byte order;
- exact field ordering;
- bounded string and payload lengths;
- signed timestamp validation before conversion;
- strict trailing-byte rejection;
- compatibility rules for each previously released version;
- deterministic encoding for equivalent logical records.

Readers must remain backward-compatible only with formats that have a documented decoder and safe default for each field introduced later. Writers should emit the current canonical version. A format upgrade must not silently reinterpret old bytes or weaken duplicate retention.

A future format migration must be tested against real legacy fixtures, including restart after migration, interrupted compaction, and repeated open/close cycles.

## 13. Integration examples

### 13.1 Append before reporting durable acceptance

```cpp
#include <GPlatform/Events/EventOutbox.hpp>

using namespace GPlatform::Events;

EventOutbox outbox(journalPath);

OutboxEvent event;
event.id = NextEventId();
event.type = "asset.imported";
event.source = "asset-import-pipeline";
event.schemaVersion = 1;
event.projectId = projectId;
event.createdAtUnixMs = nowUnixMs;
event.payload = serializedPayload;

bool inserted = false;
if (!outbox.Append(std::move(event), &inserted)) {
    // Do not report durable Outbox acceptance.
    // Reconcile by the original EventId if the storage outcome is uncertain.
    return PublishResult::PersistenceFailure;
}

// inserted == false means the identical event was already pending.
return PublishResult::Stored;
```

The producer must not tell its caller that the event is durably queued before the append succeeds. If business state and event creation must be atomic, the producer must use a transaction boundary that includes both writes; a separate Outbox append after a database commit is not a distributed transaction.

### 13.2 Explicit maintenance

```cpp
std::string error;
if (!outbox.CompactRetention(error)) {
    // Raise a storage-maintenance alert and preserve the existing journal.
    ReportOutboxMaintenanceFailure(error);
}

const auto metrics = outbox.MaintenanceMetrics();
if (!outbox.RetentionCompactionHealthy()) {
    ReportOutboxRetentionHealth(metrics);
}
```

### 13.3 Acknowledge only after authoritative remote confirmation

```cpp
// This function is called only after the ACK has been authenticated,
// correlated with the expected peer/topic, and validated against the
// event's identity and stream sequence.
bool OnValidatedRemoteAck(EventOutbox& outbox, EventId id) {
    return outbox.Acknowledge(id);
}
```

A successful socket write or frame enqueue is not a substitute for this validated acknowledgement.

## 14. Failure matrix

| Failure point | Required state/result |
|---|---|
| Invalid event or quota exceeded | Reject before journal mutation; pending state remains unchanged. |
| Append known not committed | Return failure; no pending event is published in memory. |
| Append durability uncertain | Stop using the affected instance and reconcile by replay; do not create a new logical identity as a blind retry. |
| Process exits after committed append | Recovery restores the event as pending unless a later committed transition exists. |
| Sender fails or times out | Preserve event; persist retry state when possible. |
| Remote side effect succeeds but ACK is lost | Event may be delivered again; receiver deduplication is required. |
| ACK append fails | Keep event pending; do not claim acknowledged state. |
| ACK commits, compaction fails | ACK remains successful; report maintenance unhealthy and retry compaction later. |
| Event expires | Persist expiry before removing pending state; retain identity tombstone. |
| Identity quota reached with no reclaimable tombstones | Reject new identity; never evict protected tombstones. |
| Corrupt complete record or invalid transition during recovery | Fail closed; do not silently skip or partially trust the Outbox state. |
| Terminal quarantine fails | Keep event recoverable; do not ACK/remove it. |

## 15. Required verification strategy

The EventOutbox test suite must prove behavior, not merely exercise happy-path calls. Tests must use isolated temporary journal paths and clean up journal and lock artifacts without deleting a journal still owned by a live Outbox instance.

### 15.1 API and admission tests

- valid append and pending snapshot;
- invalid/zero EventId, empty type, zero schema version;
- invalid priority/classification and negative timestamps;
- payload, string, and serialized-record boundary checks;
- identical duplicate append with `inserted == false`;
- conflicting duplicate ID rejection;
- retained identity rejection and expiry-window reuse rules;
- retained-identity quota backpressure without tombstone eviction.

### 15.2 Persistence and recovery tests

- append, close, reopen, and exact metadata/payload recovery;
- retry metadata persistence across restart;
- ACK persistence and repeated ACK idempotency;
- replay of every supported legacy format;
- migration of legacy ACK/tombstone records without timestamps;
- malformed magic/version/length/trailing bytes;
- corrupt event and retry timestamps;
- retry record for unknown event;
- impossible retry transition and counter overflow;
- journal checksum corruption and invalid sequence rejection;
- interrupted tail recovery and recovery backup validation through EventJournal tests.

### 15.3 Retention and compaction tests

- explicit expiry before, at, and after the expiry timestamp;
- expired payload removal from the compacted active journal;
- live payload and retry state preservation;
- seven-day identity protection across restart;
- tombstone reclamation only after successful durable compaction;
- automatic compaction threshold at 128 ACK/expiry operations and 4 MiB;
- no eager compaction on every ACK;
- startup replay without unnecessary full snapshot rewrite;
- compaction failure health reporting and successful later recovery;
- retained-identity ceiling behavior when no tombstone is reclaimable.

### 15.4 Concurrency and lifecycle tests

- simultaneous append/ACK/snapshot operations;
- concurrent duplicate admission for the same EventId;
- exactly one successful insertion for a shared identity;
- callback re-entry into Outbox APIs without deadlock;
- second process/instance ownership rejection;
- retry worker stop before Outbox destruction;
- no callback or network operation while the Outbox mutex is held.

### 15.5 Distributed reliability tests

- send success without application ACK leaves the event pending;
- validated ACK removes the event durably;
- timeout after remote acceptance can cause redelivery;
- receiver deduplication by stable EventId;
- exhausted retry budget and durable quarantine;
- quarantine failure preserves the Outbox record;
- restart during a pending retry restores attempt metadata and eligibility.

The existing primary test executable is `EventOutboxTests`, registered by `tests/CMakeLists.txt` when `GPLATFORM_EVENTS_BUILD_TESTS` is enabled. Distributed retry behavior is covered separately by `DistributedOutboxRetryWorkerTests`, `DistributedOutboxSenderTests`, and the distributed reliability/integration tests. Benchmarks are performance evidence only; they do not replace correctness, crash-recovery, or fault-injection tests.

## 16. Build and verification entry points

The EventBus module is built as `GPlatformLevel1EventBus` and exported through the aliases `GPlatform::Level1::EventBus`, `GPlatformEvents`, and `GPlatform::Events`. It requires C++20, Threads, and OpenSSL 3 Crypto at the module boundary.

A focused test configuration can enable the EventBus tests through:

```sh
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --target EventOutboxTests
ctest --test-dir build --output-on-failure -R GPlatform.Events.EventOutboxTests
```

The exact generator, compiler, dependency preset, and build directory must follow the repository's supported build instructions. Do not infer successful verification from the existence of the target or from a benchmark result.

## 17. Ownership and dependency map

| Component | Owns | Must not take over |
|---|---|---|
| `EventId` / `NextEventId` | Event identity value and default local allocation | Journal durability or distributed global uniqueness |
| `EventOutbox` | Durable pending records, retry metadata, ACK/expiry tombstones, retention | Network delivery, remote processing, business transactions |
| `EventJournal` | Physical journal format, sequence, checksum, process lock, append/rewrite durability | Event schema, retry semantics, ACK meaning |
| `EventRetryPolicy` | Retry budget, delay, multiplier, jitter | Persistence or worker lifecycle |
| `DistributedOutboxRetryWorker` | Scheduling, sender invocation, cancellation, retry orchestration | Remote ACK authority or event storage |
| `Distributed::SendOutboxEvent` | Envelope/frame encoding and configured transport send | Durable local acknowledgement |
| `EventDeadLetterStore` | Durable terminal quarantine and redrive audit | Ordinary pending delivery |
| Receiver/peer-state owner | Remote deduplication and committed processing sequence | Local Outbox journal ownership |
| Host lifecycle/maintenance service | Worker startup/shutdown, compaction cadence, alerts, backup policy | Event identity or payload semantics |

## 18. Non-negotiable design invariants

A conforming EventOutbox must preserve all of the following:

1. A successful append is a durable local acceptance boundary, never a remote-delivery claim.
2. EventId is stable across every retry and is not regenerated for a retry.
3. Pending duplicate identity is idempotent only when immutable event content matches.
4. Conflicting ID reuse is rejected.
5. ACK and expiry are durable transitions that precede in-memory removal.
6. ACK loss can cause redelivery; receiver-side idempotency is mandatory for duplicate-safe effects.
7. Protected tombstones are never evicted to relieve quota pressure.
8. Retention deletion occurs only through successful durable compaction.
9. Retry metadata survives restart and is validated as strictly as the original event record.
10. Unknown or malformed complete journal records fail closed.
11. The Outbox never owns transport, application business logic, or remote ACK validation.
12. User callbacks and network operations never run while the Outbox state mutex is held.
13. Payload confidentiality is enforced by storage/host controls, not by the classification byte alone.
14. Maintenance health, storage health, transport health, and remote-consumer health remain distinct signals.
15. No API, test, benchmark, or document may claim exactly-once external side effects without a proven atomic transaction spanning the receiver's deduplication and business effect.

---

## 19. Related contracts and implementation files

- [EventJournal.hpp](EventJournal.hpp.md) — physical append log, recovery, process ownership, and atomic rewrite.
- [EventId.hpp](EventId.hpp.md) — identity semantics and allocation scope.
- [DistributedOutboxRetryWorker.hpp](DistributedOutboxRetryWorker.hpp.md) — retry scheduling, sender lifecycle, and at-least-once delivery.
- [EventRetryPolicy.hpp](EventRetryPolicy.hpp) — retry budget and delay calculation.
- [EventDeadLetterStore.hpp](EventDeadLetterStore.hpp.md) — durable terminal quarantine and redrive.
- [EventBus system specification](../../README.md) — EventBus-wide delivery, routing, security, and lifecycle contracts.
- [Outbox implementation](../../src/EventOutbox.cpp) — implementation boundary.
- [Outbox tests](../../tests/EventOutboxTests.cpp) — primary persistence/retention regression suite.
- [Outbox ACK benchmark](../../benchmarks/EventOutboxAckBenchmarks.cpp) — append/ACK/compaction performance scenario.
- [Outbox retry benchmark](../../benchmarks/EventOutboxRetryBenchmarks.cpp) — retry worker performance scenario.

The normative requirements in this document take precedence over incidental implementation details. Any intentional deviation must be reflected in the public API contract, tests, and system-level EventBus documentation before consumers rely on it.
