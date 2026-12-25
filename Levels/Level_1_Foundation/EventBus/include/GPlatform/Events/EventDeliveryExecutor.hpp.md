# EventDeliveryExecutor.hpp — Normative Public Contract

> **Document type:** File-specific architectural and API contract  
> **Canonical public header:** `include/GPlatform/Events/EventDeliveryExecutor.hpp`  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Public namespace:** `GPlatform::Events`  
> **Language baseline:** C++20  
> **Implementation unit:** `src/EventDeliveryExecutor.cpp`  
> **Primary verification:** `tests/EventDeliveryExecutorTests.cpp`

## 1. Purpose and contract authority

`EventDeliveryExecutor` is the EventBus-owned component responsible for executing one logical event-delivery operation, applying its retry policy, and routing a terminal delivery failure to the configured `EventFailureHandler`.

It is an execution and retry coordinator. It is not an event producer, subscription registry, event router, queue of application events, durable outbox, distributed transport, or general-purpose thread pool.

This document defines the contract that the public header is expected to expose and preserve. It describes the required behavior and architectural boundaries, not a claim that every guarantee is already implemented by the current source. The public declarations in this header and the owning EventBus contracts remain the source of truth for the concrete API.

The governing distinction is:

- **Submission accepted:** the executor's scheduler accepted the initial task.
- **Delivery attempted:** the supplied delivery callable was invoked.
- **Delivery accepted:** the returned `EventResult::Accepted()` is true.
- **Terminal failure:** no further retry will be scheduled, so the failure handler is invoked.
- **Completion reported:** the optional completion callable is invoked with the terminal result and the number of attempts actually executed.

These states must never be conflated. A nonzero task identifier is not proof of delivery, and a successful scheduling operation is not proof that a consumer processed the event.

## 2. Ownership and architectural placement

The sole owner is:

`Levels/Level_1_Foundation/EventBus/`

The executor is part of Level 1 because delivery retry mechanics, failure routing, and scheduler coordination are foundational event-system behavior.

| Concern | Canonical owner | Executor responsibility |
|---|---|---|
| Event identity | `EventId` | Preserve the submitted identity across every attempt and terminal failure |
| Delivery result semantics | `EventResult` / `EventStatus` | Treat `Accepted()` as the sole success predicate |
| Retry limits and delay calculation | `EventRetryPolicy` | Apply the validated policy consistently |
| Delayed task execution | `EventRetryScheduler` | Submit initial and retry tasks; observe scheduler rejection |
| Terminal failure routing | `EventFailureHandler` | Invoke once after retry exhaustion or inability to schedule another retry |
| In-memory dead letters | `DeadLetterQueue` | Reach only through the failure handler |
| Persistent dead letters | `EventDeadLetterStore` | Reach only through the failure handler |
| Event publication, routing and subscriptions | EventBus core | Not owned or reimplemented here |
| Durable publication and replay | EventOutbox / checkpoint contracts | Not replaced by an in-memory retry timer |
| Distributed delivery and acknowledgements | Distributed EventBus components | Not owned or implied by this executor |
| Application lifecycle and business policy | Calling subsystem | Supply valid callables and keep their dependencies alive |

No higher-level system may create a competing executor implementation or duplicate retry state to bypass this owner. Consumers may compose the public API, but must not depend on private scheduler state or implementation headers.

The executor must not acquire ownership of the failure handler, the event payload's business object, the EventBus, or the objects captured by user callbacks. Their lifetime remains with the caller or their explicit owning service.

## 3. Public API shape

The public API is centered on a delivery callable, an optional terminal completion callable, a retry policy, and a submission receipt.

The intended declaration shape is:

```cpp
namespace GPlatform::Events
{
    struct EventDeliveryReceipt
    {
        RetryTaskId taskId = 0;
        EventId eventId{};
        std::uint32_t attemptsScheduled = 0;
    };

    class EventDeliveryExecutor final
    {
    public:
        using Delivery = std::function<EventResult()>;
        using Completion =
            std::function<void(const EventResult&, std::uint32_t)>;

        explicit EventDeliveryExecutor(EventFailureHandler& failures) noexcept;

        EventDeliveryExecutor(const EventDeliveryExecutor&) = delete;
        EventDeliveryExecutor& operator=(const EventDeliveryExecutor&) = delete;

        ~EventDeliveryExecutor();

        EventDeliveryReceipt Submit(
            EventId eventId,
            std::string eventType,
            Delivery delivery,
            EventRetryPolicy policy,
            Completion completion = {},
            std::vector<std::byte> payload = {});

        void Shutdown() noexcept;
        EventRetrySchedulerSnapshot Snapshot() const noexcept;
    };
}
```

The public header must remain a small, self-contained interface. It should include the standard-library declarations it directly uses and the public EventBus headers that define its parameter and return types. Consumers must be able to include it through:

```cpp
#include <GPlatform/Events/EventDeliveryExecutor.hpp>
```

The header must not expose scheduler internals, storage implementation details, platform-specific thread APIs, or private implementation state. It must not add a second EventBus target or introduce dependencies above Level 1.

## 4. Submission contract and receipt semantics

`Submit` represents one logical delivery operation identified by the supplied `EventId`. The same identity and event type must be retained across all attempts and passed to terminal failure handling.

Before accepting work, the executor must reject invalid input without invoking user callbacks:

- A zero/invalid `EventId`.
- An empty event-type identifier.
- An empty delivery callable.
- An invalid `EventRetryPolicy`.
- An executor whose scheduler has already stopped or is unavailable.

A rejected submission returns an empty receipt: `taskId == 0` and `attemptsScheduled == 0`. A rejected submission must not be represented as an accepted delivery, must not create a dead letter for work that never ran, and must not invoke the completion callback as though an attempt had completed. The caller remains responsible for observing the empty receipt and deciding whether to report or resubmit the admission failure.

A successfully scheduled initial task returns a nonzero `taskId`, the original `eventId`, and `attemptsScheduled == 1`. This count describes initial scheduler admission only. It is not a prediction of the total retries and must not be mutated or interpreted as a live counter after the receipt has been returned.

The task identifier is an opaque scheduler identifier for correlation and diagnostics. It is not an event identity, a delivery acknowledgement, a durable identifier, or a public cancellation capability. The executor does not expose per-submission cancellation through this interface.

The receipt is immutable evidence of the initial scheduling decision. The final outcome is delivered separately through the completion callback and operational failure path.

## 5. Delivery result semantics

The delivery callable returns `EventResult`. The executor must use `EventResult::Accepted()` as the success predicate rather than comparing against only one enum value.

The accepted statuses are defined by the EventBus result contract. They include accepted, queued, stored, and no-subscriber outcomes where that contract considers them accepted. The executor must not reinterpret those statuses as listener-level success or claim that a downstream side effect occurred merely because the result is accepted.

For a non-accepted result:

1. The current attempt is considered unsuccessful.
2. The executor checks the total-attempt limit.
3. If attempts remain, it schedules the next attempt using the retry policy.
4. If no attempts remain, or another retry cannot be scheduled, the operation becomes terminal and is routed to the failure handler.

A delivery callable may be invoked more than once. Its implementation must therefore be safe under retry. If it performs external side effects, it should use the stable `EventId` as an idempotency key or otherwise make repeated execution safe. The executor does not make arbitrary external effects exactly-once.

### 5.1 Exception containment

An exception escaping the delivery callable must be converted into a failed `EventResult` in the EventBus listener-failure domain, with a bounded diagnostic message. Both standard and non-standard exceptions must be contained so that they do not terminate the scheduler worker.

An exception from the completion callable must not escape into the scheduler or prevent other scheduled work from progressing. Completion is application code and must be isolated from executor internals.

Failure-handler errors must also remain observable. Failure to persist or enqueue a dead letter must not be silently reported as successful failure handling. The established EventBus diagnostics/error-reporting path must retain that secondary failure without replacing the original delivery result.

## 6. Retry policy and attempt accounting

The supplied `EventRetryPolicy` is the sole authority for retry count and delay. It must be validated before the first attempt is admitted.

`maxAttempts` is the maximum number of total delivery invocations, including the initial invocation. It is not the number of retries in addition to the first attempt.

For example, `maxAttempts == 3` means:

```text
Initial attempt  -> attempt 1
Retry             -> attempt 2
Retry             -> attempt 3
Terminal failure  -> no fourth invocation
```

The first attempt is scheduled without an intentional retry delay. Every subsequent attempt uses the policy's delay calculation for the preceding attempt number. The event identity is the stable deterministic seed input for jitter so that one logical delivery has a reproducible delay sequence under the policy implementation.

The policy owns and validates:

- A positive maximum total attempt count.
- Non-negative initial delay.
- A maximum delay not smaller than the initial delay.
- A finite multiplier of at least one.
- A finite jitter ratio in its supported range.
- A capped delay that never exceeds the configured maximum.

The executor must not add a second multiplier, hidden retry loop, independent random policy, or unbounded retry path. It must not retry an accepted result.

If the scheduler refuses a retry because it is stopping or cannot accept the task, the executor must treat that inability as terminal for this in-memory execution. It must not spin, busy-wait, or recursively invoke delivery as a fallback.

## 7. Terminal failure and dead-letter routing

The failure handler is the single boundary for terminal delivery failures. The executor must not write directly to `DeadLetterQueue`, `EventDeadLetterStore`, or `EventJournal`.

Terminal failure handling must preserve at least:

- Original `EventId`.
- Stable event-type identifier.
- Final failure reason/status.
- Number of delivery attempts actually executed.
- The caller-supplied diagnostic/recovery payload, subject to the store's admission and classification policy.

The executor must call the failure handler once for one terminal delivery operation. A retry scheduling failure after an unsuccessful attempt is also terminal and must be represented in the diagnostic reason without erasing the original failure context.

A successful call to the failure handler means only that the configured failure destination accepted the dead letter according to its own contract. It does not turn the delivery into success. Conversely, a failed dead-letter write is a separate operational failure and must be visible to diagnostics.

### 7.1 Payload and privacy boundary

The `payload` argument is failure-context data, not an unrestricted archive mechanism. The executor API does not accept an explicit `DataClassification` or encryption-vault reference. Callers must therefore pass only data approved for the configured failure destination, preferably a bounded, redacted diagnostic representation.

Do not pass credentials, access tokens, secrets, raw confidential documents, or restricted user data through this parameter. A persistent dead-letter store's own retention, quota, redaction, backup, and access-control rules remain mandatory. This executor does not provide encryption at rest, secure deletion, or a secret vault.

The executor must not log raw payload bytes or include them in exception messages.

## 8. Completion callback contract

The optional `Completion` callback reports the terminal outcome of an admitted logical delivery operation.

Its parameters are:

- The final `EventResult` produced by the last delivery attempt.
- The number of delivery invocations actually executed, including the initial attempt.

The callback must be invoked at most once for one admitted operation. It is invoked after an accepted delivery or after terminal failure handling has been attempted. It must not be invoked once per retry.

The callback must not run while the retry scheduler holds its internal mutex. It executes on the scheduler's worker execution context, not on a guaranteed caller/UI thread. Consumers that need thread affinity must explicitly hand off to their own executor or event loop.

The callback must be short and non-blocking. It should not synchronously wait for the same executor to finish, destroy resources still in use by the delivery operation, or assume that it runs on the submitting thread.

The completion result describes delivery, not persistence of the dead letter. Consumers needing proof that a failure record was durably committed must use the failure store's explicit result/inspection contract rather than infer it from the delivery result.

## 9. Threading, ordering and re-entrancy

The executor delegates timing and worker synchronization to `EventRetryScheduler`. It must not implement a second worker pool or hold executor-owned locks while invoking delivery, completion, or failure-handler application code.

The current scheduler model uses one worker per scheduler instance. Consequently:

- Tasks owned by one executor are serialized by that scheduler worker.
- Independent executor instances may execute concurrently.
- A long-running delivery or completion callback delays later tasks on the same scheduler.
- Due-time order is scheduler order, not a global EventBus ordering guarantee.
- A retry can be interleaved with other tasks according to its due time.
- No ordering is guaranteed across separate executor instances.

The public contract must explicitly state these limits. Consumers must not use this component as a substitute for per-key ordering, partition sequencing, transaction isolation, or a global event dispatcher.

The scheduler must release its internal mutex before running any task. User code must never be invoked while scheduler state is locked. This prevents callbacks from deadlocking scheduler inspection or scheduling operations through lock re-entry.

Callbacks must not call blocking shutdown on the executor whose worker is currently executing them. Shutdown from the controlling/owner thread is the supported lifecycle path.

## 10. Lifetime, ownership and shutdown

The executor stores a non-owning reference to `EventFailureHandler`. The handler, and the queue/store it references, must outlive the executor and every delivery or completion operation that can still access them.

The required destruction order is:

```text
Create dead-letter destination
        |
Create EventFailureHandler
        |
Create EventDeliveryExecutor
        |
Submit and observe work
        |
Call executor.Shutdown() from the owner thread
        |
Ensure worker execution has ceased
        |
Destroy executor
        |
Destroy EventFailureHandler
        |
Destroy dead-letter destination
```

The executor is non-copyable because it owns a scheduler lifecycle and coordinates callbacks that refer to caller-owned dependencies. Its destructor must initiate non-draining shutdown and must not allow pending retries to outlive the dependencies they may access.

`Shutdown()` is terminal and idempotent. It prevents new task admission and cancels pending, not-yet-running scheduled attempts. It cannot forcibly interrupt a delivery or completion callback already executing. A currently running callback is allowed to return under its own contract; no new retry should be admitted after shutdown begins.

The owner must not destroy the failure handler or any callback-captured resource until all in-flight work has ceased. In particular, destroying the executor from inside its own worker callback is not a safe substitute for owner-thread shutdown.

The executor does not promise that pending retries survive process termination. Its scheduler is in-memory. If the application requires retries to survive a crash or restart, it must use the EventBus durable Outbox/recovery design rather than treating this executor as a persistent work queue.

## 11. Snapshot and observability

`Snapshot()` exposes the associated scheduler's `EventRetrySchedulerSnapshot`. It is a point-in-time scheduler snapshot, not a durable delivery ledger.

The snapshot fields describe:

- `pending`: scheduled tasks that remain active in the scheduler.
- `executed`: scheduler tasks that returned without an uncaught exception.
- `failed`: scheduler tasks whose task callable allowed an exception to escape.
- `running`: whether a scheduler task is currently executing.
- `stopping`: whether scheduler shutdown has begun.

These counters must not be interpreted as successful event deliveries, total delivery attempts, dead-letter counts, or durable acknowledgements. A delivery failure that is converted into an `EventResult` and handled normally may still count as a scheduler task that executed without an uncaught exception.

Operational systems should correlate the stable event ID, receipt task ID, final attempt count, final `EventResult`, and failure-store diagnostics. Avoid logging payload contents or treating scheduler counters as a replacement for EventBus metrics and audit history.

## 12. Delivery guarantees and explicit non-goals

This component provides bounded in-process retry orchestration. It does not by itself provide:

1. Exactly-once delivery or exactly-once external side effects.
2. Durable scheduling of pending retries across process restart.
3. Acknowledgement from a remote peer or subscriber.
4. Global FIFO ordering or per-partition ordering.
5. Per-task cancellation through the public executor API.
6. Forced interruption of a running callback.
7. A general-purpose task pool or priority scheduler.
8. Event schema validation, routing, authentication, or authorization.
9. Durable publication or outbox transaction semantics.
10. Distributed transport, replay protection, or peer recovery.
11. Encryption-at-rest or classification-aware payload vaulting.
12. A guarantee that a terminal dead letter was persisted merely because delivery completion ran.

The executor's retry behavior is at-least-once invocation for the configured in-process attempt window. The delivery callable must be idempotent where repeated effects are possible. Durable and distributed guarantees belong to their respective EventBus-owned contracts.

## 13. Build, packaging and dependency contract

The implementation is compiled into the owning EventBus library by:

`Levels/Level_1_Foundation/EventBus/CMakeLists.txt`

The public include tree is installed by the EventBus target. Consumers link the owning exported target, normally:

```cmake
find_package(GPlatformEvents CONFIG REQUIRED)
target_link_libraries(MyTarget PRIVATE GPlatform::Events)
```

There is no separate `EventDeliveryExecutor` library or CMake target. The executor is part of the EventBus public API and inherits the owning target's C++20, Threads, and OpenSSL package/link requirements. The public header itself must not force consumers to add implementation-only include directories or manually link scheduler source files.

Changes to the public header, implementation, or its dependencies must keep the EventBus install/export rules and downstream include contract synchronized.

## 14. Verification requirements

Verification belongs to the EventBus owner. The existing focused test source is:

`tests/EventDeliveryExecutorTests.cpp`

The focused suite should prove the following contract areas.

### 14.1 Admission and receipt

- Reject zero event IDs, empty event types, empty delivery callables, invalid policies, and stopped schedulers.
- Return a zero task ID and zero initial scheduling count when admission fails.
- Return the original event ID and a nonzero task ID when the initial task is accepted.
- Do not invoke delivery or completion for rejected submissions.

### 14.2 Retry and result semantics

- Deliver immediately on the initial scheduled attempt.
- Retry only non-accepted results.
- Treat `maxAttempts` as the total number of invocations.
- Verify the exact final attempt count.
- Verify that accepted statuses do not trigger another retry.
- Verify policy delay capping and event-ID-seeded jitter through policy-level tests.
- Verify that scheduler rejection of a retry becomes terminal without a busy loop.

### 14.3 Failure and completion

- Route terminal failure exactly once to the configured failure handler.
- Verify both in-memory and persistent dead-letter destinations.
- Verify that a terminal failure retains event identity, type, reason, attempt count, and approved payload context.
- Verify completion is called at most once and only after terminal outcome.
- Verify completion receives the final result and actual attempt count.
- Verify delivery and completion exceptions cannot terminate the scheduler worker.
- Verify a dead-letter admission/persistence failure remains observable.

### 14.4 Lifecycle and concurrency

- Verify shutdown rejects new submissions.
- Verify shutdown cancels pending retries.
- Verify a running delivery callback is not falsely reported as forcibly cancelled.
- Verify the failure handler remains alive until all in-flight work has stopped.
- Verify repeated shutdown is safe.
- Verify shutdown is performed from an owner/control thread, not by destroying the executor from its own callback.
- Verify independent executor instances do not share scheduler state.
- Verify callbacks run outside scheduler locks.
- Exercise concurrent submissions, retry scheduling, snapshot inspection, and shutdown races.

### 14.5 Persistence and process boundaries

- Verify that a persistent dead-letter store can recover a terminal failure after the executor and store are reopened.
- Do not interpret this as proof that pending retry tasks survive restart; they do not belong to the dead-letter store.
- Test durable retry recovery separately through the EventOutbox/recovery contracts where that guarantee is required.

### 14.6 Build and package checks

- Build the owning EventBus target with C++20.
- Build and run `EventDeliveryExecutorTests` through the registered CMake test target.
- Compile a consumer translation unit that includes only the installed public header.
- Verify downstream linking against `GPlatform::Events`.
- Run the EventBus concurrency suite and ThreadSanitizer profile on a supported toolchain when available.
- Keep benchmark, fuzz, and stress profiles opt-in; they are not substitutes for correctness tests.

A source inspection or successful compile is not proof of retry correctness, shutdown safety, persistence, or race freedom. Report each verification category separately and never claim a test passed unless it was actually executed.

## 15. Compatibility and evolution rules

The public namespace and include path are compatibility surfaces. Changes to `EventDeliveryReceipt`, callback signatures, receipt semantics, retry counting, shutdown behavior, or snapshot interpretation require review of all in-repository consumers and the EventBus compatibility policy.

New features must remain within the executor's narrow responsibility. If a future requirement needs durable retry state, per-task cancellation, priority scheduling, partition ordering, or distributed acknowledgement, it must be designed in the appropriate owning EventBus component and exposed through an explicit contract. Do not silently turn this class into a second queue, outbox, transport, or runtime scheduler.

The public API must remain non-copyable. Any future move support must explicitly prove that scheduler ownership, callback captures, failure-handler references, and shutdown responsibility transfer without creating dangling references or duplicate shutdown.

## 16. Change review checklist

- [ ] Is EventBus still the sole owner of delivery retry orchestration?
- [ ] Is the public header self-contained and C++20-compatible?
- [ ] Are event identity and event type stable across all attempts?
- [ ] Is `EventResult::Accepted()` the only success predicate?
- [ ] Is `maxAttempts` counted as total delivery invocations?
- [ ] Are retry delays delegated to the validated `EventRetryPolicy`?
- [ ] Are delivery, completion, and failure-handler exceptions isolated and observable?
- [ ] Is terminal failure routed through `EventFailureHandler` exactly once?
- [ ] Are payload privacy and dead-letter retention boundaries preserved?
- [ ] Are callbacks invoked without scheduler locks held?
- [ ] Is the failure handler guaranteed to outlive all in-flight work?
- [ ] Does shutdown stop admission and pending retries without claiming to interrupt running callbacks?
- [ ] Are scheduler metrics distinguished from delivery-success metrics?
- [ ] Are durable retry and exactly-once claims explicitly avoided?
- [ ] Are focused tests registered in the EventBus owner CMake?
- [ ] Does the installed public header work for downstream consumers?

A failed item requires correction or an explicit architecture decision before the contract can be considered satisfied.

## 17. Related owner references

- `include/GPlatform/Events/EventDeliveryExecutor.hpp` — public executor interface.
- `src/EventDeliveryExecutor.cpp` — retry orchestration and terminal failure implementation.
- `include/GPlatform/Events/EventRetryScheduler.hpp` / `src/EventRetryScheduler.cpp` — in-memory delayed task scheduler.
- `include/GPlatform/Events/EventRetryPolicy.hpp` / `src/EventRetryPolicy.cpp` — attempt limits, backoff and jitter.
- `include/GPlatform/Events/EventFailureHandler.hpp` / `src/EventFailureHandler.cpp` — terminal failure routing.
- `include/GPlatform/Events/EventResult.hpp` — accepted and failed delivery result semantics.
- `include/GPlatform/Events/DeadLetterQueue.hpp` — bounded in-memory dead-letter destination.
- `include/GPlatform/Events/EventDeadLetterStore.hpp` — persistent dead-letter destination and operational policy.
- `tests/EventDeliveryExecutorTests.cpp` — focused retry and failure-store tests.
- `tests/CMakeLists.txt` — test registration and ownership.
- `CMakeLists.txt` — owning library, public include installation and package export.
- `README.md` — system-level EventBus architecture and delivery guarantees.

---

**Ownership rule:** EventDeliveryExecutor owns the bounded in-process attempt lifecycle; EventRetryPolicy owns retry timing; EventRetryScheduler owns timed task execution; EventFailureHandler owns terminal failure routing; durable and distributed delivery guarantees remain with their dedicated EventBus components.
