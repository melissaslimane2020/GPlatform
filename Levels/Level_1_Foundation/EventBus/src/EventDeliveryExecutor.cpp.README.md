# EventDeliveryExecutor.cpp — Implementation Contract and Engineering Specification

> **Document type:** Normative implementation-level contract  
> **Canonical implementation:** `Levels/Level_1_Foundation/EventBus/src/EventDeliveryExecutor.cpp`  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Namespace:** `GPlatform::Events`  
> **Language baseline:** C++20  
> **Public contract:** `include/GPlatform/Events/EventDeliveryExecutor.hpp`  
> **Primary focused test:** `tests/EventDeliveryExecutorTests.cpp`  
> **Owning build target:** `GPlatformLevel1EventBus`

## 1. Purpose and authority

`EventDeliveryExecutor.cpp` must implement the asynchronous execution lifecycle for one logical event-delivery operation. It admits the initial attempt to the EventBus retry scheduler, invokes the supplied delivery callable, interprets its `EventResult`, schedules bounded retries according to `EventRetryPolicy`, routes terminal failure through `EventFailureHandler`, and reports the final delivery outcome through the optional completion callback.

This file is an orchestration boundary, not a second event system. The public API and normative contract in `EventDeliveryExecutor.hpp.md` define externally visible semantics. This document specifies how the implementation must uphold those semantics, where its dependencies begin and end, and what evidence is required before behavior can be called verified.

The design must distinguish five separate facts:

1. **Submission admitted:** the scheduler accepted the initial task.
2. **Attempt executed:** the delivery callable was actually invoked.
3. **Delivery accepted:** the returned result satisfies `EventResult::Accepted()`.
4. **Terminal failure processed:** no further automatic attempt will be scheduled and terminal failure handling has been attempted.
5. **Completion reported:** the optional completion callback has been invoked with the final delivery result and actual invocation count.

A nonzero scheduler task ID proves only initial scheduler admission. It does not prove that an attempt ran, that a listener accepted the event, that a remote peer acknowledged it, or that a dead-letter record was durably stored.

This specification describes the required target behavior. The implementation observations in Section 19 are deliberately separate and must not be mistaken for guarantees already provided by the current source.

## 2. Ownership and responsibility boundaries

The sole owner is `Levels/Level_1_Foundation/EventBus/`. The executor coordinates the components below but must not duplicate their responsibilities.

| Concern | Authoritative owner | Required executor behavior |
|---|---|---|
| Event identity | `EventId` | Preserve the same identity for every attempt and terminal report. |
| Result classification | `EventResult` | Use `Accepted()` as the only success predicate. |
| Attempt limit and delay | `EventRetryPolicy` | Validate once at admission and delegate every retry delay to the policy. |
| Timed task execution | `EventRetryScheduler` | Submit initial/retry tasks and handle a rejected task admission. |
| Terminal failure routing | `EventFailureHandler` | Invoke once for a terminal unsuccessful delivery. |
| Volatile quarantine | `DeadLetterQueue` | Access only through the failure handler. |
| Durable quarantine | `EventDeadLetterStore` | Access only through the failure handler. |
| Publication, subscription and routing | EventBus core | Consume supplied delivery behavior; do not reimplement routing. |
| Durable publication/replay | `EventOutbox` and recovery owners | Do not represent an in-memory timer as durable retry state. |
| Distributed delivery/acknowledgement | Distributed EventBus components | Do not claim remote delivery or acknowledgement. |
| Application/business lifecycle | Calling subsystem | Keep captured dependencies and the failure handler alive until work ends. |

The executor owns only the scheduler instance it creates and the per-submission orchestration state needed to finish admitted work. It does not own the referenced `EventFailureHandler`, objects captured by `Delivery` or `Completion`, the event's business object, or the dead-letter destination behind the handler.

No higher-level system may add a competing retry loop around this executor while claiming the same attempt lifecycle. Consumers may compose the public API, but must not reach into private scheduler state or create parallel implementations.

## 3. Public API and compatibility surface

The implementation must match the public declaration in:

`include/GPlatform/Events/EventDeliveryExecutor.hpp`

The public surface currently consists of:

- `EventDeliveryReceipt`, containing the scheduler task ID, original event ID, and initial scheduling count;
- `EventDeliveryExecutor(EventFailureHandler&)`;
- non-copyable executor ownership;
- `Submit(EventId, std::string, Delivery, EventRetryPolicy, Completion, std::vector<std::byte>)`;
- `Shutdown()`;
- `Snapshot()`.

The implementation must not introduce an implementation-only public header, a second library target, a platform-specific public type, or a new external dependency. Any change to receipt fields, callback signatures, retry-count meaning, shutdown semantics, or snapshot interpretation is a public contract change and must be coordinated with the header, tests, package/export behavior, and all consumers.

The source must include the public header first. It must directly include standard headers for every standard-library facility it uses rather than depending on accidental transitive includes. The implementation remains C++20 and part of `GPlatformLevel1EventBus`.

## 4. Submission admission and receipt invariants

`Submit` represents one logical delivery operation. The event ID and event type are immutable identity/context for that operation and must survive every retry.

Before scheduler admission, validate all caller-controlled prerequisites:

- event ID is valid and non-zero;
- event type is non-empty and within any documented identifier bound;
- delivery callable is non-empty;
- retry policy is valid;
- executor/scheduler is available and has not entered terminal shutdown;
- payload context satisfies the caller's documented privacy and size policy.

Invalid input must not invoke delivery, failure handling, or completion. It must return an empty receipt with `taskId == 0` and `attemptsScheduled == 0`. An empty receipt is an admission failure, not a delivery failure and not a dead-letter event.

For a successful initial schedule, return the original event ID, a non-zero opaque task ID, and `attemptsScheduled == 1`. This field records the initial task admission only. It is not a live counter, a promise that the task will run, or the total number of attempts that will eventually occur.

The initial task is scheduled with zero intentional retry delay. The scheduler may still introduce ordinary worker wake-up and dispatch latency. The executor must not invoke the delivery callable inline on the submitting thread.

The initial scheduling operation must have a well-defined outcome. If the scheduler rejects admission, return the empty receipt. If scheduling can fail through an exception (for example, allocation failure), the implementation must follow the EventBus exception contract and must not return a success-shaped receipt. Do not silently convert an unexpected exception into an apparently admitted operation.

## 5. Per-submission state and lifetime

Each admitted submission requires an isolated state object containing only the information needed to complete that operation:

- shared ownership of the scheduler state needed by outstanding scheduled work;
- a non-owning reference/pointer to the externally owned failure handler;
- stable event ID and event type;
- delivery callable and optional completion callable;
- validated retry policy;
- approved failure-context payload;
- count of delivery invocations actually begun;
- the continuation used to perform the next state transition.

The state must not be shared between unrelated submissions. A retry must resume the same logical operation with the same identity, callbacks, policy, and payload context.

Callback captures must have explicit ownership. Scheduled tasks must keep their per-submission state alive until the task has either run or has been cancelled and released by the scheduler. The continuation must not create an unbreakable ownership cycle. Weak references may be used for a self-referential continuation, but every scheduled retry must hold a strong reference for the duration of its execution.

The failure handler remains non-owning. The owner must guarantee that the handler and its configured queue/store outlive all in-flight work. The executor must not attempt to make a dangling reference safe by retaining only a pointer or by assuming the handler is process-global.

## 6. Attempt state machine

One admitted operation follows this state machine:

```text
Rejected submission
  └─> Empty receipt; no callback is invoked

Admitted
  └─> Initial task queued
        └─> Attempt N begins; increment actual-attempt count
              ├─> Delivery returns Accepted()
              │     └─> Completion(success, N), at most once
              │
              └─> Delivery returns non-accepted result or throws
                    ├─> Attempts remain and retry schedule succeeds
                    │     └─> Retry task queued; return to Attempt N+1
                    │
                    └─> Attempts exhausted or retry scheduling fails
                          └─> Terminal failure handler attempted once
                                └─> Completion(final delivery result, N)
```

The implementation must enforce these invariants:

- one initial attempt at most;
- no retry after an accepted result;
- no more than `maxAttempts` actual delivery invocations;
- monotonically increasing attempt count, incremented immediately before invoking delivery;
- no concurrent invocation of the same submission's delivery callable;
- terminal failure handling is attempted at most once;
- completion is attempted at most once;
- a retry scheduling failure cannot cause a tight loop or recursive inline delivery;
- a cancelled pending task does not count as an executed delivery attempt.

The attempt count means the number of calls to the delivery callable that actually began. It is not the number of scheduler tasks admitted, because a scheduled task can be cancelled before execution.

## 7. Delivery result interpretation

The delivery callable returns `EventResult`. The executor must use `EventResult::Accepted()` and must not compare only against `EventStatus::Delivered`.

Accepted statuses are defined by `EventResult` itself. The executor must not reinterpret accepted/queued/stored/no-subscriber outcomes as proof of a listener side effect or remote acknowledgement. It must not override the EventBus result contract with executor-specific assumptions.

A non-accepted result is eligible for retry while the total-attempt budget remains. The final result supplied to completion must describe the last delivery outcome. The executor must not replace a failed delivery result with a success-shaped result merely because failure handling succeeded.

A delivery callable can execute more than once. Callers must make side effects idempotent or use the stable event ID as an idempotency key where the receiving system supports it. The executor provides bounded at-least-once invocation within the process lifetime, not exactly-once effects.

## 8. Exception containment

### 8.1 Delivery exceptions

Catch both `std::exception` and non-standard exceptions escaping the delivery callable. Convert them into a non-accepted `EventResult` in the listener-failure domain. The diagnostic must be bounded, safe to expose, and must not contain raw payload bytes or secrets.

Exception conversion must preserve the same attempt accounting as an ordinary unsuccessful return. A thrown delivery is one actual attempt and consumes one unit of `maxAttempts`.

### 8.2 Retry scheduling exceptions/rejection

A retry is not admitted until the scheduler confirms it. A zero task ID or an exception from retry admission means no further in-process attempt can be guaranteed. Treat this as terminal for this executor operation. Preserve the original delivery failure and add a distinct bounded diagnostic that retry scheduling was unavailable. Do not overwrite the root failure reason.

### 8.3 Failure-handler failures

Failure handling is a secondary operation with its own result. The implementation must inspect the boolean result from `EventFailureHandler::Handle` and must not silently discard it. A rejected dead-letter write is not delivery success and is not proof that the failure was durably recorded.

If the failure handler throws, contain the exception at the executor boundary so that it cannot escape the scheduler worker. Preserve the original delivery failure separately from the failure-to-quarantine diagnostic. Route the secondary failure to the established EventBus diagnostics/metrics mechanism when available. Do not log payload contents.

The API currently exposes a boolean from `Handle`; do not invent a durable receipt or claim persistence based on that boolean. The configured destination's own contract determines whether an accepted record is volatile or durable.

### 8.4 Completion exceptions

Completion is application code. Contain standard and non-standard exceptions so they cannot terminate the scheduler worker or corrupt other submissions. A completion exception must not cause completion to be invoked a second time.

The current callback signature has no error return. Therefore, callback failure can only be isolated and surfaced through an established diagnostic path; it must not be misreported as a delivery failure or fed back into the retry policy.

## 9. Retry policy and delay calculation

`EventRetryPolicy` is the sole authority for retry limits, exponential growth, cap, and jitter. The executor must not duplicate its arithmetic or introduce an independent random generator/policy.

`maxAttempts` is the maximum total number of delivery invocations, including the initial attempt. For example, a limit of three means attempt 1 plus at most two retries. It does not mean three retries after the initial invocation.

The first retry delay is derived from the first failed attempt. Every later retry delay uses the preceding actual attempt number. The stable event ID is supplied as the policy's deterministic jitter seed, so retries for one logical event use the policy's reproducible sequence.

The policy validates positive total attempts, non-negative initial delay, maximum delay not less than initial delay, finite multiplier of at least one, and finite jitter ratio in its supported range. The calculated delay must remain within the configured cap.

The executor must not retry:

- an accepted result;
- an invalid submission that never ran;
- an operation after total attempts are exhausted;
- an operation after terminal shutdown;
- an operation whose next retry could not be admitted by the scheduler.

No retry may be implemented as sleep, busy waiting, recursive invocation, or a blocking wait on the scheduler worker.

## 10. Terminal failure and dead-letter handoff

The executor must route terminal delivery failure only through `EventFailureHandler`. It must not directly construct or write to `DeadLetterQueue`, `EventDeadLetterStore`, `EventJournal`, or another persistence implementation.

The handoff must preserve:

- original event ID;
- stable event type;
- final delivery failure reason;
- actual number of delivery attempts;
- caller-supplied approved failure-context payload.

The handler's boolean result must be observed. A successful handoff means only that the configured destination accepted the record under its own contract. If the configured destination is the in-memory queue, the result is volatile. If it is the persistent store, durability depends on that store's documented commit and recovery semantics.

The executor must call terminal failure handling once for a given admitted operation. The handler must not be called for a rejected submission or after an accepted delivery. A retry-scheduling failure after an unsuccessful attempt is terminal and must be recorded as an additional cause without erasing the delivery result.

Completion follows the terminal handoff attempt, not a claim that durable storage succeeded. Because the current completion signature contains only `EventResult` and attempt count, consumers requiring explicit proof of dead-letter persistence need a separate diagnostic/result contract; they must not infer it from completion.

## 11. Payload, privacy and security

The `payload` parameter is bounded failure-context data, not a general-purpose event archive. The executor does not accept a classification object, encryption key, or authorization capability.

Callers must provide only data approved for the configured failure destination. Prefer compact, redacted diagnostic context. Do not pass credentials, tokens, private keys, unrestricted confidential documents, or restricted personal data. Do not log the byte vector, serialize it into exception messages, or expose it through scheduler snapshots.

The destination must enforce its own size, classification, retention, encryption, access, and deletion rules. The executor does not provide encryption at rest, secure erasure, access control, or durable retention. Event IDs and task IDs are correlation identifiers, not authorization credentials.

All event metadata and payload bytes must be treated as untrusted when later inspected or replayed. Administrative inspection, export, deletion, and redrive authorization remain outside this file.

## 12. Scheduler integration and concurrency

The executor delegates timed execution and worker synchronization to `EventRetryScheduler`. It must not create another thread pool or hold executor-owned locks while invoking delivery, completion, or failure-handler code.

The current scheduler design uses one worker thread per scheduler instance. Accordingly:

- tasks belonging to one executor are serialized by that worker;
- separate executor instances may run concurrently;
- a long-running delivery or completion callback delays later work on that same executor;
- due-time ordering is local to one scheduler and is not global EventBus ordering;
- no cross-executor ordering is guaranteed;
- scheduler counters are not delivery metrics.

The scheduler must release its mutex before executing a task. All user callbacks and failure routing must execute outside scheduler internal locks. This is essential for safe re-entry into scheduler inspection or scheduling operations.

The implementation must remain correct under concurrent calls to `Submit`, `Snapshot`, and `Shutdown`, subject to the documented lifecycle constraints. Scheduler admission is the synchronization point deciding whether a submission/retry is accepted before shutdown or rejected after shutdown begins.

Do not promise per-key ordering, partition ordering, global FIFO, transaction isolation, or fairness beyond what the scheduler contract explicitly provides.

## 13. Lifecycle and shutdown

`Shutdown()` is terminal and idempotent. It requests non-draining scheduler shutdown: pending tasks that have not started are cancelled, new task admission is rejected, and an already-running callback is not forcibly interrupted.

The owner must call shutdown from its controlling thread and allow in-flight work to finish before destroying objects captured by callbacks or the referenced failure handler. The required lifetime order is:

```text
Create dead-letter destination
  -> Create EventFailureHandler
    -> Create EventDeliveryExecutor
      -> Submit work and observe outcomes
        -> Call Shutdown() from owner/control thread
          -> Wait for worker/in-flight execution to cease
            -> Destroy executor
              -> Destroy EventFailureHandler
                -> Destroy destination
```

The executor destructor must initiate the same non-draining shutdown policy. Repeated shutdown calls must be safe. Shutdown must not claim to interrupt a currently executing delivery/completion callback.

Destroying the executor from its own scheduler callback is not a supported lifecycle path. In particular, self-thread detach behavior in the scheduler must not be treated as proof that external callback dependencies can be destroyed safely. A callback must not synchronously wait for the worker that is currently executing it.

Pending retry tasks are in-memory and do not survive process termination. If retries must survive a crash or restart, use the EventBus Outbox/recovery ownership rather than this executor.

## 14. Snapshot and observability semantics

`Snapshot()` delegates to the scheduler's point-in-time snapshot. It describes scheduler activity only:

- `pending`: currently active scheduled tasks;
- `executed`: scheduler tasks that returned without an uncaught exception;
- `failed`: scheduler tasks whose task callable allowed an exception to escape;
- `running`: whether a scheduler task is executing;
- `stopping`: whether shutdown has begun.

These fields are not total event deliveries, successful consumer invocations, retry counts, dead-letter counts, or durable acknowledgements. A delivery that returns a failed `EventResult` but is handled normally can still be counted as a scheduler task that executed without an uncaught exception.

Operational diagnostics should correlate event ID, task ID, final result/status, actual attempt count, retry-scheduling outcome, and failure-handler outcome. Use bounded-cardinality metrics. Do not use event IDs, tenant identifiers, project identifiers, or trace IDs as metric labels.

The implementation must not add hidden background cleanup, retention, or persistence threads.

## 15. Complexity and resource behavior

The executor should retain one bounded state object per admitted in-flight logical delivery plus the callback/payload data supplied by the caller. Its scheduler retains scheduled task objects until they execute or are cancelled.

The executor itself must not create an unbounded retry chain: the maximum number of attempts is fixed by the validated policy. However, aggregate concurrent submissions can still be unbounded unless the owning scheduler/host applies admission quotas. Do not claim global bounded memory from a per-event attempt limit.

Avoid copying the payload or large callback captures on every retry. Move immutable per-submission context into the shared operation state and capture that state in retry tasks. Do not mutate identity or policy while retries are pending.

Delay arithmetic belongs to `EventRetryPolicy`; scheduler timekeeping belongs to `EventRetryScheduler`. The executor must not use wall-clock timestamps to schedule retries.

## 16. Build, packaging and dependency contract

The source is compiled once into `GPlatformLevel1EventBus` by:

`Levels/Level_1_Foundation/EventBus/CMakeLists.txt`

The owning target:

- requires C++20;
- links `Threads::Threads` and `OpenSSL::Crypto` as EventBus production dependencies;
- exports the public include root;
- installs the EventBus headers and package configuration;
- registers this source in the single EventBus library.

The focused executable is registered by `tests/CMakeLists.txt` as `EventDeliveryExecutorTests` when `GPLATFORM_EVENTS_BUILD_TESTS` is enabled. It links the owning exported EventBus target. No standalone executor target should be introduced.

A source-only documentation change must not alter production dependencies, target composition, installation, exported symbols, or workflow configuration.

## 17. Required verification matrix

Verification belongs to the EventBus owner. The following cases are required for a complete executor contract, whether implemented in the focused executable or an appropriately owned companion test.

### 17.1 Admission and receipt

- zero event ID;
- empty event type;
- empty delivery callable;
- invalid retry policy;
- submission after shutdown;
- initial scheduler rejection;
- valid submission returns original event ID and non-zero task ID;
- rejected submission invokes neither delivery, completion, nor failure handler.

### 17.2 Delivery and retry

- first-attempt success;
- success after one retry;
- success on the final permitted attempt;
- permanent failure reaches exactly `maxAttempts`;
- every accepted status suppresses retries;
- thrown standard exception consumes one attempt and is retried according to policy;
- thrown non-standard exception consumes one attempt and is retried according to policy;
- stable event ID/type/payload survive every attempt;
- exact actual attempt count reaches terminal failure and completion;
- retry delay uses policy and stable event-ID seed;
- no retry exceeds maximum delay;
- no retry runs inline or busy-waits.

### 17.3 Terminal failure

- failure handler is called exactly once after exhaustion;
- memory queue destination receives the terminal record;
- persistent store destination receives the terminal record;
- event ID, type, reason, attempts and approved payload are preserved;
- failure-handler rejection is observed;
- failure-handler exception is contained and observable;
- original delivery failure is not overwritten by secondary quarantine failure;
- no dead letter is created for rejected admission or accepted delivery.

### 17.4 Completion

- completion is called once after accepted delivery;
- completion is called once after terminal failure handling was attempted;
- completion is not called once per retry;
- completion receives the final delivery result and actual attempt count;
- completion exceptions do not escape the scheduler worker;
- completion is not called for rejected admission or a pending task cancelled before execution.

### 17.5 Lifecycle and concurrency

- shutdown is idempotent;
- shutdown prevents later admissions;
- shutdown cancels pending initial/retry tasks;
- already-running callback is allowed to finish;
- no new retry is admitted after shutdown begins;
- failure handler and captured dependencies outlive in-flight work;
- concurrent submission/shutdown races have deterministic admitted-or-rejected outcomes;
- concurrent snapshot inspection is safe;
- independent executors do not share task state;
- callbacks execute outside scheduler locks;
- callback re-entry does not deadlock scheduler operations;
- destruction from the worker callback is rejected/documented as unsupported.

### 17.6 Persistence boundaries

- a terminal failure stored in the persistent dead-letter destination can be recovered after reopening that store;
- this does not imply pending retry tasks survive restart;
- durable retry recovery is tested through the EventOutbox/recovery contracts, not by this executor test.

### 17.7 Build and package

- build `GPlatformLevel1EventBus` with C++20 and repository warning settings;
- build and run `EventDeliveryExecutorTests`;
- compile a consumer using the installed public header;
- verify downstream linking through `GPlatform::Events`;
- run supported ThreadSanitizer/AddressSanitizer/UndefinedBehaviorSanitizer profiles where the toolchain supports them;
- keep stress, fuzz and benchmark profiles opt-in.

A test source existing is not evidence that it passed. A compile is not proof of retry correctness, shutdown safety, dead-letter persistence, or race freedom. Record exact commands, environment, exit status, and any test not run.

## 18. Change review checklist

- [ ] Does EventBus remain the sole owner of this delivery/retry orchestration?
- [ ] Does the implementation match the public header and its normative contract?
- [ ] Are all submission preconditions checked before any callback can run?
- [ ] Does an empty receipt unambiguously mean initial admission failed?
- [ ] Is `EventResult::Accepted()` the only success predicate?
- [ ] Is `maxAttempts` the total number of actual delivery invocations?
- [ ] Is every retry delay delegated to `EventRetryPolicy`?
- [ ] Is event identity stable across attempts and terminal failure?
- [ ] Are all callback and failure-handler exceptions contained?
- [ ] Is the failure-handler result inspected rather than discarded?
- [ ] Is terminal failure attempted at most once?
- [ ] Is completion attempted at most once and after terminal handoff attempt?
- [ ] Are callbacks executed without scheduler locks held?
- [ ] Are handler and callback-captured object lifetimes guaranteed through shutdown?
- [ ] Does shutdown cancel pending work without claiming to interrupt running callbacks?
- [ ] Are payload privacy and failure-store boundaries preserved?
- [ ] Are scheduler metrics distinguished from delivery metrics?
- [ ] Are volatile retry scheduling and durable outbox recovery kept separate?
- [ ] Are focused tests registered with the owning EventBus target?
- [ ] Are C++20, package export, and installed-header compatibility preserved?

A failed item requires correction or an explicit architecture decision. Documentation must never convert a planned guarantee into an implementation claim.

## 19. Current source observations and explicit gaps

The current source is a compact implementation that already demonstrates the intended orchestration shape:

- it validates non-zero event ID, non-empty type, delivery callable, retry policy, and scheduler availability;
- it stores per-submission state and schedules the initial attempt with zero delay;
- it increments the attempt counter immediately before invoking delivery;
- it catches standard and non-standard delivery exceptions and converts them to listener-failure results;
- it uses `Accepted()` to distinguish accepted delivery from failure;
- it schedules bounded retries using `DelayFor(attempts, eventId.value)`;
- it routes terminal delivery failure through `EventFailureHandler`;
- it isolates exceptions thrown by the completion callback;
- it returns a receipt describing the initial scheduler admission.

The following are gaps to address before claiming the full target contract:

1. **Failure-handler result is ignored.** The boolean returned by `EventFailureHandler::Handle` is discarded. A rejected dead-letter write can therefore be invisible to the caller/diagnostic path.
2. **Failure-handler exceptions are not contained locally.** If the handler or its destination throws, control can escape the continuation, skip completion, and be counted only as a scheduler task failure.
3. **Initial scheduling exception behavior is not explicit.** A scheduler admission exception can escape `Submit`; the API contract should define whether it propagates or is converted to a failed admission without creating a success-shaped receipt.
4. **Retry scheduling exception behavior is not explicit.** A rejected retry ID is handled as terminal, but an exception during retry admission is not separately contained or reported.
5. **Secondary failure diagnostics are incomplete.** Appending a retry-scheduler rejection to the delivery message does not provide a structured distinction between delivery failure and retry infrastructure failure.
6. **Shutdown semantics need race-focused proof.** The implementation delegates shutdown to the scheduler, but the focused test does not exercise concurrent submit/shutdown, cancellation of pending retries, or in-flight callback lifetime.
7. **Receipt semantics are easy to overread.** `attemptsScheduled == 1` is initial scheduler admission, not an actual completed attempt. Tests and documentation must preserve that distinction.
8. **Focused test coverage is narrow.** The current test covers transient success after retries and permanent failure through a persistent dead-letter store/reopen path. It does not prove the full matrix in Section 17.

These are observations about the current implementation and its focused test, not reasons to weaken the target contract. Any fix must remain coordinated with `EventDeliveryExecutor.hpp`, `EventDeliveryExecutor.hpp.md`, `EventRetryScheduler`, `EventFailureHandler`, and the EventBus tests.

## 20. Explicit non-goals

This file must not become responsible for:

- event schema registration, validation, routing, filtering, or subscription lifecycle;
- event publication transactions or outbox persistence;
- durable retry scheduling or restart recovery;
- network transport, remote acknowledgement, peer state, or distributed consensus;
- exactly-once external side effects;
- global FIFO or partition ordering;
- a general-purpose thread pool, job system, or priority scheduler;
- per-task cancellation beyond the public API;
- forcibly interrupting a running callback;
- direct dead-letter storage, journal encoding, retention, compaction, backup, or restore;
- administrative authorization, audit UI, redrive, or deletion;
- encryption-at-rest, key management, or secret storage.

Those responsibilities belong to their existing EventBus or higher-level owners. Adding them here would create overlapping sources of truth and weaken lifecycle guarantees.

## 21. Related source-of-truth files

- `include/GPlatform/Events/EventDeliveryExecutor.hpp` — public API and receipt shape.
- `include/GPlatform/Events/EventDeliveryExecutor.hpp.md` — normative public contract and consumer-facing semantics.
- `src/EventRetryScheduler.cpp` / `include/GPlatform/Events/EventRetryScheduler.hpp` — worker, task admission, cancellation, shutdown and scheduler snapshot.
- `src/EventRetryPolicy.cpp` / `include/GPlatform/Events/EventRetryPolicy.hpp` — validation, backoff, cap and deterministic jitter.
- `src/EventFailureHandler.cpp` / `include/GPlatform/Events/EventFailureHandler.hpp` — terminal failure destination selection and result.
- `include/GPlatform/Events/EventResult.hpp` — accepted-result semantics.
- `include/GPlatform/Events/DeadLetterQueue.hpp` — volatile quarantine contract.
- `include/GPlatform/Events/EventDeadLetterStore.hpp` — persistent quarantine contract.
- `src/EventDeliveryExecutor.cpp` — implementation governed by this document.
- `tests/EventDeliveryExecutorTests.cpp` — focused execution/retry/failure tests.
- `tests/CMakeLists.txt` — active test registration.
- `CMakeLists.txt` — production target, C++20, include installation and package export.
- `README.md` — EventBus system-level architecture and delivery guarantees.
- `Levels/TEST_OWNERSHIP.md` — ownership and placement of tests.

---

**Implementation rule:** EventDeliveryExecutor coordinates one bounded in-process delivery-attempt lifecycle. EventRetryPolicy defines when another attempt is allowed, EventRetryScheduler executes timed tasks, and EventFailureHandler owns terminal quarantine routing. The executor must preserve those boundaries, make secondary failures observable, and never confuse scheduler admission, delivery acceptance, completion, or durable persistence.
