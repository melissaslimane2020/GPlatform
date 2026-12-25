# DistributedOutboxRetryWorker Implementation Specification

> **Document type:** Normative implementation, reliability, lifecycle, and verification specification  
> **Implementation unit:** `src/DistributedOutboxRetryWorker.cpp`  
> **Public contract:** `include/GPlatform/Events/DistributedOutboxRetryWorker.hpp`  
> **Public API companion:** `include/GPlatform/Events/DistributedOutboxRetryWorker.hpp.md`  
> **Owner:** Level 1 — Foundation / EventBus  
> **Namespace:** `GPlatform::Events`  
> **Primary type:** `DistributedOutboxRetryWorker`  
> **Durable state owner:** `EventOutbox`

## 1. Purpose and normative status

`DistributedOutboxRetryWorker.cpp` must implement the single background coordinator responsible for retrying eligible distributed events that have already been committed to an `EventOutbox`.

Its job is to connect three independently owned responsibilities:

1. The durable local delivery intent and retry metadata owned by `EventOutbox`.
2. The retry budget and backoff policy owned by `EventRetryPolicy`.
3. The actual network-send operation supplied by the distributed sender integration.

The worker coordinates these contracts. It is not a second outbox, journal, retry database, network transport, peer registry, acknowledgement processor, event receiver, or dead-letter store.

This document specifies **what a production-quality implementation must guarantee**. It is not a statement that every guarantee is already implemented or verified by the current source. A declaration, metric, test case, or documentation statement is not proof of runtime conformance. Every guarantee below requires matching implementation and executed verification.

The delivery guarantee is **durable at-least-once delivery**, subject to the durability guarantees of the Outbox, transport, receiver, and acknowledgement path. The worker must never claim exactly-once delivery. A timeout, lost acknowledgement, crash, or uncertain transport result can cause a duplicate send. Stable event identity and durable receiver-side deduplication are therefore mandatory.

## 2. Architectural ownership

The worker is a Level 1 Foundation service. It must remain independent of project, scene, game-runtime, editor, and application-specific domain models.

| Concern | Authoritative owner | Worker contract |
|---|---|---|
| Pending event records, retry metadata, expiry, tombstones, journal recovery | `EventOutbox` | Read pending records and request durable transitions |
| Retry budget, exponential backoff, deterministic jitter | `EventRetryPolicy` | Apply the supplied validated policy without inventing a second formula |
| Event ID, sequence, destination and immutable event data | `OutboxEvent` / EventBus | Preserve the same logical event across all attempts |
| Envelope and frame encoding | Distributed protocol / sender | Pass the event to the injected sender; do not encode a competing protocol |
| Authentication, authorization and frame protection | Distributed security provider | Never bypass sender security |
| Socket and transport I/O | Injected transport | Never create hidden sockets or reconnect managers |
| Remote deduplication and processed state | Receiver / peer-state store | Never infer remote processing from a local send result |
| ACK validation and correlation | Distributed acknowledgement integration | Leave the event pending until the authoritative ACK path commits it |
| Durable terminal quarantine | Event dead-letter owner, normally `EventDeadLetterStore` | Invoke the supplied quarantine callback and acknowledge only after its durable success |
| Worker registry and host shutdown order | EventBus / host composition | Expose deterministic stop and dependency-lifetime behavior |

The worker must not:

- Create a second journal, retry queue, persistence format, event identity namespace, dead-letter database, peer-state store, or global sender.
- Depend on Level 2 or higher-level systems.
- Own application business decisions or mutate event payloads.
- Treat a successful local transport write as a remote processing acknowledgement.
- Delete, acknowledge, or silently discard an event after a send failure.
- Retain references to callback dependencies beyond their explicitly owned lifetime.

## 3. Public API and construction contract

The public declarations live in `DistributedOutboxRetryWorker.hpp`. The implementation must honor that header as the sole public contract.

### 3.1 Sender callback

The preferred `Sender` callback receives:

- The immutable `OutboxEvent` for the current attempt.
- A diagnostic output string.
- A `std::stop_token` for worker/attempt cancellation.
- An absolute `std::chrono::steady_clock::time_point` deadline.

A return value of `true` means only that the sender's documented local-send operation succeeded. For the standard distributed sender, this means the protected frame was accepted by the configured transport. It does **not** mean the remote consumer committed processing.

A sender must preserve event ID, sequence, destination peer, destination topic, schema version, routing metadata, idempotency key, trace context, classification, and payload. It must not allocate a new logical event identity for a retry.

A sender must enforce cancellation and the monotonic deadline through every cancellable stage it owns: serialization, authentication, frame protection, send-gate acquisition, connection work, and transport write. If a dependency cannot be interrupted, the sender must expose that limitation and the worker must not promise a hard shutdown bound that cannot be met.

On failure, the sender must return `false` and provide a bounded, non-secret diagnostic. It must not log authentication proofs, keys, credentials, or unrestricted payload data.

### 3.2 Legacy sender

`LegacySender` is a compatibility bridge only. It has no cancellation token or deadline. The adapter may reject an invocation when cancellation is already requested, but it cannot interrupt a legacy callback after that callback begins.

Legacy reference-based construction with `EventOutbox&` is non-owning. The caller must keep the Outbox alive until the worker has fully stopped and its thread has been joined. New integrations must use the shared-ownership constructor.

### 3.3 Shared dependency lifetime

The shared constructor must retain:

- A non-null `std::shared_ptr<EventOutbox>`.
- A non-null lifetime owner for the complete sender dependency bundle.
- The sender callback.
- The optional terminal/quarantine callback.

The sender-lifetime token must own the objects captured or referenced by those callbacks. A non-null token that does not actually own the dependencies is insufficient.

The worker must release these owners only after its execution thread has stopped and no callback can still access them.

### 3.4 Constructor invariants

Construction must either return a fully initialized worker with a valid worker thread or fail synchronously. Validate before publishing a running instance:

- Outbox and sender are valid.
- Shared ownership and sender dependency lifetime are present for the shared constructor.
- `EventRetryPolicy::Valid()` is true.
- ACK timeout is strictly positive.
- Poll interval is strictly positive and within supported scheduler bounds.
- Timestamp conversions and deadline arithmetic cannot overflow.
- Callback contracts are valid.

Invalid configuration must fail closed with a documented exception. Do not silently turn invalid values into a different retry policy, treat zero as infinite, or interpret an empty sender as successful delivery.

If thread creation fails, construction must propagate the failure and release every acquired resource. The object must never escape in a partially running state.

## 4. Durable delivery state machine

The Outbox is the authoritative state store. Worker-local memory is only an execution aid.

```text
Durable pending event
       |
       v
Check expiry, retry budget and nextAttemptAt
       |
       +---- expired ----------------> durable Outbox expiry/tombstone
       |
       +---- retry budget exhausted -> durable quarantine callback
       |                                  |
       |                                  +-- committed -> Outbox acknowledge
       |                                  |
       |                                  +-- failed ---> retain/park event
       |
       v
Durably RecordAttempt(attempt, ACK deadline, next retry time)
       |
       +---- persistence failed ------> do not invoke sender
       |
       v
Invoke injected sender with stop token + steady-clock deadline
       |
       +---- local send accepted -----> keep event pending for application ACK
       |                                  |
       |                                  +-- valid ACK -> durable Outbox acknowledge
       |                                  |
       |                                  +-- ACK lost/expired -> eligible retry
       |
       +---- send failed/uncertain ---> persist retry time + diagnostic
```

### 4.1 Eligibility

An event may be sent only when all of the following hold:

1. It is still pending in the durable Outbox.
2. It has not expired under its persisted expiry contract.
3. Its persisted `nextAttemptAtUnixMs` is due.
4. Its retry budget has not been exhausted, except while terminal handling is being performed.
5. No other active attempt in this worker instance owns the same event.

The default scan order must be deterministic: ascending Outbox sequence, then stable event ID as a tie-breaker. The documented ordering scope must be explicit. This ordering does not imply global ordering across unrelated Outboxes, peers, or topics.

The worker must check its stop token between records and between potentially long stages. A large pending set must not make shutdown unresponsive. The implementation must bound the number of records retained for one cycle and must not create unbounded callback concurrency.

If `EventOutbox::Pending()` returns a complete snapshot, the worker must account for the memory and latency cost of that snapshot. A future paged/eligible-query Outbox API may be required for very large deployments; this worker must not hide that scalability boundary.

### 4.2 Expiry

Expiry is an Outbox state transition, not a sender failure. The worker may ask the Outbox to expire records using the current Unix timestamp, but it must not send an event whose expiry has passed.

Expiry must preserve the Outbox's durable tombstone and idempotency-retention rules. An expired event must not be reintroduced as a new event merely because it was removed from the pending set.

A failure to persist expiry/compaction state must be visible as a storage-health failure. It must not be reported as successful delivery.

### 4.3 Attempt persistence before sending

Before calling the sender, the worker must durably record the attempt through `EventOutbox::RecordAttempt`. The record must include:

- Incremented retry-attempt count.
- Attempt-start Unix timestamp in milliseconds.
- ACK deadline Unix timestamp in milliseconds.
- Next retry eligibility Unix timestamp in milliseconds.

If that operation fails, the sender must not run. The event remains recoverable, the storage-health indicator becomes unhealthy, and the storage failure counter increases.

This ordering closes the crash window in which a sender could be invoked without a durable attempt record. A crash after attempt persistence but before the actual send may delay the next attempt, but it must not lose the event.

### 4.4 Local send success is not ACK

A successful sender callback must increment the local-send success metric and leave the Outbox record pending. It must not call `EventOutbox::Acknowledge`.

The independent ACK integration must authenticate and validate the processing acknowledgement, then correlate at least:

- Event ID.
- Event sequence.
- Expected peer and destination.
- Topic and partition where applicable.
- Consumer identity and acknowledgement kind.

Only a valid acknowledgement proving the receiver's durable processing commit may cause the authoritative Outbox acknowledgement.

Duplicate valid ACKs must be harmless. Forged, stale, mismatched, cross-peer, cross-topic, or out-of-order ACKs must not remove an event.

A transport failure can be ambiguous: the remote peer may have received the event even when the sender reports failure. Every retry must therefore reuse the same logical event ID and sequence. Receiver-side deduplication must be durable and must protect application side effects.

## 5. Retry policy and time model

### 5.1 Policy source

The worker must use the injected `EventRetryPolicy`. It must not implement a second exponential-backoff formula.

For each attempt, the delay must be derived from the policy's jittered delay function using the attempt number and stable event identity. The poll interval may be used as a minimum scheduling granularity, but that behavior must be explicit and must not alter the configured maximum-attempt budget.

The policy must provide:

- A finite, positive maximum-attempt count.
- A non-negative initial delay.
- A maximum delay not smaller than the initial delay.
- A finite multiplier of at least one.
- A finite jitter ratio in its supported range.
- Bounded delay values and deterministic jitter for the same event/attempt when promised by the policy.

### 5.2 Attempt numbering

The first send is attempt 1. The attempt count must be incremented durably before invoking the sender. The worker must not reset the attempt count automatically after a successful local send, process restart, or transient transport recovery.

A reset is an explicit operator-authorized Outbox operation, such as `EventOutbox::ResetRetry`, and must leave an auditable reason in the persisted state.

Once the persisted count reaches `maxAttempts`, the worker must not invoke the sender again for that event. It must enter terminal handling.

### 5.3 Wall clock versus monotonic clock

Persisted timestamps use Unix epoch milliseconds because they must survive process restart. Elapsed durations, callback deadlines, wait deadlines, and stop timeouts use `std::chrono::steady_clock`.

The implementation must never use wall-clock subtraction to measure callback execution time or shutdown duration.

All conversions and additions must be overflow-checked. Invalid negative timestamps, impossible ACK deadlines, and inconsistent retry timestamps must be rejected by the persistence contract. Saturation to the maximum timestamp is permitted only for an explicitly documented parked/terminal state, not as a silent substitute for arithmetic failure.

A system-clock jump may change when a persisted retry becomes due. The implementation must document that behavior and must continue to use monotonic time for in-process deadlines.

### 5.4 Scheduling after send outcomes

Before a send, the persisted next-attempt time must account for the ACK deadline and retry delay. This ensures a locally accepted event is not resent before its ACK window expires.

When the sender fails or returns an uncertain result, the worker must persist a retry time based on the failure time plus the policy delay. It must also persist a bounded diagnostic. A failure to persist that schedule is a storage failure; it is not a successfully scheduled retry.

A successful local send leaves the previously persisted ACK-based retry time intact. Only the independent ACK path removes the event.

## 6. Retry exhaustion and durable quarantine

Retry exhaustion is a terminal transition, not permission to drop an event or retry forever.

The optional `Exhausted` callback is the bridge to the authoritative durable dead-letter owner. It must:

- Receive the original event and a bounded terminal reason.
- Persist event identity, destination, sequence, attempt count, failure classification, timestamp, and permitted diagnostic context.
- Apply dead-letter payload classification, redaction, retention, and quota rules.
- Be idempotent for the same event ID.
- Return `true` only after the dead-letter record is durably committed.

The worker may acknowledge/remove the Outbox record only after the callback confirms durable quarantine. If quarantine fails, throws, or is unavailable, the event must remain recoverable and must be parked from automatic hot-loop retries until an explicit operator redrive or repair action occurs.

If the dead-letter write succeeds but the subsequent Outbox acknowledgement fails, the event can be presented to the callback again after recovery. Therefore callback idempotency is mandatory. The worker must not assume the two independent stores share an atomic transaction.

When no terminal callback is configured, the worker must park the exhausted event durably rather than deleting it or continuing rapid retries. The parked state must remain visible to diagnostics and operator tooling.

## 7. Worker thread, synchronization and callback rules

### 7.1 Single-worker execution

One worker instance must process at most one sender callback at a time unless a future API explicitly introduces bounded parallelism, per-destination ordering, and durable per-event attempt ownership.

The implementation must not allow two simultaneous attempts for the same event. Multiple worker instances sharing one Outbox require an explicit cross-worker lease/claim contract; an in-process mutex is not sufficient for cross-process exclusivity.

### 7.2 Lock discipline

The worker's internal mutex protects only its lifecycle state and metric snapshot. It must not be held while:

- Calling the sender.
- Calling the terminal/quarantine callback.
- Performing Outbox journal I/O.
- Performing network or security operations.
- Waiting for a callback or another subsystem.

No user-supplied callback may run while an internal worker lock is held. This prevents callback reentrancy from deadlocking the worker and avoids holding a lifecycle lock across unbounded external work.

Metrics must be updated under a consistent synchronization policy. Snapshot readers must observe a coherent value snapshot and must never receive references to mutable internal storage.

### 7.3 Callback exception containment

The worker thread must be `noexcept` at its thread entry boundary. Exceptions from sender and terminal callbacks must be caught and translated into structured failure outcomes.

A thrown sender exception is a failed/uncertain attempt. It must not terminate the process or silently mark the event as sent.

A thrown terminal callback is a quarantine failure. It must not cause Outbox acknowledgement.

Allocation failures or unexpected internal exceptions must be contained at the thread boundary, recorded where possible, and must result in a safe stopped/unhealthy state. No exception may escape the thread entry function.

### 7.4 Reentrancy

Callbacks may request cancellation or wake-up. The worker must not deadlock if a callback invokes `RequestStop()` or the non-blocking self-stop path.

A worker thread must never attempt to join itself. A bounded stop invoked from the worker thread must report that joining cannot be completed from that context.

Destroying the worker object from inside its own callback is not a supported lifecycle pattern. The host must retain the worker's owning handle until an external owner has completed stop and join.

## 8. Lifecycle and shutdown semantics

The worker lifecycle must have explicit, observable states equivalent to:

```text
Constructing -> Running -> StopRequested -> Stopped
                    |             |
                    +-------------+-> callback observes cancellation
```

### 8.1 `RequestStop()`

- Must be non-blocking and idempotent.
- Must request the worker stop token.
- Must make the active sender's cancellation token become requested.
- Must wake the polling wait immediately.
- Must not join the worker thread or wait for external I/O.

### 8.2 `Wake()`

Must notify the worker that Outbox state may have changed. It must not mutate Outbox state or bypass eligibility, expiry, retry-budget, or persistence checks.

### 8.3 `StopFor(timeout)`

- Negative timeout must be rejected without blocking.
- Zero timeout must perform a non-blocking stop/join attempt.
- Finite timeout must use a monotonic deadline.
- Maximum timeout may mean wait without a deadline.
- A timeout must return promptly with the worker still safely owned and able to finish later.
- It must never detach a still-running worker merely to satisfy the timeout.
- It must never join itself.
- Once it reports success, the worker thread must be joined and no callback may still be executing.

The timeout bounds the caller's wait only when the active sender and all dependencies honor cancellation. A legacy sender may block beyond the requested timeout; the method must report timeout rather than claim that the callback was interrupted.

### 8.4 `Stop()` and destructor

`Stop()` must request stop and complete the join for an external caller. The destructor must enforce the same safe lifetime rule: no worker thread may outlive the object whose members it accesses.

The destructor must not detach a thread that still references the worker. Host shutdown must retain the worker and its dependency bundle until the worker is fully stopped.

### 8.5 EventBus integration

When owned by `EventBus`, the worker must be registered with the EventBus lifecycle owner. EventBus shutdown must:

1. Stop accepting new worker registrations.
2. Request stop on every owned retry worker.
3. Allow active cancellation-aware sender callbacks to exit.
4. Join each worker within the host's shutdown policy.
5. Release sender dependencies and Outbox ownership only after all workers have stopped.

A timed-out EventBus shutdown must retain the worker and dependencies so a later shutdown attempt can complete safely. It must not destroy a live worker or release callback dependencies early.

## 9. Failure handling matrix

| Failure | Required worker behavior | Durable event outcome |
|---|---|---|
| Invalid constructor configuration | Throw before publishing a running worker | No event state changed |
| Worker thread creation failure | Propagate construction failure; release resources | Existing Outbox state unchanged |
| Outbox expiry persistence failure | Mark storage unhealthy; do not send expired event | Event remains subject to Outbox recovery |
| Pending scan/read failure | Mark storage unhealthy; do not invent an empty-success result | Existing records remain authoritative |
| `RecordAttempt` failure | Do not call sender; increment storage failure | Event remains pending |
| Sender returns false | Persist retry time and bounded diagnostic | Event remains pending |
| Sender throws | Convert to failed/uncertain send and persist retry | Event remains pending |
| Sender exceeds deadline | Request attempt cancellation; treat outcome as uncertain | Event remains pending |
| Stop requested before send | Skip sender invocation | Event remains pending |
| ACK is lost or invalid | Do not acknowledge | Event remains pending and may retry |
| Retry budget exhausted | Invoke terminal callback once per handling pass | No send after budget exhaustion |
| Terminal callback returns false/throws | Do not acknowledge; park safely | Event remains recoverable |
| Terminal callback succeeds, Outbox ACK fails | Preserve idempotent retry of quarantine operation | Event may remain pending until repaired |
| Outbox retry scheduling fails | Mark storage unhealthy and expose failure | Event remains pending; do not claim scheduled |
| Callback requests self-stop | Request cancellation without self-join | Worker exits after callback returns |
| External stop timeout | Return timeout without detach/destruction | Worker remains owned until later join |

A boolean result must never conflate transport success, remote processing success, durable quarantine, and durable Outbox acknowledgement. Those are separate state transitions.

## 10. Diagnostics and metrics

`DistributedOutboxRetrySnapshot` must be a read-only snapshot. Counters and health flags must have stable, documented meanings.

| Snapshot field | Meaning |
|---|---|
| `attempts` | Number of attempts durably recorded before sender invocation |
| `sent` | Number of sender callbacks that reported local transport acceptance |
| `sendFailures` | Number of failed, rejected, thrown, cancelled, or deadline-exceeded send attempts |
| `exhausted` | Number of events observed at the retry budget boundary |
| `quarantined` | Number of events whose terminal callback and Outbox acknowledgement completed successfully |
| `storageFailures` | Number of failed durable Outbox operations observed by the worker |
| `running` | Worker thread is executing or waiting |
| `stopping` | Stop has been requested |
| `storageHealthy` | Most recent relevant Outbox persistence operations are healthy |
| `transportHealthy` | Most recent sender outcome indicates transport health |
| `retryLatency` | Distribution of sender callback elapsed time measured monotonically |
| `storageLatency` | Distribution of Outbox persistence operation elapsed time measured monotonically |

Health flags describe the most recent relevant observation, not a guarantee that every peer or every historical operation is healthy. Counters must not wrap silently; saturation or explicit overflow handling is required.

Diagnostics must include enough context to correlate an event, attempt, destination and failure category, but must not expose payload contents, credentials, proof material, private keys, or unrestricted tenant data.

## 11. Security and data safety

The worker is a coordinator and must preserve the security decisions made by the distributed sender and Outbox.

- Never bypass authentication, authorization, frame protection, or peer-state checks.
- Never modify event identity, sequence, destination, or payload during retry.
- Never log secrets, proofs, credentials, or unrestricted payload bytes.
- Bound and sanitize diagnostic strings before persistence and logging.
- Preserve event classification and privacy metadata through every retry.
- Ensure terminal quarantine applies the dead-letter store's classification and retention policy.
- Do not turn a security rejection into a successful send or an automatic policy bypass.
- Treat sender diagnostics and persisted event fields as untrusted data when formatting logs.
- Keep all durable state in the configured Outbox/dead-letter stores; do not create files in ambient working directories.

## 12. Performance and resource bounds

The implementation must provide predictable resource use:

- One worker thread per worker instance unless a separately designed bounded executor is introduced.
- No unbounded in-memory retry queue; the Outbox remains the source of pending work.
- No unbounded parallel sender invocations.
- Bounded diagnostic text.
- Bounded per-cycle processing and responsive stop checks.
- No busy loop when the Outbox is empty or all events are scheduled for the future.
- Polling waits must be interruptible by `Wake()` and stop requests.
- Sorting and snapshot costs must be measured for realistic Outbox sizes.
- Storage and sender latency must be measured separately.

The poll interval is a wake-up granularity, not a substitute for persisted retry scheduling. A shorter poll interval must not cause an event to be sent before its persisted due time.

## 13. Required verification

The owning test suite is:

`Levels/Level_1_Foundation/EventBus/tests/DistributedOutboxRetryWorkerTests.cpp`

The test executable is registered as `GPlatform.Events.DistributedOutboxRetryWorkerTests` by the EventBus test CMake configuration and links the owning `GPlatform::Events` target.

The following behaviors require explicit tests:

### 13.1 Construction and ownership

- Reject null Outbox, empty sender, invalid retry policy, non-positive ACK timeout, and non-positive poll interval.
- Verify thread-creation failure leaves no live worker (using an injectable thread factory if one is introduced).
- Verify shared Outbox and sender dependency owners remain alive until after worker join.
- Verify legacy reference construction is documented and never used after the referenced Outbox lifetime ends.

### 13.2 Retry and durability

- First attempt is numbered one and durably recorded before sender invocation.
- Failed send persists diagnostic and next-attempt time.
- Successful local send does not acknowledge the Outbox event.
- ACK timeout makes the same event eligible for retry with unchanged ID and sequence.
- Reopening the Outbox restores attempt count, deadline, next retry time and diagnostic.
- Attempt-budget exhaustion prevents another sender invocation.
- Explicit operator reset is the only way to reset retry count.
- Timestamp overflow, negative timestamps and invalid policy inputs fail safely.

### 13.3 Quarantine

- Durable quarantine success followed by Outbox acknowledgement removes the pending record.
- Quarantine failure or exception retains the event.
- Missing callback parks the event without a hot retry loop.
- Crash/restart between durable quarantine and Outbox acknowledgement is safe through callback idempotency.
- Failed Outbox acknowledgement after quarantine does not lose the event or duplicate the durable DLQ record.

### 13.4 Cancellation and lifecycle

- RequestStop wakes an idle worker promptly.
- StopFor with negative, zero, finite and maximum timeouts has defined behavior.
- Cancellation-aware sender observes the stop token and deadline.
- A blocking legacy sender causes StopFor to time out without detaching or destroying the worker.
- External Stop joins the thread.
- Callback-triggered self-stop never self-joins.
- Repeated stop requests are idempotent.
- EventBus shutdown retains worker dependencies after timeout and releases them only after successful join.

### 13.5 Concurrency and resilience

- Snapshot can be called concurrently with sender activity and shutdown.
- Wake and stop requests can race safely.
- No callback is invoked while the worker mutex is held.
- Sender and terminal callback exceptions do not escape the worker thread.
- No duplicate concurrent attempt occurs for one event in a worker instance.
- ThreadSanitizer and AddressSanitizer profiles are used where supported.
- Process-level integration tests cover crash/restart, lost ACK, duplicate delivery and durable receiver deduplication.

### 13.6 Build and test commands

From the repository root, configure the EventBus test profile using the repository's supported CMake generator and toolchain. The module exposes:

```text
-DGPLATFORM_EVENTS_BUILD_TESTS=ON
-DGPLATFORM_EVENTS_SANITIZER=NONE
```

Then build and run the focused test:

```text
cmake --build <build-directory> --target DistributedOutboxRetryWorkerTests
ctest --test-dir <build-directory> --output-on-failure -R GPlatform.Events.DistributedOutboxRetryWorkerTests
```

Run the broader EventBus suite after the focused test passes. Use the `ADDRESS`, `THREAD`, or `UNDEFINED` sanitizer profile only with a supported compiler/platform combination. These commands describe the required verification procedure; they are not evidence that a test has been executed.

## 14. Integration map

The implementation must remain consistent with these neighboring contracts:

- `include/GPlatform/Events/DistributedOutboxRetryWorker.hpp`: public API, callbacks, snapshot and lifecycle methods.
- `include/GPlatform/Events/DistributedOutboxRetryWorker.hpp.md`: normative public contract and detailed reliability rules.
- `include/GPlatform/Events/EventOutbox.hpp` and `src/EventOutbox.cpp`: durable pending records, attempt persistence, retry scheduling, expiry, ACK tombstones and recovery.
- `include/GPlatform/Events/EventRetryPolicy.hpp` and `src/EventRetryPolicy.cpp`: policy validation and jittered delay calculation.
- `include/GPlatform/Events/Distributed/DistributedOutboxSender.hpp`: mapping Outbox records to distributed envelopes and frames.
- `include/GPlatform/Events/Distributed/DistributedEventNode.hpp`: peer validation, authentication, authorization, frame protection and transport send.
- `include/GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp`: processing acknowledgement representation and validation.
- `include/GPlatform/Events/EventDeadLetterStore.hpp` / `src/EventDeadLetterStore.cpp`: durable terminal record ownership.
- `include/GPlatform/Events/detail/EventBusCore.hpp`: EventBus lifecycle ownership and worker registration.
- `tests/DistributedOutboxRetryWorkerTests.cpp`: focused behavior and lifecycle tests.
- `tests/DistributedProcessIntegrationTests.cpp` and `tests/DistributedReliabilityTests.cpp`: process-level reliability and restart behavior.
- `CMakeLists.txt` and `tests/CMakeLists.txt`: production source and test target registration.

Changes to any of these contracts must be reviewed together. The worker's documentation must not promise a behavior that the Outbox, sender, ACK handler, dead-letter store, or EventBus lifecycle cannot actually provide.

## 15. Acceptance criteria

The implementation is acceptable only when all of the following are true:

1. Every send is preceded by a durable attempt record.
2. Retry timing and attempt limits come from the injected policy.
3. Stable event identity and sequence are preserved across retries.
4. Local transport acceptance never masquerades as remote processing ACK.
5. ACK validation and Outbox acknowledgement remain owned by the ACK integration.
6. Exhausted events are durably quarantined or safely parked, never silently discarded.
7. Shared dependency lifetimes extend through worker join.
8. Stop, cancellation, timeout and reentrant calls have deterministic behavior.
9. No user callback runs while an internal worker lock is held.
10. Storage, transport and terminal failures remain distinguishable in diagnostics.
11. The implementation is covered by focused, restart, concurrency and integration tests.
12. The CMake production and test registrations remain consistent with the actual source and test files.

A README update alone does not satisfy these criteria. The source, public API, Outbox, sender, ACK integration, dead-letter owner, EventBus lifecycle and tests must all agree with this specification.
