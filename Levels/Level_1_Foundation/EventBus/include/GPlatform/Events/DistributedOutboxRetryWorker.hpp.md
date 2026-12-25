# DistributedOutboxRetryWorker Public Contract

> **Document type:** Normative API, lifecycle, reliability, and operational specification  
> **Public header:** `include/GPlatform/Events/DistributedOutboxRetryWorker.hpp`  
> **Implementation unit:** `src/DistributedOutboxRetryWorker.cpp`  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Namespace:** `GPlatform::Events`  
> **Primary type:** `DistributedOutboxRetryWorker`  
> **Related durable owner:** `EventOutbox`

## 1. Purpose and authority

`DistributedOutboxRetryWorker` is the lifecycle-managed background coordinator that repeatedly attempts delivery of eligible records retained by an `EventOutbox`. It exists to bridge durable local publication and an injected distributed sender while preserving event identity, retry state, bounded operation deadlines, restart recovery, and explicit terminal-failure handling.

The worker is not the outbox, a network transport, a distributed broker, an acknowledgement protocol, a dead-letter database, or an application business processor. It coordinates those independently owned contracts; it must not replace them or silently absorb their responsibilities.

This document defines the required public and behavioral contract. It describes what the type must guarantee as a production-quality component, not a claim that every requirement is already implemented by the current source. The presence of an API, test, metric, or document is not proof of conformance. Conformance must be established by implementation review and executed tests.

The intended reliability baseline is **durable at-least-once delivery with stable event identity and idempotent receiver processing**. The worker must never advertise exactly-once delivery. A lost acknowledgement, process crash, timeout after a remote side effect, or uncertain transport result can cause the same logical event to be sent again.

## 2. Ownership and dependency boundaries

The worker belongs to Level 1 EventBus. It may depend on EventBus-owned retry policy, outbox, event identity, metrics, and distributed sender/transport contracts. It must not depend on Level 2 project or asset services, Level 3 scene/world systems, Level 6 runtime systems, Level 10 Studio/UI, or application-specific domain types.

| Concern | Authoritative owner | Worker's responsibility |
|---|---|---|
| Durable pending event records, attempt metadata, ACK tombstones, expiry and journal recovery | `EventOutbox` | Query eligible records and request durable state transitions |
| Retry budget, exponential backoff, jitter and policy validation | `EventRetryPolicy` | Apply one validated policy consistently |
| Event identity and stable sequence | EventBus / `OutboxEvent` contract | Preserve identity and ordering metadata across every attempt |
| Frame/envelope encoding | Distributed sender and protocol | Pass the original outbox record to the injected sender |
| Peer authentication, authorization and frame protection | Injected distributed security provider | Do not bypass or weaken sender security |
| Socket/network I/O and reconnect behavior | Injected transport | Never create hidden sockets or transport instances |
| Remote processing and deduplication | Receiver / distributed peer-state contract | Never infer remote processing from local send success |
| Application acknowledgement validation and routing | Distributed integration / ACK handler | Remain pending until the authoritative ACK path acknowledges the event |
| Terminal quarantine and forensic record | Durable dead-letter owner, normally `EventDeadLetterStore` | Invoke the supplied terminal callback and remove from Outbox only after durable quarantine succeeds |
| Host lifecycle and worker registry | EventBus / host composition | Support deterministic stop and dependency lifetime |

The worker must not create a second journal, retry database, dead-letter store, global sender, global singleton, or private event-ID namespace. It must not acknowledge an event merely because a sender callback returned success.

The sender, outbox, and terminal handler are injected. Construction must not perform implicit network discovery, load credentials from ambient locations, or mutate application configuration.

## 3. Public surface and compatibility

The public header is a declaration boundary. It must remain self-contained, include only the standard library and the EventBus contracts required by its signatures, and compile when included directly from an independent translation unit.

The public contract consists of:

- `DistributedOutboxRetrySnapshot`: a value snapshot of worker counters, health indicators, lifecycle state, and latency histograms.
- `DistributedOutboxRetryWorker::Sender`: the cancellation-aware sender callback.
- `DistributedOutboxRetryWorker::LegacySender`: the compatibility callback without cancellation/deadline parameters.
- `DistributedOutboxRetryWorker::Exhausted`: the terminal-failure/quarantine callback.
- Shared-ownership constructors for an owned `EventOutbox` and sender dependency lifetime.
- Deprecated reference-based constructors retained only for source compatibility during migration.
- `RequestStop`, `StopFor`, `Stop`, `Wake`, and `Snapshot`.

The worker is non-copyable and non-assignable. It must not expose internal mutexes, thread handles, journal records, mutable counters, or scheduling implementation details.

### 3.1 Sender callback

The preferred sender contract receives:

1. A const reference to the immutable logical `OutboxEvent` being attempted.
2. A writable, bounded diagnostic string for a failure reason.
3. A `std::stop_token` that is requested when the worker or current attempt is cancelled.
4. An absolute `std::chrono::steady_clock::time_point` deadline.

The callback returns true only when its documented local-send contract has succeeded. For the standard distributed sender path, this means the protected frame was accepted by the configured transport. It does **not** mean the remote consumer durably processed the event or that the sender received an application ACK.

The callback must:
- preserve the event ID, sequence, destination, topic, payload, and immutable event metadata;
- generate fresh single-use authentication proof material for every network attempt when required by the security provider;
- enforce the supplied cancellation token and absolute monotonic deadline through lock acquisition, authentication, frame protection, connection work, and transport write to the extent promised by its dependencies;
- return false for cancellation, timeout, authorization/security rejection, encoding failure, transport rejection, or any uncertain result;
- provide a bounded, non-secret diagnostic on failure;
- never acknowledge or delete the outbox event as a side effect of reporting transport success;
- avoid logging proofs, keys, plaintext payloads, or credentials.

A sender that cannot interrupt a blocking operation must document that limitation. The worker must not claim a hard upper bound on shutdown or attempt duration when the callback cannot honor cancellation.

### 3.2 Legacy sender

The legacy callback exists only to preserve existing call sites. It cannot observe cancellation or the deadline once invoked. Its adapter may check cancellation immediately before invocation, but cannot make a blocking legacy callback interruptible.

Legacy constructors that accept `EventOutbox&` do not transfer ownership. Their caller must keep the outbox alive until the worker has completely stopped and joined. These constructors are deprecated and must not be used for new production integrations.

New integrations must use shared ownership for the outbox and an explicit lifetime owner for every object captured by the sender or terminal callback. The opaque sender-lifetime token must own the full dependency bundle, not merely act as a non-null marker. The worker must retain it until no callback or worker operation can access those dependencies.

## 4. Construction invariants

Construction either produces a fully configured, running worker or fails synchronously with a documented exception. It must not leave a partially started thread or publish a usable object with invalid configuration.

Before the worker thread starts, validate:

- the outbox is non-null and its lifetime is owned for the worker's complete operation window;
- the sender callback is non-empty;
- the sender dependency-lifetime owner is non-null for shared-ownership construction;
- `EventRetryPolicy::Valid()` is true;
- acknowledgement timeout is strictly positive;
- polling interval is strictly positive and within supported scheduler bounds;
- all duration conversions and deadline arithmetic can be performed without signed overflow;
- the terminal callback, if supplied, is callable and follows the durable quarantine contract.

Invalid inputs must fail closed. Do not silently clamp invalid policy values into a different policy, interpret zero as infinite, or treat a missing callback as successful delivery.

Thread creation failure must propagate as construction failure and release all acquired resources. Once construction succeeds, the snapshot must report a coherent running state.

## 5. Delivery state model

The worker must reason about an outbox event as a durable state machine, not as a transient item in a local queue.

```text
Persisted pending event
        |
        v
Eligible by nextAttemptAt and not expired
        |
        v
Durably record attempt + ACK deadline + next retry time
        |
        v
Invoke sender with cancellation token and deadline
        |
        +---- transport accepted ----> remain pending for application ACK
        |                                  |
        |                                  +---- valid ACK ----> EventOutbox::Acknowledge
        |                                  |
        |                                  +---- ACK timeout/loss ----> eligible retry
        |
        +---- send failed/uncertain ---> persist retry time + diagnostic
        |
        +---- retry budget exhausted -> durable quarantine callback
                                           |
                                           +---- quarantine committed -> ACK/remove Outbox record
                                           |
                                           +---- quarantine failed -> retain/park event
```

The authoritative state remains in `EventOutbox`. In-memory worker counters and the current scan must never become the only record of whether an attempt occurred.

### 5.1 Eligibility

An event is eligible only when:
- it remains pending in the durable Outbox;
- it has not expired according to its persisted expiry contract;
- its persisted `nextAttemptAtUnixMs` is due;
- its retry budget has not been exhausted, unless the worker is performing terminal handling;
- no conflicting in-process attempt for the same event is already active.

The worker must not send expired events. Expiry is a durable Outbox concern and must preserve the Outbox's tombstone/idempotency-retention guarantees.

When several records are eligible, ordering must be deterministic. The default ordering is ascending event sequence, with stable event ID as a tie-breaker. The contract must state the ordering scope (for example, per Outbox or destination stream); it must not imply global ordering across independent peers/topics unless the Outbox sequence contract actually provides it.

The implementation must bound per-cycle work and retained temporary memory. A large Outbox must not require unbounded duplicate copies, unbounded callback concurrency, or a scan that prevents timely stop requests. If the underlying Outbox only exposes a full pending snapshot, the worker must still use a documented bounded strategy or the Outbox contract must evolve to expose bounded eligible pages.

### 5.2 Attempt persistence

Before invoking the sender, the worker must durably record:
- the incremented attempt count;
- the attempt start timestamp;
- the acknowledgement deadline;
- the next retry eligibility time derived from the ACK deadline and retry delay.

If the durable attempt record fails, the sender must not be invoked. The event remains recoverable, storage health becomes unhealthy, and the failure is observable.

Persisted timestamps use Unix epoch milliseconds because they must survive process restart. In-process operation deadlines and wait deadlines use `steady_clock`, never wall-clock time. Conversions must be overflow-checked and saturating only where the contract explicitly defines saturation. Negative, impossible, or internally inconsistent timestamps must be rejected by the Outbox recovery contract.

A crash after attempt persistence but before the sender call is safe: the record remains pending and becomes eligible according to its durable retry timestamp. A crash after transport acceptance but before a remote ACK is also safe under at-least-once semantics: the event may be sent again with the same identity.

### 5.3 Send result and acknowledgement

A true sender result increments the transport-accepted/sent counter and marks transport health according to the defined health policy. It does not call `EventOutbox::Acknowledge`.

The application ACK path must independently:
- authenticate and validate the acknowledgement;
- correlate event ID, sequence, peer, topic/partition, consumer and expected destination;
- reject stale, forged, mismatched, or cross-stream ACKs;
- acknowledge the matching Outbox event durably only after the receiver's processing commit is known to have succeeded.

The event remains pending while awaiting that ACK. The persisted acknowledgement deadline determines when it may be retried. Duplicate valid ACKs must be harmless according to the Outbox idempotency contract.

A false sender result includes ambiguous outcomes where the remote side may have received the event. Retrying must therefore preserve the same logical event identity and sequence. The receiver must deduplicate durably before repeating application effects.

## 6. Retry policy and backoff

The worker uses the injected `EventRetryPolicy`; it must not define a competing retry formula.

The policy must be validated once at construction and applied consistently to every eligible event. The retry delay is derived from the attempt number and stable event identity through the policy's jitter function. The implementation may impose the poll interval as a minimum scheduling granularity, but this must be documented and must not silently change the configured maximum retry budget.

The retry contract must guarantee:
- a finite, explicit maximum attempt count;
- bounded exponential delay;
- deterministic jitter for the same event identity and attempt when the policy promises it;
- no negative delay;
- overflow-safe conversion and timestamp addition;
- no tight retry loop after failure;
- persisted retry state that survives process restart;
- no reset of the attempt count except through an explicit operator-authorized Outbox redrive/reset operation.

On sender failure, persist the next retry timestamp and a bounded diagnostic. A failure to persist that retry state is a storage failure, not a successful retry schedule. The worker must expose this distinction and retain the event for recovery.

The worker must not use the system wall clock for elapsed-time measurement. Wall-clock changes may affect persisted Unix due times; the implementation should detect invalid clock values and document behavior under clock rollback/forward. Once an attempt begins, its timeout is measured against a monotonic clock.

## 7. Retry exhaustion and quarantine

When `retryAttempts` reaches `maxAttempts`, the worker must stop sending the event and enter terminal handling. It must not continue retrying forever or silently discard the record.

The `Exhausted` callback is an application-supplied bridge to the durable dead-letter owner. Its contract is:

- receive the complete immutable event and a bounded terminal reason;
- persist a durable dead-letter record, including event identity, destination/routing metadata, attempt count, failure classification, timestamp, and the permitted diagnostic context;
- apply the dead-letter store's payload classification, redaction, retention, and quota policy;
- be idempotent for the same event ID, because the process may crash after DLQ persistence but before Outbox acknowledgement;
- return true only after the dead-letter write has been durably committed and verified according to the store contract;
- return false or throw when durable quarantine cannot be confirmed.

Only after the callback reports durable success may the worker acknowledge/remove the Outbox record. If the callback fails, throws, or the Outbox ACK fails, the event must remain recoverable and must not be reported as quarantined successfully.

If no terminal callback is configured, the event must remain in the Outbox in an explicitly parked/non-eligible state. The parked state must be visible in diagnostics and operator tooling. It must not be repeatedly rescanned as an active retry or silently erased. An authorized operator may later redrive it through the Outbox's explicit retry-reset operation, which must preserve auditability and require a reason.

A successful DLQ write followed by an Outbox ACK failure can cause the terminal callback to run again after restart. Therefore DLQ insertion must be idempotent by event identity, and duplicate quarantine attempts must not create unbounded duplicate letters or duplicate external side effects.

## 8. Expiry, retention, and storage failures

The worker may request Outbox expiry maintenance as part of its cycle, but `EventOutbox` remains the authority for expiry, tombstones, compaction, and idempotency retention.

Storage operations include at least:
- expiry maintenance;
- pending/eligible record retrieval;
- durable attempt recording;
- retry scheduling after a failed/uncertain send;
- final Outbox acknowledgement after durable quarantine or a valid external ACK path;
- any explicit maintenance operation required by the Outbox contract.

A storage operation failure must:
- increment the relevant storage-failure metric;
- set storage health to unhealthy;
- avoid invoking a sender when attempt persistence failed;
- avoid claiming quarantine or retry scheduling when the corresponding durable write failed;
- retain enough state for restart/operator recovery;
- expose a bounded diagnostic through the host's diagnostics path without exposing payloads or secrets.

Storage health may return to healthy only after a successful operation that demonstrates the relevant storage path has recovered. A previous successful read must not mask a failed durable append.

The worker must not bypass EventOutbox's journal, compaction, tombstone, or retention policies. It must not delete journal files or invent a second recovery protocol.

## 9. Lifecycle and shutdown contract

The worker owns one background execution thread. It must have an explicit lifecycle with observable states: constructed/running, stop requested, stopped/joined. State transitions must be synchronized and idempotent.

### 9.1 RequestStop

`RequestStop()` is non-blocking and noexcept. It requests cancellation of the worker and active sender attempt, wakes the worker's wait, prevents new attempts from starting, and publishes the stopping state. It does not claim that the thread has already exited.

### 9.2 StopFor

`StopFor(timeout)` requests stop and waits for completion up to the supplied duration:
- a negative timeout is invalid and returns false without pretending to stop successfully;
- zero is a non-blocking completion check after requesting stop;
- a finite timeout uses one absolute steady-clock deadline for lock acquisition and worker completion;
- the maximum duration means an unbounded wait;
- a timeout returns false while preserving the stop request, allowing the caller to release a blocked dependency and call again;
- a call from the worker thread must not self-join and must report non-completion/reentrancy deterministically;
- concurrent callers must serialize join ownership and never join the same thread twice.

The method returns true only when the worker has completed and its thread has been joined or is no longer joinable.

### 9.3 Stop and destructor

`Stop()` is the explicit blocking stop operation. It requests cancellation and waits for the worker to finish, except when invoked reentrantly from the worker thread, where it must request stop without self-joining.

The destructor performs best-effort non-throwing cleanup. Owners that need a bounded shutdown result must call `StopFor` before destruction. A destructor must not release callback dependencies while a worker thread can still access them.

The worker must not detach a thread that continues to access the destroyed worker object. If a timeout occurs, ownership of the worker and all dependencies must remain alive until a later successful join. Reentrant destruction from inside a callback must be prevented by the ownership architecture or handled through a safe shared-state design; a raw `this` capture that can outlive the object is forbidden.

### 9.4 Wake

`Wake()` is a hint that new work may be available. It must wake the polling wait without changing durable event state, bypassing eligibility, or forcing a retry before its due time. It is safe to call concurrently with stop and snapshot operations.

### 9.5 EventBus integration

When managed by `EventBus`, the bus must retain the worker and its complete dependency bundle until shutdown completes. Bus shutdown must:
1. stop accepting new worker registrations;
2. request cancellation of every registered retry worker;
3. wait for each worker under the caller's shared shutdown deadline;
4. report timeout/reentrancy/failure through the bus shutdown result;
5. retain ownership of workers that have not completed;
6. release the worker and dependency bundle only after successful completion/join.

A worker timeout must not be converted into a successful EventBus shutdown. The host must be able to release or repair a blocked sender and retry shutdown.

## 10. Concurrency and synchronization

The class must document thread-safety for each public operation.

- `RequestStop`, `Wake`, and `Snapshot` must be safe concurrently.
- Multiple `StopFor`/ `Stop` callers must not race the thread join.
- Only one worker execution loop may mutate the active attempt sequence.
- A given event must not be sent concurrently by two attempts from the same worker.
- External ACK processing may race with retry scheduling; Outbox operations must serialize durable transitions and the worker must tolerate an event disappearing between snapshot and update without resurrecting it.
- No internal mutex may be held while invoking sender or terminal callbacks, performing blocking network I/O, or waiting for thread completion.
- Callback exceptions must be contained at the worker boundary and translated into failure diagnostics.
- Lock ordering must be fixed. No code path may acquire lifecycle/join locks in an order that can deadlock with snapshot or callback reentrancy.
- Metrics snapshots must be internally coherent enough for diagnostics and must not expose references to mutable internal state.

The sender callback may call `RequestStop`, `Stop`, `Wake`, or `Snapshot` reentrantly where their documented semantics permit. It must not be able to deadlock the worker by synchronously joining itself.

The worker must not spawn an unbounded thread per event or per retry. Deadline enforcement must use bounded, owned resources and must not leak watcher threads after a callback returns or cancellation occurs.

## 11. Observability contract

`Snapshot()` returns a point-in-time value copy. It must be noexcept and safe during normal operation and shutdown.

| Snapshot field | Required meaning |
|---|---|
| `attempts` | Number of attempts durably recorded before sender invocation |
| `sent` | Number of sender calls that reported transport acceptance, not remote ACKs |
| `sendFailures` | Number of sender calls that failed, timed out, were cancelled as failed attempts, or threw |
| `exhausted` | Number of events that reached the configured retry budget |
| `quarantined` | Number of events whose durable terminal handling and Outbox removal completed |
| `storageFailures` | Number of failed durable Outbox operations |
| `running` | Worker loop is active and has not completed |
| `stopping` | Stop has been requested |
| `storageHealthy` | Most recent relevant durable storage operations are healthy |
| `transportHealthy` | Most recent sender outcome is healthy under the documented policy |
| `retryLatency` | Monotonic duration distribution for sender attempts |
| `storageLatency` | Monotonic duration distribution for measured Outbox operations |

Counter semantics must be monotonic for the worker lifetime and must not wrap silently. If a counter reaches its maximum, saturate or report overflow according to one documented policy. A counter must not be incremented before the event it describes has actually occurred.

The worker must distinguish:
- attempt recorded from attempt invoked;
- transport accepted from remotely processed;
- retry scheduled from retry persistence failed;
- exhausted from quarantined;
- stop requested from stopped/joined.

Diagnostics must be bounded and must not include raw payload bytes, proofs, cryptographic keys, credentials, or unrestricted callback-controlled strings. Health indicators must describe observed state, not optimistic configuration.

## 12. Security and data handling

Outbox records and callback diagnostics may contain tenant, workspace, project, routing, trace, and payload data. The worker must treat all such data as potentially sensitive.

Requirements:
- preserve the Outbox's classification and payload-redaction policy;
- do not copy payloads into logs, metrics labels, exception text, or unbounded diagnostic buffers;
- never log proof material, encryption keys, authentication tags, or decrypted frame contents;
- bound error strings and any externally supplied terminal reason before persistence/export;
- do not treat destination peer/topic strings as trusted authorization decisions;
- delegate authentication, authorization, encryption, integrity and replay protection to the configured distributed security contracts;
- avoid exposing event contents through snapshot or diagnostic APIs;
- ensure captured callback dependencies are destroyed only after the worker has stopped and joined.

The worker itself is not a cryptographic boundary. It must not implement cryptographic primitives or downgrade the security policy chosen by the host.

## 13. Performance and resource requirements

The worker is a background reliability service and must not starve the EventBus or application runtime.

It must provide:
- bounded polling/wakeup behavior;
- bounded per-cycle work and temporary memory;
- deterministic ordering for the chosen scan/page;
- no busy loop when there are no eligible events;
- no retry storm when a destination is unavailable;
- finite concurrency, preferably one in-flight send per worker unless a future explicit partitioned-concurrency contract proves ordering and Outbox transition safety;
- bounded callback execution through cancellation/deadline contracts;
- measurable retry and storage latency;
- no unnecessary journal rewrite per scan or successful send;
- predictable shutdown latency within the sender's actual cancellation capabilities.

Any future parallel-send design must explicitly define per-peer/topic ordering, duplicate attempt exclusion, fairness, storage compare-and-update semantics, cancellation, and bounded concurrency. It must not be introduced by simply spawning multiple threads over the same pending snapshot.

## 14. Integration with distributed EventBus components

The intended outbound path is:

```text
Application / EventBus producer
       |
       v
EventOutbox::Append (durable acceptance)
       |
       v
DistributedOutboxRetryWorker
       |
       v
Injected sender (typically Distributed::SendOutboxEvent)
       |
       v
Distributed::Node -> SecurityProvider -> Transport
       |
       v
Remote receiver -> durable deduplication / processing commit
       |
       v
Authenticated processing acknowledgement
       |
       v
ACK handler -> EventOutbox::Acknowledge
```

The standard sender adapter must preserve the complete Outbox event envelope and use the node's cancellation-aware send overload. It must create a fresh authentication proof per attempt and respect the transport's documented capability boundary. A successful TCP write is not proof of remote processing.

The receiver must durably commit the processed event identity and receive sequence before emitting a processed acknowledgement. Duplicate deliveries must be recognized from durable peer state and acknowledged as duplicates without repeating the committed application effect.

The worker must not own inbound TCP listening or accepted-session lifecycle. The current TCP transport is a client transport; deployments needing inbound connections must provide the separately owned ingress service described by the EventBus distributed transport contract.

## 15. Configuration and operational guidance

The host must choose values based on the expected event volume, destination latency, retry budget, storage durability, and shutdown budget.

- **Retry policy:** set a finite max-attempt count and bounded backoff; choose jitter to avoid synchronized retry waves.
- **ACK timeout:** greater than normal end-to-end transport send latency and consistent with the remote processing/ACK budget. Do not confuse transport write completion with ACK arrival.
- **Poll interval:** small enough for acceptable due-time precision but large enough to avoid idle wake churn. `Wake()` may reduce latency after append/ACK changes.
- **Outbox storage:** use a durable path with appropriate OS permissions, backup, free-space monitoring, and recovery procedures.
- **Dead-letter storage:** use a separate durable owner with explicit quota, retention, payload classification and audit policy.
- **Shutdown:** budget time for cooperative cancellation and transport closure; a legacy sender may block beyond the requested timeout.
- **Security:** provision peer identities, keys and topic allowlists through the host's approved secret-management path; never commit secrets.
- **Clock:** keep hosts synchronized because persisted retry eligibility uses Unix timestamps; use monotonic time for all in-process deadlines.

Operators need visibility into pending count/age, due and parked events, attempts, oldest ACK deadline, storage health, transport health, terminal quarantine outcomes, and redrive history. The worker snapshot is only one input to that operational view; Outbox and DLQ metrics remain authoritative for their respective stores.

## 16. Failure matrix

| Failure point | Required result | Recovery owner |
|---|---|---|
| Invalid constructor arguments | Construction fails before thread publication | Host/configuration |
| Thread creation failure | No partially running worker or leaked dependency | Constructor |
| Outbox expiry/read failure | No sender call based on untrusted/incomplete state; storage unhealthy | Outbox/host |
| Attempt persistence failure | Do not invoke sender; keep event recoverable | Outbox |
| Sender returns false | Persist bounded reason and next retry time | Worker + Outbox |
| Sender throws | Convert to failed attempt; preserve event | Worker |
| Sender ignores cancellation | StopFor may time out; retain worker/dependencies | Host/transport |
| Sender returns true, ACK is lost | Keep event pending until ACK deadline; retry same identity | ACK handler + worker |
| ACK arrives while worker scans | Durable ACK wins; worker must not recreate the record | Outbox |
| Retry budget exhausted, DLQ succeeds | ACK/remove Outbox only after durable DLQ success | DLQ + Outbox |
| Retry budget exhausted, DLQ fails | Keep event parked/recoverable; report failure | DLQ/operator |
| DLQ succeeds, Outbox ACK fails | Retry idempotent quarantine; do not lose either record | DLQ + Outbox |
| Process crashes after attempt record | Recover persisted attempt and retry eligibility | Outbox |
| Process crashes after transport send | Retry same event unless valid ACK was durably committed | Outbox + receiver dedup |
| Wall clock moves | Do not corrupt timestamps or monotonic deadlines | Host clock + worker |
| Stop requested while idle | Wake promptly and exit | Worker |
| Stop requested during cooperative send | Propagate token and join within actual callback behavior | Sender/transport |
| Stop requested during legacy blocking send | Return timeout when budget expires; keep ownership | Host |

## 17. Required verification and acceptance criteria

The implementation is conformant only when the following behaviors are covered by executable tests. Tests must use temporary journals and deterministic fake senders/transports; timing tests must use generous bounded tolerances and synchronization primitives rather than fragile sleeps wherever possible.

### API and construction
- Direct inclusion of the public header in an otherwise minimal C++20 translation unit.
- Shared-ownership constructor rejects null outbox, null dependency owner, empty sender, invalid retry policy, non-positive ACK timeout, and non-positive poll interval.
- Legacy constructors remain source-compatible and are explicitly deprecated.
- Constructor failure never leaves a live worker thread.
- Copy and assignment are rejected at compile time.

### Durable retry and recovery
- Failed send increments attempt metadata and persists error/retry timestamp.
- Reopening the Outbox restores attempts, last error, ACK deadline and next retry time.
- A due event retries with the same event ID, sequence and immutable payload.
- A future-due event is not sent early.
- Expired events are not sent.
- Attempt persistence failure prevents sender invocation.
- Retry scheduling failure is visible as storage failure and does not claim a successful schedule.
- A successful sender result does not acknowledge the Outbox record.
- A valid external ACK removes the pending event durably and remains idempotent across restart.
- Crash-window simulations cover attempt-record-before-send and send-before-ACK.

### Policy and terminal handling
- Maximum attempts are enforced exactly.
- Jitter/backoff is deterministic where specified and remains within configured bounds.
- Exhausted callback success occurs only after durable DLQ insertion and then Outbox acknowledgement.
- Callback false, exception, duplicate invocation, and Outbox ACK failure preserve recoverability.
- Missing terminal callback parks the event without repeated network sends.
- Explicit operator redrive resets retry state only through the Outbox API and records the reason.

### Cancellation, lifecycle and concurrency
- RequestStop wakes an idle worker.
- StopFor zero, finite, maximum and negative timeout semantics are verified.
- A cooperative sender observes cancellation and the absolute deadline.
- A legacy blocking sender causes a bounded StopFor timeout without use-after-free; a later call can join after release.
- Reentrant stop from the sender does not self-join or deadlock.
- Concurrent Snapshot/Wake/RequestStop/StopFor calls are race-free.
- Concurrent ACK and retry transitions never resurrect an acknowledged event.
- EventBus shutdown retains ownership after timeout and releases dependencies only after successful stop/join.
- No detached thread accesses a destroyed worker or callback dependency.

### Security, diagnostics and performance
- Callback exception text and terminal reasons are bounded.
- No payload, proof, key, or credential is emitted in diagnostics.
- Snapshot field semantics and health transitions are asserted.
- Counter saturation/overflow behavior is tested.
- Large Outbox scans respect documented work/memory bounds.
- Idle polling does not busy-spin.
- ThreadSanitizer and AddressSanitizer profiles are used where supported; stress tests exercise repeated start/stop, ACK races and storage failures.
- Benchmarks report retry latency and storage overhead under representative Outbox sizes without turning benchmark values into universal guarantees.

The dedicated test target is `DistributedOutboxRetryWorkerTests`, registered by `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt` when EventBus tests are enabled. Related coverage belongs in Outbox, distributed sender, reliability, process integration, and EventBus lifecycle tests. A test target being registered is not evidence that it was executed or passed.

## 18. Build, packaging and public-header requirements

The worker implementation is part of `GPlatformLevel1EventBus` and must remain compiled as C++20 with the EventBus target's thread dependency. The public header is installed with the EventBus include tree; consumers must not need a source-tree-relative include or private implementation path.

The implementation must preserve:
- the existing public include spelling;
- the `GPlatform::Events` namespace and public type names;
- the EventBus target's declared C++20 requirement;
- the established EventBus install/export boundary;
- source compatibility for deprecated legacy overloads until a separately versioned removal decision is approved.

Changes to callback signatures, snapshot fields, constructor overload resolution, or shutdown semantics are public API changes and require compatibility review and tests. Do not add dependencies on higher architecture levels or platform-specific networking headers to this public header.

## 19. Non-goals

The worker must not:
- provide exactly-once delivery guarantees;
- implement a message broker, cluster coordinator, or subscription registry;
- own event serialization schemas or mutate event payloads;
- implement network transport, TCP listener, TLS, or cryptographic algorithms;
- decide business-level retryability without the configured policy/host contract;
- execute application business logic;
- silently drop exhausted, expired, or storage-failed events;
- treat transport success as processing acknowledgement;
- create a parallel journal or dead-letter implementation;
- expose an administrative redrive UI;
- perform unbounded concurrent sends or retain unbounded event copies.

## 20. Definition of done

The worker is production-ready only when its public contract is stable, its dependency ownership is explicit, its retry and ACK semantics are unambiguous, all durable transitions are recoverable, cancellation and shutdown behavior are honest about callback capabilities, terminal handling is idempotent and auditable, resource use is bounded, security boundaries are preserved, and the acceptance matrix is executed on supported build profiles.

The decisive invariant is:

**An event accepted into the durable Outbox must remain recoverable until a valid durable processing acknowledgement removes it, or until a durable terminal quarantine operation succeeds and the Outbox removal is committed.**

Every retry must preserve the original logical event identity. Every failure must leave an observable, recoverable state. No local send result may be mistaken for proof of remote processing.
