# EventQueueTests.cpp — Normative Test Contract and Verification Specification

> **Document type:** Normative target-state specification for the EventQueue test executable.  
> **Status:** This document defines the behavior the test file must establish. It distinguishes the currently observed test coverage from required future coverage; it does not claim that every requirement is implemented or that any test has passed.  
> **Owning level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Test source:** `Levels/Level_1_Foundation/EventBus/tests/EventQueueTests.cpp`  
> **Public API:** `include/GPlatform/Events/EventQueue.hpp`  
> **Policy:** `include/GPlatform/Events/EventQueuePolicy.hpp`  
> **Priority vocabulary:** `include/GPlatform/Events/EventPriority.hpp`  
> **Implementation:** `src/EventQueue.cpp`  
> **Related concurrency suite:** `tests/EventConcurrencyTests.cpp`  
> **Build declaration:** `tests/CMakeLists.txt`  
> **Language baseline:** C++20

---

## 1. Purpose

`EventQueueTests.cpp` is the focused behavioral verification boundary for the bounded, in-process task queue used by Level 1 EventBus. It must prove that queue admission, overflow, blocking, priority selection, closure, ownership transfer, and queue-local observability obey the public contract under ordinary and concurrent use.

The test executable must validate externally observable behavior through the public `GPlatform::Events::EventQueue` API. It must not test private implementation details, duplicate production algorithms, or rely on source-code layout to infer correctness.

The test suite must answer these questions with executable assertions:

1. Was a submitted callable accepted, rejected, timed out, or refused because the queue was closed?
2. Does the queue remain within its configured finite capacity?
3. Does each overflow policy preserve the tasks it promises to preserve?
4. Can a blocked producer make progress when capacity becomes available?
5. Does closure release blocked producers and consumers without deadlock?
6. Are Critical tasks protected from lossy queue operations?
7. Does priority selection behave according to the priority and aging contract without starving eligible lower-priority work indefinitely?
8. Is each accepted callable transferred to at most one consumer?
9. Do metrics describe the queue state and cumulative outcomes accurately?
10. Are boundary cases, invalid inputs, and concurrent state transitions deterministic and bounded?

The suite is a contract test for the queue, not a general EventBus integration suite.

## 2. Ownership and responsibility boundaries

| Concern | Owner |
|---|---|
| Test scenarios and assertions in this file | `EventQueueTests.cpp` |
| Public queue operations and result types | `EventQueue.hpp` |
| Capacity and overflow policy vocabulary | `EventQueuePolicy.hpp` |
| Priority enumeration | `EventPriority.hpp` |
| Queue implementation and synchronization | `src/EventQueue.cpp` |
| Latency histogram primitive | `EventMetrics.hpp` |
| Test executable and CTest registration | `tests/CMakeLists.txt` |
| Multi-threaded EventBus publication/subscription integration | `EventConcurrencyTests.cpp` |
| Worker creation, execution loop, and thread joining | Dispatch/execution owner, not EventQueue |
| Routing, subscriber selection, retry, persistence, and dead-letter behavior | Corresponding EventBus components |

The test must consume the public target `GPlatform::Events` through the target declared by the owning EventBus CMake project. It must not compile `EventQueue.cpp` directly into a second test-only library or link to private implementation objects.

The queue is deliberately a small hand-off primitive. The tests must not assign it responsibilities it does not own.

## 3. Scope and non-goals

### 3.1 In scope

- Construction and policy validation.
- Positive bounded capacity and depth invariants.
- `Push` and both `PushFor` overloads.
- `QueuePushStatus` outcome semantics.
- `RejectNewest`, `DropOldest`, and `BlockProducer`.
- Critical-task protection.
- Priority-aware retrieval and age-based promotion.
- `WaitPop` behavior for empty, open, closed, and draining queues.
- `Close(true)` and `Close(false)`.
- Producer/consumer wake-up and shutdown races.
- Single-consumer and multiple-consumer ownership transfer.
- Queue-local counters, gauges, and enqueue-to-dispatch latency snapshot.
- Exception-safe ownership of callable objects during admission, displacement, retrieval, and closure.

### 3.2 Explicitly out of scope

This test file must not claim to verify:

- EventBus publication, routing, schema validation, or subscriber fan-out.
- Worker-pool creation, execution, cancellation, or joining.
- Callback exception handling or retry behavior.
- Durable storage, journal recovery, outbox acknowledgement, or dead-letter persistence.
- Distributed transport, network delivery, or exactly-once semantics.
- Cross-process ordering or persistence of queued `std::function` objects.
- The lifetime of objects captured by reference inside user callables.

Those contracts belong to their respective EventBus tests and implementation owners. A queue admission result of `Accepted` means only that the callable has been retained in memory; it is not a delivery or execution acknowledgement.

## 4. Public contract that tests must respect

The relevant public types are:

- `QueuePushStatus::{Accepted, Full, TimedOut, Closed}`.
- `QueueOverflow::{RejectNewest, DropOldest, BlockProducer}`.
- `EventPriority::{Critical, High, Normal, Low, Background}`.
- `EventQueuePolicy{capacity, overflow}`.
- `EventQueueMetricsSnapshot`.
- `EventQueue::Push`, `PushFor`, `WaitPop`, `Close`, `Size`, and `Metrics`.

The public API currently exposes a boolean `Push` convenience interface and detailed `PushFor` outcomes. The test suite must verify both rather than assuming the boolean interface is sufficient.

### 4.1 Admission semantics

| Outcome | Required observable meaning |
|---|---|
| `Accepted` | The callable has been moved into the queue and consumes one queue slot. |
| `Full` | The call did not admit the task because a non-blocking capacity decision refused it, or because the current status vocabulary has no separate invalid-input value. |
| `TimedOut` | A finite blocking wait expired before capacity became available. |
| `Closed` | Closure won the admission race; the task was not admitted. |

Required invariants:

- `Push(task)` uses Normal priority.
- `Push(task, priority)` uses the supplied priority.
- `Push` returns true if and only if the corresponding admission result is `Accepted`.
- A successful admission increases the pending depth by one unless the same operation displaced an older eligible task under `DropOldest`.
- An unsuccessful admission must not leave the incoming callable queued.
- A producer must use the returned result, not a prior `Size()` or `Metrics()` snapshot, to determine whether admission succeeded.
- The optional `dropped` output of `PushFor` must be initialized to zero and report only the number of queued entries displaced by that call.
- A finite timeout bounds the capacity wait only. It does not bound queue residence time or task execution time.
- A zero timeout must not wait for capacity.
- Negative timeouts and empty callables must be rejected without corrupting queue state.
- Invalid priority values must not be admitted.

The current status enum has no dedicated invalid-input outcome. Tests must document and assert the implementation's established mapping without treating invalid input as a successful admission. A future dedicated status requires an explicit API compatibility decision.

### 4.2 Capacity and overflow

For a queue with capacity `C`, the invariant is always:

`0 <= Size() <= C`

**RejectNewest**

- When space exists, admit the incoming task.
- When full, reject the incoming task with `Full`.
- Preserve all previously queued tasks and their relative identity.
- Increment the rejection count for a full rejection.
- Do not increment the dropped count for a rejected incoming task.

**DropOldest**

- When space exists, admit normally.
- When full, select an eligible queued task for displacement according to the documented priority-aware rule.
- Never displace a Critical queued task.
- If no eligible queued task exists, reject the incoming task rather than displacing a Critical task.
- Report the displacement through the per-call `dropped` output and cumulative metrics.
- Preserve every non-displaced task exactly once.
- Verify the actual retrieved callable identities, not merely the final queue depth.

**BlockProducer**

- When full, a producer waits until capacity becomes available, the queue closes, or its finite timeout expires.
- A consumer retrieval must notify waiting producers so that an eligible producer can make progress.
- Closure must wake blocked producers.
- A timed-out producer must not insert its callable later as a delayed side effect.
- A producer that returns `Closed` must not have its task inserted.
- Tests must prove the outcome with futures/promises and bounded waits, not by assuming that a sleep means a thread reached a particular state.

### 4.3 Priority and fairness

The priority order is:

`Critical > High > Normal > Low > Background`

The queue selects work by effective priority and the documented age-based promotion rule. The test suite must verify:

- Critical work is selected ahead of lower-priority work when effective priority dictates.
- Equal effective priorities preserve the documented FIFO tie-break.
- Older work receives promotion according to the aging policy.
- Sustained higher-priority arrivals do not permanently starve eligible lower-priority work.
- Critical tasks retain their special protection during overflow and non-draining closure.
- A retrieved task is no longer part of queue depth or future selection.

Tests must avoid fragile assumptions about wall-clock scheduling. If the aging threshold is timing-based, use bounded deadlines, a controlled workload, and tolerances that are appropriate for supported platforms. Prefer a test seam for time only if it can remain private to tests and does not expand the public runtime API. Do not make the default suite depend on long arbitrary sleeps.

### 4.4 Closure and draining

**`Close(true)`**

- Transitions the queue to closed exactly once.
- Rejects every later producer admission with `Closed`.
- Preserves already queued entries for retrieval.
- Wakes all waiting consumers and producers.
- Allows consumers to retrieve the remaining entries.
- Makes `WaitPop` return false once the queue is closed and empty.

**`Close(false)`**

- Transitions the queue to closed exactly once.
- Rejects later producer admission.
- Removes pending non-Critical entries and accounts for them as dropped.
- Preserves pending Critical entries for retrieval.
- Wakes every blocked producer and consumer.
- Returns the number of entries removed by that close operation.
- Must not remove work already transferred to a consumer.

Repeated close calls must be idempotent with respect to queue state and must not count the same task as dropped more than once. Tests must explicitly cover close racing with a blocked producer, close racing with a consumer, and repeated close calls.

## 5. Metrics contract

The suite must validate the public `EventQueueMetricsSnapshot` as a coherent queue-local snapshot.

| Field | Required meaning |
|---|---|
| `depth` | Number of pending entries at snapshot time. |
| `capacity` | Configured finite capacity. |
| `highWatermark` | Greatest observed pending depth during this queue's lifetime. |
| `criticalDepth` | Number of currently pending Critical entries. |
| `accepted` | Cumulative successful admissions. |
| `rejected` | Cumulative refused admissions, including closed/full/timeout outcomes according to implementation contract. |
| `dropped` | Cumulative queued entries discarded by overflow or non-draining closure. |
| `blockedProducers` | The documented blocked-producer measurement; tests must distinguish a cumulative count from a live gauge. |
| `closed` | Whether the queue has entered its terminal closed state. |
| `enqueueToDispatch` | Latency histogram for entries transferred from enqueue to retrieval. |
| `oldestEventAgeMicros` | Age of the oldest currently pending entry, or zero when none is pending. |

Required relationships and checks:

- `depth` equals `Size()` at a quiescent observation point.
- `depth` never exceeds `capacity`.
- `highWatermark` is monotonic and never exceeds capacity.
- `criticalDepth` never exceeds depth.
- `accepted` increments only for successful admission.
- `dropped` increments only when a previously queued entry is removed by a lossy policy.
- `rejected` does not count a task as accepted.
- Retrieval reduces depth and contributes one enqueue-to-dispatch observation.
- A queue with no pending entries reports zero oldest-event age.
- A closed snapshot remains closed after all pending work is drained.
- Metrics reads do not mutate queue state or wake producers as a side effect.

Because concurrent operations may occur between independent metric reads, tests that compare several fields must establish a quiescent point or otherwise account for snapshot timing. Do not assert impossible cross-field atomicity unless the API explicitly promises it.

## 6. Required test matrix

The test source should be organized into small, named scenarios. A single `main` function is acceptable only if each scenario remains independently understandable and failures identify the violated contract. A lightweight local assertion helper is acceptable; do not add a third-party test framework solely for this file without an explicit project-wide decision.

### 6.1 Construction and validation

- Default construction uses the documented default policy and finite capacity.
- Explicit positive capacity is honored.
- Zero capacity throws the documented exception.
- An unknown `QueueOverflow` enumerator is rejected.
- Failed construction leaves no partially published worker or resource because EventQueue owns none.

### 6.2 Basic admission and retrieval

- Empty queue reports size zero.
- Normal `Push` succeeds when capacity exists.
- Priority `Push` preserves the submitted priority.
- Each admitted callable is returned by `WaitPop` exactly once.
- `WaitPop` transfers the callable to the caller but does not execute it.
- The test executes the returned callable explicitly and checks its side effect.
- Empty `std::function` and invalid priority do not change queue contents.
- Moved-from callables and move-only captured state are handled according to `std::function`'s copyability constraints without accidental duplicate execution.

### 6.3 RejectNewest

- Capacity one rejects the second pending task.
- The first task remains retrievable.
- The rejected task's side effect never occurs.
- Depth, high-water mark, accepted, rejected, and dropped counters match the contract.
- A rejected push does not alter FIFO order among already accepted tasks.

### 6.4 DropOldest and Critical protection

- A full queue displaces the correct eligible entry.
- The incoming task is admitted only when a non-Critical victim exists.
- Critical entries are never displaced.
- An all-Critical full queue rejects the incoming task.
- Per-call dropped count starts at zero and reports the exact number displaced.
- Mixed-priority queues verify the documented victim selection and tie-breaking.
- The retrieved sequence proves that the intended task, not merely some task, was removed.

### 6.5 Blocking, timeout, and producer wake-up

- A producer blocks when the queue is full under `BlockProducer`.
- Removing one entry permits the blocked producer to complete.
- A zero-duration attempt does not wait.
- A finite timeout returns `TimedOut` within a bounded upper limit and does not later enqueue.
- Closing a full queue releases a blocked producer with `Closed`.
- Several blocked producers are all released when closure makes their wait predicate true.
- Repeated notifications and spurious wakeups do not cause false admission or lost wake-ups.
- No test leaves an asynchronous future or thread unjoined on failure.

Use synchronization primitives (promises, latches, barriers, condition variables, or explicit observable state) to coordinate test phases. Sleeps may be used only as bounded timing tolerances, never as the sole proof that a thread is blocked or that a race occurred.

### 6.6 Consumer behavior and closure

- A consumer waiting on an empty open queue remains blocked until work arrives or closure occurs.
- A producer notification wakes a waiting consumer.
- `Close(true)` allows pending tasks to drain in the documented order.
- `Close(false)` removes non-Critical pending tasks and preserves Critical tasks.
- Waiting consumers all wake when the closed queue becomes empty.
- `WaitPop` returns false after closed-and-empty.
- Repeated `Close(true)` and `Close(false)` calls do not resurrect, double-drop, or double-count tasks.
- A consumer that already retrieved a task can finish its own callable independently of queue closure.

### 6.7 Priority, ordering, and starvation

- Each priority value is exercised.
- Higher effective priority wins over lower effective priority.
- Equal effective priority uses the specified FIFO tie-break.
- Aging promotes older lower-priority work as specified.
- A sustained stream of higher-priority arrivals does not starve an older Background task indefinitely.
- The test has a strict timeout and a reproducible producer shutdown path.
- Test failure cannot strand a producer thread.

### 6.8 Metrics and latency

- Snapshot fields are checked at empty, partially full, full, after rejection, after displacement, after retrieval, and after closure.
- High-water mark remains monotonic.
- Critical depth tracks pending Critical entries only.
- Dropped and rejected are not conflated.
- Enqueue-to-dispatch count increments on retrieval, not on callable execution.
- Oldest pending age is nonzero only when a pending task has measurable age and returns to zero when empty.
- Counter assertions are performed after synchronization or quiescence.

### 6.9 Concurrency and ownership

- Multiple producers can submit unique task IDs without corrupting queue state.
- Multiple consumers collectively retrieve each admitted ID no more than once.
- Every accepted ID is either retrieved once or accounted for by a documented lossy operation.
- No rejected ID is retrieved.
- The queue never exceeds capacity under contention.
- Concurrent close and push produce only valid linearized outcomes.
- Concurrent close and wait-pop do not deadlock.
- Callable destruction caused by rejection, displacement, or closure does not execute user task bodies.
- No user callable is invoked while the internal queue mutex is held.

The focused suite should keep these cases bounded. Broader EventBus publication/subscription churn and system-wide concurrency belong in `EventConcurrencyTests.cpp`.

## 7. Determinism, timeouts, and failure diagnostics

Every blocking or concurrent scenario must have an explicit upper bound. A failed assertion must not leave the process hanging.

Required practices:

- Use futures with finite `wait_for` deadlines and always consume their results.
- Use RAII thread ownership or a cleanup path that joins every started thread.
- Use atomics with explicit memory ordering where cross-thread visibility requires it.
- Avoid unsynchronized reads/writes of shared test state.
- Use unique task identifiers rather than relying only on aggregate counts.
- Do not use detached threads.
- Do not depend on a particular OS scheduler interleaving.
- Do not make a test pass merely because a timeout elapsed.
- Keep normal tests short; put intentionally long or probabilistic stress workloads in the separately gated stress profile.
- On failure, report the scenario and relevant state (capacity, depth, status, task ID, and metric snapshot where useful).

The test target must retain active assertions in every configuration in which it is expected to validate behavior. The current EventBus test CMake configuration explicitly undefines `NDEBUG`; that protection must remain in force for this executable.

## 8. Build and test integration

The owning CMake file must declare the executable as:

- **Target:** `EventQueueTests`
- **Source:** `EventQueueTests.cpp`
- **Link dependency:** `GPlatform::Events`
- **Language:** C++20
- **CTest name:** `GPlatform.Events.EventQueueTests`

It must be built and registered only when `GPLATFORM_EVENTS_BUILD_TESTS` is enabled. It must receive the selected EventBus sanitizer helper and the compiler-appropriate warning/assertion flags. It must not be accidentally included in the stress-only or fuzz-only profile unless the owning CMake contract is deliberately changed.

Typical repository-root commands:

```bash
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --target EventQueueTests --config Debug
ctest --test-dir build -R "^GPlatform\\.Events\\.EventQueueTests$" --output-on-failure -C Debug
```

For a standalone EventBus configuration, use the module's documented CMake entry point and ensure the required production dependencies (Threads and OpenSSL 3 Crypto) are available. Do not invent a second build target or bypass the owning CMake configuration.

Sanitizer profiles are selected by `GPLATFORM_EVENTS_SANITIZER` (`NONE`, `ADDRESS`, `THREAD`, or `UNDEFINED`) subject to the compiler/platform restrictions in the EventBus CMake configuration. A sanitizer run is additional evidence, not a substitute for the normal test.

## 9. Relationship to neighboring tests

| Test | Boundary |
|---|---|
| `EventQueueTests.cpp` | Deterministic queue API, admission, overflow, priority, closure, metrics, and bounded concurrency scenarios. |
| `EventConcurrencyTests.cpp` | EventBus-level concurrent publishing, subscription churn, completion accounting, and shutdown integration. |
| `EventMetricsTests.cpp` | General EventBus metric counters, dimensions, and histogram behavior. |
| `EventDeliveryExecutorTests.cpp` | Delivery execution and retry/completion semantics. |
| `EventRetrySchedulerTests.cpp` | Delayed scheduling, cancellation, and retry-worker lifecycle. |

A queue test must not reach into these components to manufacture a passing result. Cross-component behavior should be asserted in the owning integration test.

## 10. Current source snapshot and known coverage gaps

The following describes the source inspected when this document was prepared. It is a baseline observation, not the normative target and not a claim that the gaps are acceptable.

The current `EventQueueTests.cpp` contains scenarios for:

1. `RejectNewest` at capacity one, basic retrieval, queue metrics, and close on an empty queue.
2. `DropOldest` at capacity two and verification of the two surviving task effects.
3. A blocked producer released after a consumer retrieves one task.
4. A blocked producer released by `Close(false)`, with dropped/rejected metric checks.
5. Priority-aware `DropOldest` with a per-call dropped count.
6. A Background task competing with a stream of Critical tasks, intended to exercise aging/starvation prevention.

The current source is compact and uses `assert`, `std::async`, `std::thread`, atomics, and bounded future waits in selected scenarios. The current CMake target is registered as `GPlatform.Events.EventQueueTests` and is linked to `GPlatform::Events`.

The source does not yet establish the entire contract in this document. In particular, the test inventory should be expanded to cover the following gaps:

- Constructor rejection for zero capacity and invalid overflow enumerators.
- Both detailed `PushFor` overloads and every public status, including finite timeout and closed admission.
- Invalid callable, negative timeout, and invalid priority behavior.
- `Close(true)` with pending work, repeated close calls, and exact preservation of Critical tasks under `Close(false)`.
- All-Critical full queue behavior under `DropOldest`.
- Full priority ordering and deterministic FIFO tie-breaking.
- Metrics transitions across every outcome, including `criticalDepth`, latency histogram, and oldest-event age.
- Multiple waiting consumers and multiple blocked producers.
- Multi-producer/multi-consumer exactly-once retrieval accounting at the queue boundary.
- Concurrent push/close and wait-pop/close race coverage.
- A stronger synchronization strategy for the aging scenario so scheduler timing does not become the hidden test oracle.

These are test-suite completeness gaps, not assertions that the production implementation necessarily fails those behaviors. Each new test must first be checked against the actual public contract and implementation, and any discovered contract/implementation mismatch must be reported rather than hidden by weakening the assertion.

## 11. Acceptance criteria

This test file is fit for its intended role only when all of the following are true:

- [ ] It validates the public EventQueue API without private implementation access.
- [ ] It covers all three overflow policies and their edge conditions.
- [ ] It verifies every admission result and the boolean convenience API.
- [ ] It verifies queue capacity and task identity preservation.
- [ ] It verifies Critical protection for overflow and non-draining closure.
- [ ] It verifies priority ordering, aging, and starvation resistance with bounded timing.
- [ ] It verifies open, draining, and closed consumer behavior.
- [ ] It verifies blocked producer wake-up, timeout, and closure.
- [ ] It verifies metric meanings and counter relationships.
- [ ] It verifies concurrent ownership transfer without duplicate retrieval or lost accounting.
- [ ] Every thread/future has deterministic cleanup and every wait is bounded.
- [ ] Failures identify the violated scenario and useful queue state.
- [ ] CMake builds and registers the test under the stable target and CTest name.
- [ ] Assertions remain active in the configured test build.
- [ ] Normal and supported sanitizer configurations compile and execute successfully on their supported toolchains.
- [ ] Test execution results are recorded separately from source inspection and compilation evidence.

## 12. Evidence and maintenance rules

A passing `EventQueueTests` run proves only the scenarios actually executed in that build configuration. It does not prove EventBus durability, distributed delivery, system-wide deadlock freedom, or production performance.

Whenever the public queue API, policy, priority semantics, metrics, or close behavior changes:

1. Update the corresponding contract documentation.
2. Update this test specification if the verification boundary changes.
3. Add or revise executable assertions in `EventQueueTests.cpp`.
4. Preserve the stable CTest name unless a deliberate migration updates all consumers.
5. Run the focused test and relevant sanitizer profile where supported.
6. Record exact commands, environment, and outcomes.
7. Keep unexecuted platform configurations explicitly marked **Not run**.

Do not change this document to describe a weaker behavior merely because the implementation currently lacks the stronger guarantee. This file defines the intended quality bar; implementation gaps must remain visible until resolved.
