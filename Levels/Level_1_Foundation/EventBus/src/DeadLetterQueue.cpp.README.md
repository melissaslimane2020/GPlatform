# DeadLetterQueue.cpp — Implementation Contract and Engineering Specification

> **Component:** `GPlatform::Events::DeadLetterQueue`  
> **Implementation file:** `src/DeadLetterQueue.cpp`  
> **Public contract:** `include/GPlatform/Events/DeadLetterQueue.hpp`  
> **Owning module:** Level 1 — Foundation / EventBus  
> **Language:** C++20  
> **Document type:** Target-state implementation specification  
> **Status semantics:** This document defines required behavior and design constraints. It does not claim that every capability described here is already implemented.

---

## 1. Purpose

`DeadLetterQueue.cpp` implements the in-process, bounded-memory quarantine queue for event deliveries that have reached a terminal failure decision. It must preserve a failed event as a diagnosable record instead of allowing the failure to disappear into logs or an ignored return value.

A dead-letter record is an operational artifact. It carries the identity of the original event, the failure context, the number of attempts, the time of failure, the permitted payload, and the routing/trace metadata needed to investigate the incident.

The queue is deliberately small in responsibility:

- accept a valid dead-letter record atomically;
- retain accepted records in process memory;
- enforce its declared resource limits;
- return independent, consistent snapshots;
- erase a record by its original `EventId`;
- expose reliable size/capacity information;
- remain safe under concurrent producers and readers;
- report rejection without silently discarding either the new record or an older one.

It is not a database, retry engine, event dispatcher, audit journal, authorization system, or durable archive.

## 2. Architectural ownership

The queue belongs to `Levels/Level_1_Foundation/EventBus`. It is part of the foundational event-delivery infrastructure and must not acquire dependencies on higher-level editor, project, rendering, media, or application domains.

### 2.1 Neighboring component contracts

| Component | Owns | Must not be delegated to this queue |
|---|---|---|
| `EventFailureHandler` | Converts a terminal delivery result into a dead-letter record and selects the configured quarantine destination. | Queue policy decisions, durable recovery, or administrative authorization. |
| `EventContext` | Original event identity, source, schema version, classification, tenant/workspace/project scope, partition and tracing context. | Reconstructing missing identity or treating metadata as proof of authorization. |
| `EventRetryPolicy` | Retry limits, delay calculation, multiplier and jitter policy. | Scheduling or executing retries. |
| `EventRetryScheduler` | In-process scheduling and execution of delayed tasks. | Storing terminal failures or promising persistence across process restart. |
| `EventDeadLetterStore` | Durable journal-backed records, recovery, quotas, filtering, retention, backup/restore, compaction, audit and administrative redrive. | Depending on this volatile queue for durable state. |
| `EventJournal` | Durable append/replay and journal integrity primitives. | Being accessed directly by this in-memory queue. |
| `EventBus` / delivery executor | Dispatch, delivery results and lifecycle. | Treating queue admission as proof that a handler succeeded. |

**Ownership invariant:** the queue owns only its in-memory collection and its local synchronization. It must not open files, serialize journal records, start worker threads, call user handlers, or perform network I/O.

### 2.2 Volatile versus durable admission

The queue's successful `Push` means only that the record was accepted into this process's memory. It does not mean that the record is durable, replicated, or recoverable after a crash.

When the host requires recovery after restart, it must route the failure to `EventDeadLetterStore`. A deployment must choose the intended destination explicitly. It must never silently fall back from a required durable store to the volatile queue.

## 3. Public data model

The public data model is declared in `DeadLetterQueue.hpp`. The implementation must preserve its semantics and avoid hidden reinterpretations of its fields.

### 3.1 `DeadLetter` fields

| Field | Required meaning |
|---|---|
| `id` | Non-zero identity of the original event. It is not an attempt identifier. |
| `type` | Stable event type name, bounded and non-empty. |
| `reason` | Bounded, safe diagnostic summary of the terminal failure. |
| `attempts` | Number of delivery attempts under the EventBus counting convention. |
| `failedAt` | Wall-clock timestamp at which the terminal failure was recorded. |
| `payload` | Opaque event bytes retained only when permitted by classification and policy. |
| `source` | Original producer/source label, where available. |
| `schemaVersion` | Positive schema version associated with the original event. |
| `tenantId`, `workspaceId`, `projectId` | Scope metadata for diagnostics and routing. These are not authorization credentials. |
| `partitionKey` | Original partition/ordering scope where available. |
| `traceId`, `correlationId`, `traceIdHex`, `spanId`, `parentSpanId` | Trace and correlation context copied from the event. |
| `failureCategory` | Bounded machine-readable failure classification. |
| `classification` | Original `DataClassification`; it must not be downgraded by the queue. |
| `retryPolicy` | Value snapshot of the policy associated with the failed delivery. |
| `payloadRedacted` | States that the original payload is intentionally absent. |
| `originalPayloadBytes` | Original payload byte count, including when payload bytes are redacted. |

The preferred construction path is `MakeDeadLetter(EventContext, ...)`, because it transfers the event context without asking each caller to manually reconstruct tenant, project, schema and tracing metadata. The queue itself must still validate its input: a public helper does not make arbitrary callers trustworthy.

### 3.2 Data validity

Before admission, the implementation should reject records with:

- a zero `EventId`;
- an empty event type;
- a zero schema version;
- out-of-range `DataClassification`;
- an invalid `EventRetryPolicy`;
- field lengths beyond the documented EventBus metadata limits;
- embedded NUL characters in textual metadata where the shared metadata contract forbids them;
- inconsistent trace/span identifiers;
- an inconsistent redaction state;
- a redacted payload that still contains bytes;
- a non-redacted payload whose recorded original byte count contradicts its actual size, where the caller has supplied that count.

Validation limits must be aligned with `EventContext::Validate`, the durable dead-letter store, and the EventJournal record ceiling. Do not invent a looser local interpretation that accepts records the durable path later cannot represent.

The implementation must not attempt to parse arbitrary payload bytes as text. Payloads are opaque bytes associated with an event schema.

## 4. Admission contract: `Push`

`Push(DeadLetter)` is the queue's principal state transition.

### 4.1 Atomicity

For every call, exactly one of these outcomes is permitted:

1. **Accepted:** one complete record is appended and becomes visible to subsequent operations.
2. **Rejected:** the queue remains unchanged.

No partially populated record may become visible. A rejected admission must not evict, mutate, or reorder existing records.

### 4.2 Capacity

The configured capacity is a hard record-count ceiling.

- A positive capacity accepts at most that many records.
- A zero capacity represents a disabled queue and rejects all pushes.
- The capacity must not be exceeded under concurrent calls.
- A full queue rejects the new record; it does not silently remove the oldest or newest record.
- Erasing a record releases one slot for a later successful admission.

The admission check and insertion must be one synchronized state transition. Checking the size outside the lock and inserting later is incorrect because competing producers can all observe the same free slot.

### 4.3 Additional resource budgets

A record-count limit alone is not a sufficient memory bound. One record may carry a very large payload, and metadata strings also consume memory.

The target design should support explicit limits for:

- maximum payload bytes per dead letter;
- aggregate retained payload bytes;
- maximum text/metadata field sizes;
- optionally, a documented approximate total retained-memory budget.

If these limits are introduced, their defaults and compatibility implications must be explicit. The queue must update accounting only when the corresponding record transition commits. Replacement, deletion and failed admission must not underflow or double-count the byte totals.

The queue's accounting must be described honestly: payload-byte accounting is not process RSS and does not include allocator/container overhead unless the implementation explicitly measures those costs.

### 4.4 Duplicate identity

The queue must define duplicate `EventId` behavior. The safe default is to reject a second active record with the same identity and leave the original record unchanged.

A duplicate must not silently overwrite the first failure context. If the system later needs to represent multiple terminal failure episodes for one logical event, it must introduce a distinct incident/attempt identity or an explicit versioned update operation. It must not overload `EventId` with ambiguous semantics.

### 4.5 Result semantics

The current boolean return type can express accepted versus rejected, but not the reason for rejection. Preserve source compatibility unless a coordinated API change is approved.

The target contract should make rejection diagnosable through a typed result or a companion diagnostic/metrics API. Expected rejection reasons include:

- disabled/zero capacity;
- record-count capacity reached;
- duplicate event identity;
- invalid record;
- per-record payload limit exceeded;
- aggregate payload budget exceeded;
- resource allocation failure.

Do not require callers to parse exception strings or infer a rejection reason from a later snapshot.

### 4.6 No silent loss

The caller must inspect the result of `Push`. If admission fails, the failure handler or owning host must make an explicit fallback/escalation decision. It may select a durable store, emit a bounded operational diagnostic, or surface a delivery/quarantine failure to the caller.

A full in-memory queue cannot guarantee retention of every failed event. This limitation must be visible in the host's operational contract and metrics.

## 5. Read contract: `Snapshot`

`Snapshot()` returns an independent point-in-time copy of the currently retained records.

Required behavior:

- the returned vector must not expose references, pointers or iterators into `items_`;
- modifying the returned vector or its copied records must not mutate the queue;
- the snapshot must correspond to a consistent state observed under the queue's synchronization;
- the returned order must be documented as admission order unless a future API explicitly defines another ordering;
- the operation must not invoke callbacks or external code.

Snapshotting records with large payloads may be expensive because it copies their bytes. The implementation must document this cost. Administrative browsing of durable records belongs to the paginated `EventDeadLetterStore::List` API, not to an unbounded queue snapshot.

The implementation should minimize the duration for which the queue mutex is held when copying large records, but any optimization must preserve a coherent snapshot and avoid exposing mutable internal storage. A copy-out strategy based on immutable/shared record storage may be considered only if its ownership and lifetime rules are explicit.

## 6. Erasure contract: `Erase`

`Erase(EventId)` removes at most one active record matching the requested non-zero identity.

- A zero identity is invalid and must not match a record.
- A matching record is removed atomically.
- A missing identity returns `false` and leaves the queue unchanged.
- A duplicate identity must not cause ambiguous deletion; duplicate admission should already be rejected.
- Erasure releases all queue-owned record and payload memory once no returned snapshot owns its independent copy.
- Erasure must not affect the relative order or content of other records.

This operation is an in-memory removal only. It does not write an audit entry or delete a durable record. Durable deletion and its audit trail belong to `EventDeadLetterStore`.

## 7. Size, capacity and exception guarantees

### 7.1 `Size()`

`Size()` returns the current number of active records and must be safe to call concurrently with `Push`, `Erase` and `Snapshot`.

The public declaration currently marks this operation `noexcept`. The implementation must treat that as a real contract: a potentially throwing mutex acquisition inside a `noexcept` function can terminate the process. The project must either establish and document a non-throwing synchronization strategy or coordinate a deliberate API-contract change. Do not hide this issue by swallowing arbitrary failures.

### 7.2 Capacity observation

The configured capacity should be observable through a read-only accessor if operational callers need to calculate occupancy. Any `Capacity()`, `AvailableCapacity()` or `Metrics()` addition is a public API change and must be reflected in exports, documentation and compatibility tests.

If multiple metrics are exposed, provide a coherent snapshot under one synchronization boundary rather than requiring callers to combine independently sampled values and assume they are atomic.

### 7.3 Exception safety

The queue must provide the strong state guarantee for admission: if record construction, allocation, copying or insertion fails, the existing queue remains valid and unchanged.

Expected invalid input and capacity exhaustion should be represented as normal rejection, not as exceptional control flow. Unexpected allocation/synchronization failures must not be converted into success.

No user callback, event handler, logger hook, persistence operation or network call may execute while the queue mutex is held.

## 8. Concurrency and linearization

The queue is a multi-threaded shared component. Its operations must have clear linearization points:

- `Push`: the atomic insertion under the synchronization boundary;
- `Erase`: the atomic removal under that boundary;
- `Snapshot`: the consistent observation/copy boundary;
- `Size`: the protected observation of the current count.

All access to the internal collection and any resource counters must use the same synchronization discipline. The implementation must not return internal references after unlocking.

The target behavior must remain correct when:

- many producers race for the final available slot;
- a producer pushes while another thread erases;
- multiple readers snapshot while producers and erasers are active;
- a reader calls `Size` during admission and removal;
- duplicate IDs are submitted concurrently;
- allocation fails during an admission attempt.

Do not replace the mutex with a lock-free structure merely for appearance or benchmark claims. A simple mutex is appropriate until measured contention justifies a more complex design.

## 9. Ordering and time semantics

The vector-backed implementation naturally preserves insertion order. That order means **queue admission order**, not event creation order, causal order, or necessarily timestamp order.

`failedAt` is a wall-clock timestamp useful for diagnostics and retention decisions. It is not a monotonic clock and must not be used to infer precise ordering across clock adjustments or machines.

If strict order is ever required, introduce an explicit monotonic admission sequence under the queue lock. Do not infer it from `EventId`, `failedAt`, or thread scheduling.

## 10. Payload privacy and security

A dead-letter queue is a secondary copy of event data and therefore an additional data exposure surface.

- Preserve the original classification.
- Never downgrade Confidential or Restricted data to make it admissible.
- Do not log raw payload bytes, credentials, tokens, private keys or secret-bearing failure details.
- Apply classification-aware redaction before data enters the queue when the selected in-memory policy requires it.
- Preserve `originalPayloadBytes` when the payload is redacted.
- Do not claim that an in-memory queue provides encryption at rest.
- Treat all fields and payload bytes as untrusted when later inspected or replayed.
- Do not interpret tenant/project/workspace identifiers as authorization decisions.
- Keep authorization for inspection, export, redrive and deletion in the administrative/service boundary above this queue.

The durable store enforces its own payload-classification ceiling before journal append. The in-memory queue must not assume that a record accepted here will automatically be safe for persistence.

## 11. Failure lifecycle and interaction with retry

The queue receives a record only after the owning delivery policy has decided that the failure is terminal for the current automatic-delivery path.

Conceptual lifecycle:

1. A delivery attempt produces a structured `EventResult`.
2. The retry policy and retry scheduler determine whether another automatic attempt is permitted.
3. Once the policy selects terminal quarantine, `EventFailureHandler` constructs a `DeadLetter`.
4. The configured destination receives the record: volatile `DeadLetterQueue` or durable `EventDeadLetterStore`.
5. The destination's admission result is checked.
6. The host surfaces or escalates a failed quarantine admission.
7. Operators inspect and resolve the durable record through the administrative store when persistence is required.

The queue must not calculate retry delays, schedule retries, invoke subscribers, or decide that an event is terminal. Those decisions belong to the delivery/retry orchestration.

Administrative redrive is not the same as automatic retry. The queue does not implement redrive. The durable store's audited redrive contract must remain the source of truth for persistent operational recovery.

## 12. Relationship to the durable dead-letter store

`EventDeadLetterStore` is the durable counterpart and has a materially different contract:

- journal-backed persistence and recovery;
- versioned record encoding and validation;
- active-entry and payload quotas;
- classification-aware payload redaction;
- indexed and paginated listing;
- explicit retention, backup, restore and compaction;
- audit history for erase and redrive;
- conflict detection during redrive;
- explicit failure when journal operations cannot be committed.

The in-memory queue must not duplicate these features partially. In particular, it must not pretend that `Snapshot` is durable history or that `Erase` is an audited administrative deletion.

If a deployment requires crash recovery, configure and validate the durable store as the destination. Do not rely on a best-effort copy from the volatile queue after the process has already failed.

## 13. Build and module integration

The implementation is compiled into `GPlatformLevel1EventBus` by:

`Levels/Level_1_Foundation/EventBus/CMakeLists.txt`

The source must remain part of that target and must continue to build with the EventBus module's C++20 contract and warning policy.

Constraints:

- no new third-party dependency for a local vector/mutex queue;
- no dependency from Level 1 into higher application levels;
- include the standard headers required by the implementation directly;
- preserve the public include path `GPlatform/Events/DeadLetterQueue.hpp`;
- do not add test-only or benchmark-only dependencies to the production target;
- preserve the module's existing sanitizer/test options;
- keep exported/install behavior consistent with the EventBus public API.

Any new public result, options or metrics type must be included through the supported public header surface and covered by compatibility tests.

## 14. Verification strategy

The existing EventBus suite exercises basic dead-letter admission through `EventCoreTests`, while durable-store behavior is covered separately by `EventDeadLetterStoreTests`. Those tests do not replace focused queue contract tests.

A dedicated `DeadLetterQueueTests.cpp` should be added to the EventBus test target if queue-specific behavior grows beyond the current smoke coverage. The test suite should include:

### 14.1 Admission and capacity

- default-capacity construction;
- zero-capacity rejection;
- exact-capacity acceptance;
- rejection of the next record;
- successful admission after one record is erased;
- rejection leaves all previously accepted records unchanged;
- no implicit eviction.

### 14.2 Validation and identity

- zero `EventId`;
- empty type and invalid schema version;
- invalid classification and retry policy;
- oversized metadata and payload;
- inconsistent redaction metadata;
- duplicate IDs, including two concurrent pushes of the same ID;
- erase existing, missing and zero IDs.

### 14.3 Snapshot isolation

- empty snapshot;
- snapshot contains every accepted record in documented order;
- mutating the returned vector and records does not mutate the queue;
- a snapshot remains valid after the corresponding queue entry is erased;
- large payload snapshot behavior and documented cost.

### 14.4 Concurrency

- multiple producers with a small capacity;
- many producers racing for the last slot;
- concurrent push/erase/snapshot/size;
- repeated stress cycles with no capacity overflow;
- no data races under ThreadSanitizer on supported platforms;
- no memory errors under AddressSanitizer;
- no undefined behavior under UndefinedBehaviorSanitizer.

Tests must use deterministic synchronization primitives and bounded timeouts. Avoid unbounded busy-wait loops that can hang CI or consume an entire CPU core.

### 14.5 Failure-path integrity

- allocation failure injection where the project has a suitable allocator seam;
- failed admission does not mutate queue state;
- failure-handler callers observe and handle a rejected push;
- no callback or external operation is performed while the queue lock is held.

### 14.6 Cross-component contract

- verify that `EventFailureHandler` selects the configured destination;
- verify that volatile queue admission is not described as durable;
- verify that durable store recovery and redrive tests remain independent;
- verify that retry scheduling is not performed by the queue.

## 15. Performance and operational observability

The queue should optimize for bounded, predictable behavior rather than speculative lock-free throughput.

Measure at least:

- successful push throughput;
- rejected push throughput at capacity;
- erase latency;
- snapshot latency as record count and payload size increase;
- contention with concurrent readers and writers;
- memory retained by payload bytes and metadata.

Operational metrics should expose bounded-cardinality values such as current count, configured capacity, occupancy ratio, accepted count and rejection counts by reason. Event IDs, tenant IDs, project IDs and trace IDs must not become unbounded metric labels.

Do not add hidden background cleanup or retention threads. The queue's lifecycle is controlled by its owner and its contents disappear when the process terminates.

## 16. Current implementation observations and target gaps

The source currently implements a compact mutex-protected vector:

- `Push` rejects when capacity is zero or the current record count has reached capacity, then moves the record into the vector;
- `Snapshot` copies the vector while holding the mutex;
- `Erase` removes the first record matching the supplied ID;
- `Size` reads the vector size under the mutex.

That is a small and understandable baseline, but it is not the complete target contract described above. In particular, the current implementation does not itself validate the record, reject duplicate IDs, account for aggregate payload bytes, expose capacity/rejection metrics, distinguish rejection causes, or provide persistence. The queue-specific test coverage is also narrower than the full contract.

These are explicit engineering gaps, not capabilities to be inferred from this document. Any implementation expansion must be accompanied by API compatibility analysis, focused tests, and synchronized updates to the header-level specification.

## 17. Acceptance criteria

The implementation is ready for production use when all applicable criteria below are met:

1. Admission is atomic and never exceeds configured record or byte limits.
2. Rejected admission leaves all existing records unchanged.
3. Duplicate identity behavior is explicit and tested.
4. Invalid metadata and inconsistent payload/redaction state are rejected.
5. Snapshot results are independent and consistent.
6. Erase is precise, bounded and concurrency-safe.
7. Size/capacity observation has a truthful exception and synchronization contract.
8. No external callback, persistence or I/O runs under the queue mutex.
9. Volatile and durable quarantine paths are clearly distinguished.
10. Classification and payload privacy are preserved.
11. Queue-full and admission failures are visible to the caller and operator.
12. Concurrency and failure-path tests cover the state invariants.
13. The EventBus target builds under its supported C++20 and sanitizer configurations.
14. Documentation never presents a planned capability as implemented before code and tests prove it.

## 18. Explicit non-goals

The following must remain outside `DeadLetterQueue.cpp`:

- durable journal encoding, replay, backup and restore;
- network replication or distributed consensus;
- automatic retry scheduling and backoff calculation;
- invoking event consumers or replay handlers;
- administrative authorization and user-interface workflows;
- retention deletion and audit history;
- encryption-at-rest or key management;
- cross-process coordination.

Adding any of these responsibilities would violate the component's narrow ownership and duplicate neighboring EventBus services.

---

## Final engineering rule

A dead-letter queue must make terminal delivery failure visible, bounded and recoverable by the correct owner. It must never claim durability it does not provide, silently discard an older failure to admit a new one, or hide an admission failure from the caller. The in-memory queue quarantines; the durable store preserves; the retry subsystem schedules; the administrative boundary authorizes and audits.
