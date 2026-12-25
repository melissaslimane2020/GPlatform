# EventOutbox.cpp — Durable Outbox Persistence, Recovery, and Retention Contract

> **Document type:** Normative implementation contract and engineering specification  
> **Product:** GPlatform  
> **Level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Implementation:** `src/EventOutbox.cpp`  
> **Public API:** `include/GPlatform/Events/EventOutbox.hpp`  
> **Public API contract:** `include/GPlatform/Events/EventOutbox.hpp.md`  
> **Primary verification:** `tests/EventOutboxTests.cpp`  
> **Storage primitive:** `EventJournal.hpp` / `src/EventJournal.cpp`  
> **Delivery coordinator:** `DistributedOutboxRetryWorker.hpp` / `src/DistributedOutboxRetryWorker.cpp`  
> **Namespace:** `GPlatform::Events`  
> **Language baseline:** C++20

This document defines what the implementation **must guarantee**. It is not a line-by-line description of incidental implementation details, and it must not be used to imply that every requirement is already implemented or verified. The public header and this contract define the intended behavior; implementation, tests, callers, and operations must remain aligned with them.

---

## 1. Mission and architectural position

`EventOutbox.cpp` implements the durable state machine behind `EventOutbox`. Its job is to preserve the hand-off between local event acceptance and later delivery so that process termination, transport failure, retry-worker restart, or machine restart does not silently discard an accepted event.

The Outbox is the **local durability boundary**, not the remote-delivery authority:

1. A producer submits a complete event envelope.
2. The Outbox validates identity and bounded fields.
3. The Outbox appends the event to its journal.
4. Only after a committed append may the producer report durable local acceptance.
5. A delivery coordinator later enumerates eligible events and invokes an injected sender.
6. A transport write is not a remote application acknowledgement.
7. Only a validated authoritative acknowledgement, or an explicitly defined terminal retention transition, may remove the pending event.
8. The event identity remains protected by a durable tombstone for the configured idempotency-retention window.

The implementation must support **at-least-once delivery when composed with a retry coordinator and acknowledgement protocol**. It must never claim unconditional exactly-once external side effects. A crash after a remote side effect but before the local ACK is durably recorded can cause redelivery; receivers must therefore be idempotent or maintain durable deduplication state.

### 1.1 Owned responsibilities

This implementation owns:

- serialization and deserialization of Outbox event records;
- compatibility with supported historical Outbox record formats;
- replay of Outbox journal records into the pending-event and identity indexes;
- validation and durable admission of new events;
- duplicate and conflicting-identity decisions;
- persistence of retry metadata transitions;
- durable ACK and expiration tombstones;
- bounded identity retention and safe identity reuse;
- construction and durable replacement of compacted journal snapshots;
- maintenance-health state and maintenance metrics;
- synchronized access to its in-memory state.

### 1.2 Explicit non-responsibilities

It must not own:

- network connections, transport framing, peer discovery, or remote authentication;
- retry delay calculation, exponential backoff, jitter, or worker scheduling;
- application business transactions or cross-database atomicity;
- consumer checkpoints, distributed consensus, or remote processing truth;
- dead-letter policy or application-specific quarantine semantics;
- event payload interpretation, schema migration, or domain validation;
- encryption-key management, authorization, or application-level redaction;
- project, asset, scene, editor, renderer, or other Level 2–10 behavior.

The payload is opaque bytes. Domain-specific interpretation belongs to the serializer and the owning application subsystem.

---

## 2. Dependencies and collaboration boundaries

| Dependency / collaborator | Contract with EventOutbox |
|---|---|
| `EventOutbox.hpp` | Sole public declaration surface for event data, metrics, constants, and operations. |
| `EventJournal` | Supplies process-exclusive ownership, checksummed append-only records, replay, durable append status, atomic rewrite, and storage metrics. |
| `EventId` | Supplies the nonzero event identity. The Outbox does not generate or globally coordinate identities. |
| `DistributedOutboxRetryWorker` | Reads pending events, persists attempt/retry transitions, invokes the injected sender, and requests ACK only after the protocol says it is authoritative. |
| Distributed sender / receiver | Owns transport and remote acknowledgement validation. A successful send alone must not ACK the Outbox. |
| Dead-letter subsystem | Owns durable quarantine. The Outbox event may be ACKed only after the caller has completed the required terminal hand-off. |
| EventBus / producer | Owns authorization, event construction, schema/routing decisions, and any transaction that must atomically couple business state to event publication. |

The Outbox must depend only on Level 1/Foundation facilities. It must not introduce upward dependencies on application layers.

---

## 3. State model and invariants

For each nonzero `EventId`, the Outbox must represent exactly one of these logical states:

| State | Meaning | Permitted next transitions |
|---|---|---|
| Absent | No pending record and no retained identity. | Durable append may admit a new event. |
| Pending | Event payload and immutable envelope are retained. | Retry metadata update, ACK, expiry, or compaction snapshot. |
| Retained identity | Event is no longer pending, but a timestamped tombstone protects against replay. | Remain retained or be pruned after retention expires through a successful compaction. |

The following invariants are mandatory:

1. **Durability before visibility:** no event becomes visible in the in-memory pending set before its `OutboxPut` append is committed.
2. **Journal before memory:** every durable state transition is appended before the corresponding in-memory state is changed.
3. **No silent identity replacement:** one identity cannot be rebound to a different event while it is pending or protected by a tombstone.
4. **Immutable event identity:** retry metadata is mutable delivery state, not part of the event's immutable identity comparison.
5. **ACK is terminal for pending delivery:** a committed ACK removes the event from pending state and records a retained identity.
6. **No false ACK:** a transport acceptance, timeout, callback return that is not an authoritative ACK, or retry exhaustion alone cannot erase the event.
7. **No premature tombstone eviction:** a protected identity cannot be pruned before the full retention interval has elapsed.
8. **Compaction is all-or-nothing:** failed rewrite must not publish a partially updated in-memory snapshot or discard the prior journal.
9. **Fail closed on malformed state:** invalid record structure, impossible transitions, overflow, or unsupported record types must fail recovery rather than inventing state.
10. **Bounded resource use:** event payloads, strings, retained identities, and journal records must remain within explicit ceilings.
11. **Consistent snapshots:** readers must never observe a partially applied transition.
12. **Honest maintenance health:** an ACK may remain committed even when optional compaction fails; the maintenance failure must remain observable.

---

## 4. Event envelope and immutable identity

The persisted `OutboxEvent` envelope carries:

- nonzero `id` and nonempty stable `type`;
- source and producer identity;
- tenant, workspace, and project scope;
- channel, partition key, idempotency key, and destination peer/topic;
- schema version, correlation ID, causation ID, and producer sequence;
- creation/publication timestamps;
- trace ID, span ID, parent span ID, and trace flags;
- priority and data classification;
- optional expiration timestamp;
- opaque payload bytes.

The event envelope is immutable after admission. Retry state is stored separately and consists of:

- `retryAttempts`;
- `lastAttemptAtUnixMs`;
- `ackDeadlineUnixMs`;
- `nextAttemptAtUnixMs`;
- `lastError`.

The immutable duplicate comparison must cover all event-envelope fields, including the payload byte-for-byte. It must not include retry-state fields. Consequently:

- appending the same event again while it is pending is an idempotent no-op;
- the optional `inserted` output is `false` for that no-op;
- appending the same ID with any different immutable field is rejected;
- retry metadata changes do not make a repeated producer append appear to be a different event.

The Outbox ID is scoped to one journal. It is not a globally unique identity registry across all files, processes, tenants, or installations. `idempotencyKey` is preserved metadata and does not replace the Outbox's `EventId` duplicate check.

---

## 5. Binary record format and compatibility

The implementation must own a small, deterministic, bounded binary codec. It must not serialize compiler-dependent object layouts, pointers, native `size_t`, padding bytes, or host-endian structures.

### 5.1 Encoding rules

- All integer fields use explicitly specified little-endian byte order.
- Every variable-length string is prefixed by a 32-bit byte length.
- Every string is limited to 1 MiB.
- The payload is prefixed by a 32-bit byte length and limited to 64 MiB.
- The event record begins with a format magic/version discriminator.
- Signed timestamps are validated before conversion to unsigned serialized representation.
- Deserialization validates every length before reading or allocating.
- The decoder rejects trailing bytes, truncated fields, impossible enum values, zero identity, zero schema version, empty event type, and timestamp values outside the signed 64-bit range.
- No parser operation may read beyond the supplied span or rely on undefined behavior from integer conversion.

### 5.2 Supported event-record generations

The decoder must preserve backward readability for the supported generations:

| Magic | Logical generation | Compatibility rule |
|---|---|---|
| `0x32425047` | v2 | Read the legacy envelope without destination peer/topic, project ID, or expiry fields. |
| `0x33425047` | v3 | Read destination peer/topic fields. |
| `0x34425047` | v4 | Read project scope. |
| `0x35425047` | v5 | Read project scope and expiry timestamp. |

New writes must use the current format. Compatibility must be explicit and tested with historical fixtures. A decoder must never guess a format from payload length or silently reinterpret an unknown magic value.

### 5.3 Retry records

Retry state must be persisted as a separate journal record, not folded into the immutable event envelope. The retry record format must validate:

- its own magic;
- nonzero EventId;
- representable retry-attempt count;
- nonnegative signed timestamps;
- zero-attempt consistency;
- ACK-deadline ordering;
- next-attempt ordering;
- bounded error text;
- exact record consumption with no trailing bytes.

A retry record must refer to an event that is currently pending. A retry-attempt count must not move backwards except through the explicit reset record. The reset record must represent a deliberate transition to zero attempts and must not be confused with an ordinary retry update.

### 5.4 Logical journal record kinds

The Outbox journal uses distinct record types for:

- `OutboxPut`: admit or reconstruct an event;
- `OutboxRetry`: persist updated attempt/retry metadata;
- `OutboxRetryReset`: explicitly reset retry budget and scheduling metadata;
- `OutboxAck`: durably acknowledge and remove a pending event;
- `OutboxTombstone`: preserve an identity after the payload is no longer pending.

Record names and payload schemas are an internal persistence protocol. Changes require compatibility tests and a deliberate migration strategy.

---

## 6. Recovery and startup contract

Construction must establish a valid, exclusive journal owner and reconstruct state before the object is exposed to callers.

Required sequence:

1. Construct the `EventJournal` for the supplied path. Its process lock must be acquired before journal recovery or file access.
2. Replay the journal in sequence order.
3. Decode each recognized Outbox record with strict bounds and validation.
4. Apply each transition only if it is valid for the state produced by all earlier records.
5. Reject unknown record types, malformed payloads, invalid references, illegal state transitions, and conflicting duplicate puts.
6. Reconstruct the pending map and retained-identity map.
7. Reconstruct ACK/expiry retention timestamps and maintenance counters consistently.
8. Migrate legacy tombstones that lack a trustworthy timestamp using a conservative migration timestamp, then durably rewrite the migrated representation before treating the retention window as established.
9. Prune expired tombstones only through a successful durable compaction.
10. Publish a fully recovered object only after mandatory recovery succeeds.

A corrupted complete journal record must not be treated as a torn tail. Tail repair is the responsibility of `EventJournal`, which must preserve a backup before repairing an incomplete final record. The Outbox must not independently truncate or rewrite a corrupt journal to make startup appear successful.

Startup recovery must not perform an unnecessary full snapshot rewrite merely because ACK records were replayed. Compaction should occur only when migration or retention policy requires it.

---

## 7. Admission: Append

`Append(OutboxEvent, bool* inserted)` is the local durable acceptance operation.

### 7.1 Validation

Before writing, reject at least:

- zero EventId;
- empty event type;
- zero schema version;
- payload larger than 64 MiB;
- negative expiry timestamp;
- priority outside the EventBus-defined range 0–4;
- classification outside the EventBus-defined range 0–3;
- strings exceeding 1 MiB;
- negative creation/publication timestamps;
- any envelope that cannot be encoded without violating the record format.

Validation must be deterministic and must not mutate the supplied event into a different accepted event.

### 7.2 Duplicate decisions

| Existing identity state | Incoming immutable envelope | Required result |
|---|---|---|
| Pending | Identical | Return success as an idempotent no-op; `inserted=false`. |
| Pending | Different | Reject; preserve the original pending event. |
| Tombstone inside retention window | Any | Reject; do not resurrect the identity. |
| Expired tombstone | Any | Reuse may be considered only after a successful durable compaction has removed the old tombstone. |
| Absent | Valid new event | Append durably, then publish in memory; `inserted=true`. |

If `inserted` is non-null, initialize it to `false` before any validation or storage attempt. It becomes `true` only after a newly admitted event has been durably appended and inserted into the pending state.

### 7.3 Retained-identity capacity

The identity index is bounded by `MaxRetainedEventIdentities` (1,000,000). When at capacity:

- do not evict unexpired tombstones to make room;
- determine whether expired identities can be reclaimed;
- require a successful compaction before reclaiming them;
- reject new admission if capacity remains exhausted;
- expose occupancy through `MaintenanceMetrics()`.

This is intentional backpressure, not a reason to weaken replay protection.

---

## 8. Retry-state transitions

The Outbox persists retry metadata but does not calculate policy delays.

### 8.1 RecordAttempt

`RecordAttempt(id, now, ackDeadline, nextAttempt)` must:

- reject invalid identity and negative time;
- require `ackDeadline >= now`;
- require `nextAttempt >= ackDeadline`;
- require the event to be pending;
- reject retry-attempt counter overflow;
- increment the attempt count exactly once;
- set last-attempt, ACK-deadline, and next-attempt timestamps;
- clear the previous error;
- append the retry record before updating the in-memory event.

The retry coordinator must persist this transition before invoking transport I/O. This makes the attempt visible after restart even if the process stops during the send.

### 8.2 ScheduleRetry

`ScheduleRetry(id, nextAttempt, error)` must:

- require a pending event and nonnegative next-attempt timestamp;
- enforce the error-string bound;
- preserve the attempt count and last-attempt timestamp;
- clear the active ACK deadline because the attempt has completed without an ACK;
- persist the new next-attempt time and diagnostic error before updating memory.

The Outbox must not decide whether the delay is exponential, capped, jittered, or policy-compliant. That belongs to `EventRetryPolicy` and the retry coordinator.

### 8.3 ResetRetry

`ResetRetry(id, now, reason)` is an explicit administrative/recovery operation. It must require a pending event, reset the attempt count and last-attempt/ACK-deadline fields, set the next eligible time, preserve the immutable envelope, and persist a distinct reset record before publishing the state change.

It must not silently run as an automatic response to a failed send.

---

## 9. Acknowledgement and expiration

### 9.1 Acknowledge

`Acknowledge(id)` must distinguish an unknown ID from an already acknowledged identity:

- zero ID: reject;
- pending ID: append a timestamped ACK record, then remove it from pending and retain its identity;
- already retained ID: return idempotent success without appending a second state transition;
- unknown ID: reject.

The ACK timestamp must be captured as Unix milliseconds and validated against the signed 64-bit range before serialization. The event must not be removed from memory before the ACK append is committed.

A successful transport write is not an ACK. The caller must validate the remote acknowledgement's event identity, destination, sequence/partition context, and protocol authenticity before calling this method.

### 9.2 Expire

`Expire(nowUnixMs)` removes pending events whose nonzero expiry timestamp is less than or equal to the supplied time. A zero expiry means no Outbox expiry.

For each expired event:

1. append a durable terminal record with a timestamped identity tombstone;
2. only after a committed append, remove the event from pending;
3. retain the identity for the replay-protection window;
4. stop safely if persistence fails, leaving the uncommitted event pending.

The returned count is the number of events whose durable expiration transition completed, not merely the number found to be expired.

### 9.3 Read-triggered expiry

`Pending()` and `Size()` must not expose already expired payloads as eligible work. They may invoke expiry maintenance using the current wall clock before producing their snapshot/count. `Replay(callback)` must enumerate the same eligible pending set and stop when the callback rejects an event.

These read APIs must preserve a clear distinction between a snapshot of eligible events and remote delivery success. They must not ACK events.

---

## 10. Retention and compaction

### 10.1 Retention window

The intended replay-protection interval is seven days:

`IdempotencyRetentionMs = 7 × 24 × 60 × 60 × 1000`

The interval begins at the durable ACK or expiry timestamp. A retained identity must not be removed early. Once the interval has elapsed, reuse is still forbidden until a successful durable compaction removes the old tombstone.

The Outbox journal is the identity-retention scope. This policy does not provide cross-journal or cross-installation deduplication.

### 10.2 Compaction snapshot

A compacted journal must contain:

- every unexpired pending event as an `OutboxPut`;
- the latest retry state for each pending event when non-default retry metadata exists;
- tombstones for identities that remain inside the retention window;
- tombstones for pending events that expire during the snapshot operation, with the compaction timestamp.

It must omit:

- acknowledged/expired payload records whose tombstone retention has elapsed;
- superseded retry records;
- obsolete append history that is no longer needed to reconstruct current state.

The snapshot must be deterministic for a given logical state and timestamp. It must preserve immutable event bytes and the latest retry metadata exactly.

### 10.3 Atomicity and publication

Compaction must delegate to `EventJournal::Rewrite`, whose contract owns durable temporary-file creation, flush, atomic replacement, and directory durability. EventOutbox must:

- build the complete candidate snapshot without mutating live maps;
- reject the snapshot if any event or retry record cannot be encoded;
- call Rewrite once for the candidate;
- retain the previous in-memory state if Rewrite fails;
- publish expiry removals and tombstone pruning only after Rewrite succeeds;
- reset the ACK-since-compaction counter only after success;
- recompute the oldest retained tombstone timestamp from the resulting state;
- increment the successful compaction counter only after success;
- set maintenance health accurately on every outcome.

Never implement compaction by truncating the active journal and writing records directly into it.

### 10.4 Automatic maintenance policy

The default automatic policy is deliberately amortized:

- `CompactionAckThreshold = 128`;
- `CompactionMinJournalBytes = 4 MiB`.

Automatic compaction is considered when both thresholds are satisfied, or when an expired tombstone must be reclaimed to safely admit a reused identity. Hosts may invoke `CompactRetention(error)` during an explicit maintenance window to force a durable rewrite.

A committed ACK remains committed even if opportunistic compaction subsequently fails. The method must not report the ACK as failed merely because maintenance failed after the ACK append. Instead, set `RetentionCompactionHealthy()` to false and allow a later explicit maintenance attempt. Expiration follows the same distinction: count only committed expiration transitions; report compaction health separately.

---

## 11. Concurrency and object lifecycle

All access to `pending_`, `seen_`, retention timestamps, counters, and maintenance-health state must be synchronized by the object's mutex.

Required properties:

- public state-changing operations are linearizable with respect to the Outbox mutex;
- journal append/rewrite and the corresponding in-memory transition occur in one serialized state transition;
- read methods return independent snapshots, never references into internal maps;
- no callback is invoked while holding the Outbox mutex;
- no network or application callback is executed by this implementation;
- no detached thread is created;
- the EventJournal's process lock remains held for the EventJournal lifetime;
- one active EventOutbox owner per journal path is enforced by EventJournal;
- object destruction must not race with a retry worker or any caller using the object.

The retry worker must retain shared ownership of the Outbox and of every sender dependency it uses. Reference-based compatibility constructors must not be mistaken for shared lifetime guarantees. The owner must stop and join workers before destroying the Outbox, sender, transport, security provider, or dead-letter store.

Wall-clock timestamps are persisted as Unix milliseconds. In-process timeouts may use a monotonic clock in the retry worker, but a serialized `steady_clock` value is forbidden. Clock rollback and large timestamp arithmetic must be handled conservatively; overflow must reject or saturate according to the caller's explicit policy, never wrap.

---

## 12. Security, privacy, and data handling

The Outbox is durable storage for potentially sensitive event bytes. It must treat payloads and diagnostic strings as untrusted data.

Mandatory rules:

- validate lengths before allocation and before serialization;
- reject malformed or impossible numeric values;
- do not log payload contents, credentials, tokens, or raw secret-bearing metadata;
- keep journal and lock-file directories restricted by operating-system permissions;
- do not interpret classification metadata as encryption or authorization;
- do not expose `Pending()` or `Replay()` as an unprotected user-facing export endpoint;
- require callers to re-evaluate current authorization before retrying sensitive or tenant-scoped events;
- preserve payload bytes exactly while pending;
- remove acknowledged/expired payload records from the active journal through logical compaction when retention policy requires it.

Logical removal from the active journal is not a guarantee of physical overwrite on SSD media and does not remove copies in backups, filesystem snapshots, replicas, or external archives. Encryption at rest must be provided by an explicitly owned storage/filesystem layer. The Outbox must not claim field-level encryption or automatic payload redaction.

---

## 13. Diagnostics and maintenance metrics

`MaintenanceMetrics()` must return a coherent point-in-time snapshot:

| Field | Meaning |
|---|---|
| `journalBytes` | Physical byte count reported by EventJournal. |
| `acknowledgementsSinceCompaction` | Durable ACK/expiry transitions accumulated since the last successful compaction. |
| `compactions` | Successful compactions observed by this EventOutbox instance. |
| `retainedEventIdentities` | Number of identities represented in the current pending/tombstone index. |

`RetentionCompactionHealthy()` reports the health of retention-maintenance work, not remote transport health and not the validity of every external dependency. A false value must be actionable: operators should inspect storage availability, permissions, disk capacity, journal integrity, and the returned error from explicit compaction.

Diagnostics must never expose payload bytes or secrets. Error messages should identify the failed operation and storage context without dumping event contents.

---

## 14. Failure semantics

| Failure | Required behavior |
|---|---|
| Invalid event envelope | Reject before append; pending state unchanged. |
| Duplicate pending ID with identical envelope | Idempotent success; no new put; `inserted=false`. |
| Duplicate ID with different envelope | Reject; preserve existing event. |
| ID protected by a live tombstone | Reject; do not resurrect. |
| Journal append not committed | Do not publish the transition in memory. |
| Journal append durability uncertain | Do not claim success; rely on EventJournal's unhealthy/uncertain semantics and require reopen/recovery before further writes. |
| Corrupt complete record | Fail recovery; do not silently repair or skip it. |
| Incomplete final journal tail | EventJournal may repair only after preserving a durable backup. |
| Retry update for missing event | Reject without mutation. |
| Retry counter overflow | Reject without mutation. |
| ACK for pending event cannot be committed | Keep it pending. |
| ACK already recorded | Return idempotent success. |
| Expiration append fails | Keep the event pending and do not count it as expired. |
| Compaction encoding fails | Preserve current journal and in-memory state. |
| Compaction rewrite fails | Preserve previous logical state; mark maintenance unhealthy. |
| Retention cap reached with no reclaimable tombstones | Reject new event admission as backpressure. |
| Retention cap reached with expired tombstones | Reclaim only after successful compaction. |
| Sender reports successful write but no authoritative ACK | Keep the event pending. |
| Retry budget exhausted | Keep the event until durable quarantine/terminal hand-off succeeds and the caller explicitly ACKs it. |

Boolean APIs must be interpreted narrowly. A `true` result means the specific operation's documented state transition succeeded; it does not imply that another layer completed delivery, business processing, or a remote side effect.

---

## 15. Required verification strategy

The implementation must be verified at the API, persistence, recovery, retention, concurrency, and integration boundaries. Tests must use isolated temporary paths and deterministic fixtures. They must clean up journals, lock files, backups, and temporary artifacts even when assertions fail where the test framework permits.

### 15.1 Admission and identity

- valid append and exact payload preservation;
- `inserted` true for new admission and false for identical duplicate;
- conflicting duplicate rejection for each immutable envelope field;
- zero ID, empty type, zero schema, invalid priority/classification;
- negative timestamps and expiry;
- string and payload size boundaries;
- identity retention capacity and backpressure;
- safe identity reuse only after retention expiry and successful compaction.

### 15.2 Serialization and compatibility

- round-trip every current envelope field;
- v2, v3, and v4 historical fixtures;
- v5 project/expiry fields;
- truncated header, truncated string, truncated payload, invalid length, trailing bytes;
- unknown magic, invalid enum, zero identity/schema;
- signed timestamp overflow and malformed retry metadata;
- retry-record and reset-record replay ordering.

### 15.3 Recovery and journal behavior

- pending event survives destruction/reopen;
- retry metadata survives destruction/reopen;
- ACK survives destruction/reopen;
- legacy timestamp-less tombstone migration;
- replay rejects illegal state transitions and unknown Outbox record kinds;
- corrupt complete journal records fail closed;
- incomplete-tail recovery preserves a backup;
- process lock prevents a second owner;
- uncertain append status does not cause in-process state to advance incorrectly.

### 15.4 Retention and compaction

- ACK append does not force a full snapshot rewrite on every event;
- startup replay does not rewrite a healthy journal without a migration/retention reason;
- 128 ACK threshold and 4 MiB journal threshold are both respected;
- explicit compaction preserves pending envelopes and latest retry state;
- acknowledged and expired payload bytes disappear from the active journal after successful compaction;
- live tombstones survive compaction;
- expired tombstones are removed only after successful rewrite;
- failed rewrite leaves old journal and in-memory state usable and reports unhealthy maintenance;
- compaction count and ACK counters change only on successful maintenance.

### 15.5 Retry and delivery integration

- attempt state is durable before sender invocation;
- retry scheduling preserves attempt count;
- reset is explicit and durable;
- successful transport write does not remove pending event;
- only a validated authoritative ACK removes it;
- retry exhaustion retains the event until durable dead-letter/quarantine hand-off;
- worker stop, timeout, cancellation, and Outbox lifetime are safe.

### 15.6 Concurrency and parser robustness

- concurrent append/read/ACK/expire operations preserve identity invariants;
- no torn snapshots are returned;
- callbacks are not invoked under the Outbox mutex;
- fuzz binary decoding with arbitrary and adversarial byte sequences;
- property tests assert encode/decode invariants and reject malformed records;
- run ThreadSanitizer/AddressSanitizer/UndefinedBehaviorSanitizer profiles where supported;
- benchmark durable append, ACK latency, and compaction on representative target storage.

The primary focused executable is `EventOutboxTests`. It must remain part of the EventBus test configuration. Journal correctness is independently exercised by `EventJournalTests`; retry-worker and distributed semantics are covered by `DistributedOutboxRetryWorkerTests`, `DistributedOutboxSenderTests`, `DistributedReliabilityTests`, and process/transport integration tests.

---

## 16. Build and verification entry points

The EventBus CMake target is `GPlatformLevel1EventBus`, with aliases `GPlatform::Level1::EventBus`, `GPlatformEvents`, and `GPlatform::Events`. It is a C++20 static library and links Threads and OpenSSL Crypto.

The module exposes independent options:

- `GPLATFORM_EVENTS_BUILD_TESTS`;
- `GPLATFORM_EVENTS_BUILD_STRESS_TESTS`;
- `GPLATFORM_EVENTS_BUILD_FUZZERS`;
- `GPLATFORM_EVENTS_BUILD_BENCHMARKS`;
- `GPLATFORM_EVENTS_BUILD_EXAMPLES`;
- `GPLATFORM_EVENTS_SANITIZER` (`NONE`, `ADDRESS`, `THREAD`, or `UNDEFINED`).

A local verification configuration can enable the focused tests without changing production dependencies:

```powershell
cmake -S . -B build-eventbus -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build-eventbus --config Release --target EventOutboxTests
ctest --test-dir build-eventbus -C Release --output-on-failure -R "GPlatform.Events.EventOutboxTests"
```

Equivalent generator/compiler-specific commands may be used on other platforms. Sanitizer and fuzzing profiles have compiler/platform constraints documented by the EventBus CMake configuration.

Documentation-only changes do not require a build. When implementation changes are made, the focused test must run first, followed by the broader EventBus suite and the appropriate sanitizer/integration profiles. Never infer a successful test run from the presence of a CMake target.

---

## 17. Change-management rules

Any change to `EventOutbox.cpp` must be reviewed against:

1. the public declarations in `EventOutbox.hpp`;
2. the public contract in `EventOutbox.hpp.md`;
3. the on-disk compatibility table in this document;
4. `EventJournal` append/rewrite/recovery guarantees;
5. retry-worker expectations and EventBus durable-publish semantics;
6. existing historical fixtures and all focused regression tests.

A persistence-format change must include a documented version/migration decision and tests proving that older supported journals remain readable. A change to retention or identity reuse must include crash/restart and failed-compaction coverage. A change to ACK semantics must be reviewed with the distributed receiver and dead-letter hand-off paths.

Do not weaken bounds, silently drop tombstones, accept unknown record types, turn uncertain durability into success, or convert a transport write into an ACK to make a test pass.

---

## 18. Non-negotiable design rules

- Durable append precedes in-memory visibility.
- Immutable event envelope and mutable retry state remain separate.
- Event identity is journal-scoped and protected by durable tombstones.
- At-least-once is the honest delivery guarantee; exactly-once external effects require receiver-side idempotency/transactions.
- ACK and expiry transitions are persisted before pending-state removal.
- Retention pruning requires elapsed time **and** successful durable compaction.
- Compaction uses an atomic journal rewrite, never destructive in-place truncation.
- Recovery validates the entire logical transition history and fails closed on corruption.
- Resource limits and integer bounds are enforced before allocation or conversion.
- No transport, application callback, or upper-level dependency belongs in this implementation.
- Maintenance failures remain observable and never rewrite the meaning of a previously committed ACK.
- Tests, operational docs, and serialization compatibility evolve with the implementation.

---

## 19. Related source map

| Path | Why it matters |
|---|---|
| `include/GPlatform/Events/EventOutbox.hpp` | Public event model, metrics, constants, and API. |
| `include/GPlatform/Events/EventOutbox.hpp.md` | Normative public API and reliability contract. |
| `src/EventOutbox.cpp` | Serialization, replay, state transitions, retention, and compaction implementation. |
| `include/GPlatform/Events/EventJournal.hpp` | Durable journal API and append-status model. |
| `src/EventJournal.cpp` | Process lock, checksums, recovery, append, rewrite, and storage metrics. |
| `tests/EventOutboxTests.cpp` | Focused Outbox behavior, compatibility, and retention tests. |
| `tests/EventJournalTests.cpp` | Journal corruption, tail recovery, uncertain durability, and process-lock tests. |
| `include/GPlatform/Events/DistributedOutboxRetryWorker.hpp` | Retry-worker ownership and sender callback API. |
| `src/DistributedOutboxRetryWorker.cpp` | Retry coordination and durable attempt scheduling. |
| `tests/DistributedOutboxRetryWorkerTests.cpp` | Retry-worker state and lifecycle regression coverage. |
| `tests/DistributedReliabilityTests.cpp` | End-to-end distributed reliability expectations. |
| `CMakeLists.txt` and `tests/CMakeLists.txt` | Production target and focused test registration. |
| `README.md` and `DISTRIBUTED_TRANSPORT.md` | EventBus integration and transport/ACK ownership context. |

This file is the implementation-level contract for `EventOutbox.cpp`. If it conflicts with the public API or the EventJournal's lower-level durability guarantees, resolve the contract conflict explicitly before changing code; do not silently choose whichever description is easiest to implement.
