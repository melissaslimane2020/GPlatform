# EventRetrySchedulerTests — Test Contract and Engineering Specification

> **Document type:** normative test-design specification  
> **Owning module:** Level 1 Foundation / EventBus  
> **Test source:** `Levels/Level_1_Foundation/EventBus/tests/EventRetrySchedulerTests.cpp`  
> **Companion implementation:** `Levels/Level_1_Foundation/EventBus/src/EventRetryScheduler.cpp`  
> **Public contract:** `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventRetryScheduler.hpp`

This document defines what the `EventRetrySchedulerTests.cpp` test must prove when the scheduler is treated as a production-grade component. It is a target-state contract, not a claim that every scenario described here is already implemented or currently passes.

The test must verify observable guarantees through the public API. It must not depend on private `State` layout, priority-queue representation, mutex placement, worker implementation details, or incidental scheduling behavior.

---

## 1. Purpose and quality objective

`EventRetrySchedulerTests` protects the correctness, temporal behavior, concurrency safety, lifecycle, and failure accounting of the EventBus delayed-task scheduler.

The scheduler is a low-level execution service used by higher-level delivery logic. Its job is to accept a valid callable with a non-negative delay, assign a stable task identifier, make the task eligible at the requested deadline, allow pending work to be cancelled, expose a coherent operational snapshot, and terminate according to an explicit shutdown policy.

The test suite must make regressions visible in at least these dimensions:

- **Scheduling correctness:** valid tasks are accepted and become eligible no earlier than their deadline, subject to normal scheduler and operating-system latency.
- **Ordering:** tasks with equal deadlines follow the documented tie-breaking rule; tasks with different deadlines are not executed ahead of an earlier eligible task merely because they were inserted later.
- **Cancellation:** a pending task can be cancelled, cannot be cancelled twice, and does not execute after cancellation has won the race against dispatch.
- **Concurrency:** concurrent scheduling, cancellation, snapshot reads, and shutdown do not corrupt state, deadlock, duplicate execution, or lose accepted work outside the selected shutdown policy.
- **Failure isolation:** a throwing task is accounted for as failed and does not terminate the worker or prevent unrelated tasks from progressing.
- **Lifecycle:** shutdown rejects new work, applies the selected pending-work policy, waits for worker termination where required, and remains safe when invoked repeatedly.
- **Observability:** snapshots report coherent pending, executed, failed, running, and stopping state according to the public contract.
- **Resource safety:** worker threads and task captures are released, and tests leave no background work or external artifacts behind.

The test is not a benchmark and must not infer performance guarantees from a small number of wall-clock samples.

## 2. Ownership and dependency boundaries

| Concern | Owner / boundary |
|---|---|
| Public scheduler API | `EventRetryScheduler.hpp` |
| Scheduler implementation | `src/EventRetryScheduler.cpp` |
| Scheduler behavioral verification | `tests/EventRetrySchedulerTests.cpp` |
| Retry count and delay policy | `EventRetryPolicy.hpp/.cpp` |
| Delivery-attempt orchestration | `EventDeliveryExecutor.hpp/.cpp` |
| Test target and CTest registration | `tests/CMakeLists.txt` |
| Module build options and sanitizer selection | `EventBus/CMakeLists.txt` |
| EventBus-wide responsibilities | `EventBus/README.md` |
| Test-suite conventions | `tests/README.md` |

The scheduler test must link against the public EventBus target, `GPlatform::Events`. It must not compile the scheduler implementation source directly or duplicate production dependencies.

### 2.1 What this test owns

This test owns the scheduler contract: delayed task admission, task identity, dispatch, cancellation, task exception containment, scheduler counters, snapshot consistency, shutdown semantics, and scheduler-specific concurrency races.

### 2.2 What this test does not own

- Retry attempt limits, exponential backoff, jitter calculation, or retry exhaustion. Those belong to `EventRetryPolicy` and its tests.
- Event delivery outcomes, dead-letter persistence, completion callback policy, or event acknowledgement semantics. Those belong to `EventDeliveryExecutor` and the relevant EventBus tests.
- Event routing, subscription lifecycle, middleware ordering, transport reliability, or distributed delivery.
- Private implementation layout or a particular queue/container algorithm.

Integration between the scheduler and delivery executor should be verified by `EventDeliveryExecutorTests`; this test should remain focused on the scheduler itself.

## 3. Public contract to be protected

The current public interface exposes:

- `RetryTaskId`: an unsigned task identifier; zero is the invalid/rejection sentinel.
- `Schedule(milliseconds delay, Task task)`: admission of a delayed callable.
- `Cancel(RetryTaskId id)`: cancellation of a task that is still pending.
- `Shutdown(bool executePending = false)`: scheduler termination with an explicit pending-work policy.
- `Snapshot()`: a read-only operational snapshot containing `pending`, `executed`, `failed`, `running`, and `stopping`.

The tests must assert only guarantees that are part of the documented public contract. If a guarantee is not yet specified, it must be decided and documented before a test makes it a compatibility requirement.

### 3.1 Admission and task identity

The target contract must establish that:

1. A non-empty callable with a non-negative delay can be accepted while the scheduler is accepting work.
2. An accepted task receives a non-zero identifier.
3. Identifiers are unique among accepted tasks during the lifetime of a scheduler instance.
4. An empty callable is rejected using the documented rejection result.
5. A negative delay is rejected without queueing or executing the callable.
6. Scheduling after shutdown begins is rejected.
7. Identifier exhaustion or any other inability to safely represent a new identifier is handled as a rejection, never as identifier reuse or silent acceptance.
8. A rejected task is never invoked.
9. Rejection does not corrupt the state of already accepted tasks.

Tests must not assume identifiers are contiguous unless contiguity is explicitly promoted to a public guarantee.

### 3.2 Time model

Deadlines must be based on a monotonic clock. Wall-clock adjustments, local time-zone changes, daylight-saving transitions, or changes to the system calendar must not make a scheduled task run early or extend its delay unexpectedly.

For a task scheduled at time (t_s) with delay (d), the earliest permitted start is:

[
t_{start} geq t_s + d
]

The scheduler is not required to start a task at the exact deadline. Operating-system scheduling, worker wake-up latency, and the execution of an earlier task may delay it.

Tests must therefore distinguish:

- **Safety:** no execution before the deadline.
- **Liveness:** an eligible task eventually executes when the worker is healthy and shutdown policy permits it.
- **Latency:** the amount of delay beyond the deadline, which is not an exact correctness assertion in a unit test.

Zero-delay work must be treated as eligible immediately, not as a promise of synchronous execution on the calling thread.

### 3.3 Ordering

The contract must define a deterministic ordering rule for tasks that have the same effective deadline. A stable insertion-order tie-break is the preferred rule because it makes behavior reproducible and auditable.

For distinct deadlines, the scheduler should dispatch the earliest eligible task first. A task that is already running cannot be preempted by a newly scheduled earlier-deadline task.

The test must use synchronization and sufficiently separated deadlines to prove ordering. It must not infer a strict order from tasks whose deadlines are effectively indistinguishable at the clock resolution used by the test.

### 3.4 Cancellation linearization

Cancellation is a race between the caller and worker. The test must define and verify a clear linearization boundary:

- If cancellation succeeds while the task is pending, that task must not subsequently begin execution.
- If dispatch has already won and the task has transitioned to running, cancellation must report that it did not cancel the task.
- A task must never be both successfully cancelled and executed.
- Cancelling an unknown identifier, zero, an already cancelled task, or a completed task must return the documented negative result.
- Repeated cancellation must be harmless.
- Cancellation of one task must not affect another task.

The contract must not promise that cancellation can interrupt a callable that has already started. Cooperative interruption, if ever needed, requires a separate API and explicit semantics.

A race test must coordinate the competing operations with barriers, latches, promises, or equivalent synchronization. It must verify the allowed outcomes rather than assuming which thread wins.

## 4. Snapshot and accounting semantics

The snapshot is an operational view, not a synchronization primitive for controlling the scheduler.

The contract must define each field precisely:

| Field | Required meaning |
|---|---|
| `pending` | Number of accepted tasks that have not reached a terminal state and have not begun execution. |
| `executed` | Number of task invocations that completed without an uncaught task exception. |
| `failed` | Number of task invocations that terminated through an exception caught by the scheduler. |
| `running` | Whether a task invocation is currently executing on the worker. |
| `stopping` | Whether shutdown has been requested and new scheduling is no longer accepted. |

The implementation may update several fields while holding an internal lock, but callers must observe a coherent snapshot rather than torn or internally contradictory values.

The following invariants must be checked at stable observation points:

- `pending` is never negative and never exceeds the number of tasks accepted but not terminally resolved.
- A task contributes to exactly one terminal execution counter: `executed` or `failed`.
- A cancelled task contributes to neither execution counter.
- A task is not counted as pending after it has begun execution.
- `stopping` remains true after shutdown has begun.
- Once the worker has fully terminated, `running` is false.
- Repeated snapshot reads are safe while other threads schedule, cancel, execute, or shut down tasks.

A snapshot taken during a transition may reflect either side of that transition if the API documents a linearizable snapshot boundary. Tests must not assert impossible intermediate combinations or rely on the exact instant at which a worker changes state.

## 5. Task execution and exception containment

The worker must isolate task failures from scheduler infrastructure.

Required scenarios:

1. A normal task executes once and increments the successful execution count once.
2. A task throwing a standard exception increments the failure count once.
3. A task throwing a non-standard exception is also contained and counted as a failure.
4. A throwing task does not terminate the worker.
5. A later healthy task still executes after an earlier task throws.
6. A task is never invoked more than once.
7. The scheduler does not count a failed task as a successful execution.
8. A task's exception does not escape the worker thread and trigger process termination.
9. Task captures are released when the task reaches a terminal state or is discarded by shutdown.

The test should use atomics for cross-thread counters and explicit completion signals to wait for task outcomes. It must not read or write ordinary shared variables concurrently without synchronization.

If the public API later adds error callbacks or exception diagnostics, those require explicit tests for callback isolation and reentrancy. They must not be inferred from the current counter-only interface.

## 6. Shutdown contract

Shutdown is a terminal lifecycle transition. The test must protect both supported policies and their interaction with running work.

### 6.1 Common guarantees

- Shutdown is idempotent: repeated calls do not crash, double-join, corrupt state, or resurrect the worker.
- Once shutdown begins, new scheduling attempts are rejected.
- The scheduler does not start work that the selected policy requires it to discard.
- The worker is joined before ordinary destruction completes, except for a separately specified and safely implemented worker-thread self-shutdown case.
- A completed shutdown leaves no scheduler-owned background worker operating on destroyed state.
- Snapshot remains safe to call after shutdown.
- The destructor performs the documented non-draining shutdown behavior and leaves no pending work executing after object destruction returns.

### 6.2 `Shutdown(false)`: discard pending work

The target behavior is:

1. Stop accepting new tasks.
2. Discard all tasks that have not started.
3. Do not invoke discarded task callables.
4. Allow a task that was already running to finish normally; do not pretend that a running callable was cancelled.
5. Wait for the worker to exit before returning when called from a non-worker thread.
6. Report zero pending tasks after shutdown has completed.
7. Preserve accurate execution/failure counts for work that actually ran.

A dedicated test must block a running task on a controllable synchronization primitive, queue one or more additional tasks, initiate shutdown from another thread, and prove that pending tasks are discarded while the already-running task is allowed to finish. It must then release the running task and verify shutdown completion.

### 6.3 `Shutdown(true)`: drain pending work

The target behavior must be explicitly specified. The recommended contract is to drain every task accepted before shutdown, in scheduler order, without accepting new work. The project must decide whether original delays remain in force or whether shutdown makes pending tasks immediately eligible. That decision must be documented and tested consistently.

The test must verify:

- Every task covered by the drain contract executes exactly once.
- No task scheduled after shutdown begins is accepted.
- Task failures are accounted for and do not prevent the remaining drain work from following the defined policy.
- Shutdown returns only after the required drain and worker termination are complete.
- Pending and running state are consistent after return.

The test must not assume a drain timing policy that the public API has not yet documented.

### 6.4 Shutdown races and reentrancy

The test suite must cover concurrent calls to `Shutdown`, and the race between `Schedule` and shutdown. Every accepted task must have a well-defined outcome under the chosen policy; every rejected task must remain uninvoked.

Calling shutdown from inside a task running on the worker is a special case. The API must explicitly define whether this is supported. If supported, it must avoid self-join, use-after-free, detached-worker access to destroyed state, and indefinite waits. If unsupported, it must reject or safely document that usage rather than relying on undefined lifecycle behavior.

Tests for this case must use a bounded completion mechanism and must never leave a detached thread accessing test-owned objects.

## 7. Required scenario inventory

The following cases form the minimum behavioral matrix. They should be implemented as focused test sections or helper-driven cases within the single CTest executable.

| ID | Scenario | Essential assertions |
|---|---|---|
| ERS-001 | Construct and initial snapshot | Initial counters are zero; scheduler is not stopping; snapshot is safe. |
| ERS-002 | Zero-delay task | Accepted with non-zero ID; invoked exactly once; successful counter advances. |
| ERS-003 | Positive-delay task | Not invoked before deadline; eventually invoked once. |
| ERS-004 | Multiple deadlines | Earlier eligible work precedes later work, subject to the documented running-task rule. |
| ERS-005 | Equal-deadline ordering | Stable tie-break is respected when the contract promises it. |
| ERS-006 | Empty callable | Rejected; no invocation; no counter change. |
| ERS-007 | Negative delay | Rejected; no invocation; no pending entry. |
| ERS-008 | Unique identifiers | Concurrently accepted tasks receive distinct non-zero IDs. |
| ERS-009 | Cancel pending task | Cancellation succeeds; callable never runs. |
| ERS-010 | Cancel unknown/zero ID | Returns the documented negative result. |
| ERS-011 | Cancel twice | First successful cancellation is not reported as a second success. |
| ERS-012 | Cancel after completion | Completed work cannot be retroactively cancelled. |
| ERS-013 | Cancel versus dispatch race | Exactly one legal winner; no cancelled task begins afterward. |
| ERS-014 | Standard exception | Failure counter advances once; worker survives. |
| ERS-015 | Non-standard exception | Failure is contained and counted once. |
| ERS-016 | Healthy task after failure | Later task executes successfully. |
| ERS-017 | Snapshot during activity | Concurrent snapshots remain safe and internally coherent. |
| ERS-018 | Shutdown(false) with pending work | Pending callables are discarded; running callable is handled by contract. |
| ERS-019 | Shutdown(true) | Drain behavior matches the documented delay and ordering policy. |
| ERS-020 | Schedule after shutdown | Rejected and never invoked. |
| ERS-021 | Repeated shutdown | Idempotent; no double-join or state corruption. |
| ERS-022 | Concurrent schedule and shutdown | Each submission is either accepted with a policy-defined outcome or rejected; no lost accounting. |
| ERS-023 | Concurrent cancellation | No duplicate execution and no inconsistent terminal state. |
| ERS-024 | Task capture lifetime | Captured resources are released after completion, cancellation, or discard. |
| ERS-025 | Worker termination | Shutdown/destruction leaves no scheduler-owned worker running. |
| ERS-026 | Independent scheduler instances | One instance's shutdown or failure does not affect another. |

The suite may split these into helper functions for readability, but failures must identify the scenario ID or an equally clear scenario name.

## 8. Deterministic asynchronous test design

Concurrency tests must be deterministic in their synchronization, even though worker scheduling is asynchronous.

### 8.1 Preferred synchronization tools

Use:

- `std::promise` and `std::future` for one-shot completion signals.
- `std::latch` or `std::barrier` for coordinated start and race windows.
- `std::condition_variable` for controlled blocking and release.
- `std::atomic` for independent cross-thread counters and flags.
- `std::chrono::steady_clock` for elapsed-time and deadline assertions.

Every wait must have a finite timeout. A timeout is a test failure with a useful diagnostic, not permission to continue with incomplete state.

### 8.2 Avoid timing-luck assertions

Do not use repeated short sleeps as the primary proof that a task has or has not executed. A bounded polling loop may be used as a fallback for an API that exposes no completion signal, but it must:

- Use a monotonic deadline.
- Have a generous platform-aware timeout.
- Fail with the observed snapshot and scenario context.
- Avoid asserting exact scheduling latency.
- Not race on ordinary shared variables.

For a not-before-deadline test, record the task's actual start time from inside the callable using `steady_clock`, signal completion, and assert that the recorded time is not earlier than the computed deadline. Allow generous tolerance for the test harness itself; do not require execution at the deadline.

For cancellation, schedule a task sufficiently far in the future, cancel it, then use a separate bounded observation interval and shutdown to prove that it never ran. A successful cancellation result is the primary assertion; the observation window is supporting evidence, not the sole proof.

### 8.3 Test-owned state

All data observed by worker callbacks must outlive those callbacks. Use shared ownership or stack objects whose lifetime is protected by a completed shutdown/join boundary. Never capture references to local variables that may leave scope while a task remains pending.

A test must not destroy a promise, mutex, condition variable, atomic, or output buffer while a worker callback can still access it.

## 9. Concurrency and race matrix

The scheduler is a shared service. The test must exercise meaningful concurrency, not merely run one task on a worker thread.

### 9.1 Concurrent scheduling

Start multiple producer threads behind a barrier. Each schedules a bounded number of tasks. Verify:

- Every accepted ID is non-zero and unique.
- Every accepted task has exactly one terminal outcome, unless a documented shutdown policy discards it.
- No callback executes more than once.
- Successful and failed counters reconcile with observed invocations.
- The scheduler remains responsive to snapshots and cancellation during submission.

### 9.2 Concurrent cancellation

Schedule a known set of delayed tasks, then let multiple cancelling threads race over disjoint and overlapping identifier sets. Verify that each task has at most one successful cancellation and no successfully cancelled task is invoked.

The test must not require every cancellation attempt to succeed. A worker may legitimately win the dispatch race for an eligible task.

### 9.3 Schedule/cancel/shutdown interaction

Exercise these operations concurrently under bounded workloads. Record the return value of every admission and cancellation operation. After shutdown completes, reconcile accepted tasks into the documented terminal categories:

- executed successfully;
- executed and failed;
- cancelled before dispatch;
- discarded by the selected shutdown policy.

There must be no unaccounted accepted task and no invocation of a rejected task.

### 9.4 Snapshot contention

Read snapshots from multiple threads while producer and cancellation threads operate. The test must prove the operation is safe and that stable post-quiescence values reconcile with the recorded task outcomes.

Do not compare two snapshots and assume counters cannot change between reads while work is active.

### 9.5 Multiple instances

Construct at least two independent scheduler instances. Block or shut down one while scheduling and executing work on the other. Verify that state, counters, identifiers, and worker lifecycle remain instance-local.

## 10. Failure handling and diagnostic quality

A test failure must identify:

- scenario ID/name;
- expected result;
- actual result or snapshot;
- task identifier when applicable;
- whether the task was accepted, cancelled, invoked, or discarded;
- relevant timeout duration;
- shutdown policy in effect.

Do not swallow unexpected exceptions in test code. A task exception expected by a scenario must be asserted through scheduler accounting and subsequent worker liveness, not silently ignored by the test harness.

The test executable must return a non-zero exit status when an invariant fails. Assertions must remain enabled in every supported test configuration. The parent test CMake configuration currently applies `-UNDEBUG` or `/UNDEBUG`; this test must preserve that contract.

## 11. Resource, isolation, and cleanup rules

This scheduler test should not need persistent files, network services, external processes, or developer-specific paths. It should remain self-contained.

- Every created scheduler must reach a completed shutdown before test-owned callback state is destroyed.
- Every producer/canceller thread must be joined.
- Every blocked callback must be released on both success and failure paths.
- Every future wait must be bounded.
- No test may leave a detached thread operating on test-owned state.
- No test may depend on another CTest executable having run first.
- No test may depend on the current working directory.
- No global mutable fixture may be shared across independently running test processes.
- Test workloads must be bounded to avoid hanging CI or consuming unbounded resources.

Use small task counts for ordinary contract tests. Put extended randomized or high-volume workloads in a separately named stress target if their runtime is unsuitable for the normal suite.

## 12. Sanitizer and platform expectations

The test target must inherit the sanitizer profile selected by the EventBus module through the existing helper in `EventBus/CMakeLists.txt`.

Recommended validation profiles:

- **AddressSanitizer:** lifetime, invalid access, and heap safety.
- **UndefinedBehaviorSanitizer:** undefined behavior in task and lifecycle paths.
- **ThreadSanitizer:** races among scheduling, cancellation, snapshot, worker execution, and shutdown on supported GCC/Clang environments.

Sanitizer support depends on compiler, operating system, and runtime. A profile that is unsupported on the active toolchain must fail configuration with an actionable message; the test must not silently claim sanitizer coverage.

The normal test must remain portable across supported EventBus platforms and must not add a test-only production dependency.

## 13. Build and execution workflow

The following commands describe local verification from the repository root. They do not invoke GitHub Actions or any other CI workflow.

### Configure the EventBus test suite

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
```

### Build only this test

```powershell
cmake --build build --config Debug --target EventRetrySchedulerTests
```

### Run only this test

```powershell
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\.EventRetrySchedulerTests$" --output-on-failure
```

### Run the EventBus test group

```powershell
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\." --output-on-failure
```

For a single-configuration generator, omit or adapt `-C Debug` according to the generator. Build and test configurations must match for multi-configuration generators.

These commands are usage guidance, not evidence that a build or test run has been performed.

## 14. Acceptance criteria

The test is acceptable as a production-grade scheduler contract only when all applicable items below are demonstrated:

1. Valid scheduling returns unique non-zero IDs; invalid inputs are rejected without side effects.
2. Positive delays are never violated by early execution.
3. Zero-delay tasks eventually execute exactly once under normal operation.
4. Ordering follows the explicitly documented deadline and tie-breaking rules.
5. Cancellation has a clear race boundary and a successful cancellation prevents later invocation.
6. Standard and non-standard task exceptions are contained and counted exactly once.
7. A task failure does not terminate the worker or block later healthy tasks.
8. Snapshot fields have documented meanings and reconcile after quiescence.
9. `Shutdown(false)` discards pending tasks and handles already-running work according to contract.
10. `Shutdown(true)` follows a documented drain policy, including the treatment of original delays.
11. Scheduling after shutdown is rejected.
12. Repeated and concurrent shutdown calls are safe.
13. Concurrent schedule/cancel/snapshot/shutdown activity produces no duplicate, lost, or unaccounted task outcomes.
14. Independent scheduler instances remain isolated.
15. Every test thread and callback is joined or otherwise safely completed before test-owned state is destroyed.
16. The executable is selectable by its stable CTest name and fails with a non-zero exit code on violation.
17. The test passes under the supported compiler matrix and applicable sanitizer profiles.
18. The suite contains no timing-luck dependency, unbounded wait, external service dependency, or CI-workflow dependency.

A passing test suite is evidence for the scenarios and toolchains actually exercised. It is not proof of correctness for every possible schedule or hardware environment.

## 15. Maintenance and change-control rules

When the public scheduler contract changes, update the header/API documentation, implementation, this test specification, and executable assertions in the same change.

Any change to scheduling order, cancellation semantics, snapshot accounting, exception handling, or shutdown behavior is a compatibility-sensitive change. It must include:

1. The intended contract change and its rationale.
2. The corresponding deterministic regression test.
3. A review of `EventDeliveryExecutor` integration.
4. A review of scheduler destruction and task-capture lifetimes.
5. Relevant sanitizer execution on supported toolchains.
6. Updated documentation wherever the public behavior is described.

Do not weaken an assertion merely to make a flaky implementation pass. Fix the synchronization strategy or clarify the contract first.

Do not turn this file into a copy of the scheduler implementation. The implementation explains how the service works; this document defines the externally observable properties the test must protect.

## 16. Relationship to adjacent EventBus contracts

- `../README.md` defines the EventBus responsibility and architectural boundaries.
- `CMakeLists.txt` in the parent module owns the production library, build options, and sanitizer selection.
- `tests/CMakeLists.txt` owns executable creation and CTest registration.
- `tests/README.md` defines the overall EventBus test-build contract and test inventory.
- `../include/GPlatform/Events/EventRetryPolicy.hpp` defines retry delay calculation and policy validity.
- `../src/EventDeliveryExecutor.cpp` coordinates delivery attempts with scheduler submissions and failure handling.
- `EventDeliveryExecutorTests.cpp` verifies the higher-level retry/delivery workflow.

The boundary is deliberate: this test proves that the scheduler behaves correctly as a task scheduling primitive; higher-level tests prove that EventBus uses that primitive correctly.

---

**Final principle:** every accepted task must have one explainable lifecycle, every cancellation result must have an unambiguous meaning, every shutdown policy must be testable, and no asynchronous failure may disappear silently.
