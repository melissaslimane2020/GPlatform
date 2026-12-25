# EventDeliveryExecutorTests — Delivery Execution Contract

## 1. Purpose and status

This document defines the target-state behavioral contract for
`EventDeliveryExecutorTests.cpp`. It is the authoritative test specification
for the EventBus delivery executor: asynchronous execution, retry accounting,
completion notification, terminal failure handling, dead-letter persistence,
and safe shutdown.

This is a normative specification of what the test source must prove. It is
not a report that the current implementation already satisfies every scenario,
nor evidence that the tests have been executed successfully. Tests must expose
contract violations rather than encode current implementation limitations as
expected behavior.

The test executable must remain a focused behavioral test of
`EventDeliveryExecutor`. It may use the retry scheduler and failure handler
through their public interfaces, but it must not duplicate their private
implementation or become a substitute for their dedicated test suites.

## 2. Ownership and dependency boundary

- **Owning module:** `Levels/Level_1_Foundation/EventBus/`.
- **Test source:** `Levels/Level_1_Foundation/EventBus/tests/EventDeliveryExecutorTests.cpp`.
- **This specification:** `Levels/Level_1_Foundation/EventBus/tests/EventDeliveryExecutorTests.md`.
- **Public API under test:** `GPlatform/Events/EventDeliveryExecutor.hpp`.
- **Production implementation:** `src/EventDeliveryExecutor.cpp`.
- **Retry policy:** `EventRetryPolicy`.
- **Execution engine:** `EventRetryScheduler`.
- **Terminal failure boundary:** `EventFailureHandler`, backed by either
  `DeadLetterQueue` or `EventDeadLetterStore`.
- **Build target:** `EventDeliveryExecutorTests`.
- **CTest identity:** `GPlatform.Events.EventDeliveryExecutorTests`.
- **Production link dependency:** `GPlatform::Events`, with C++20.

The test must link the public EventBus target and exercise public observable
behavior. It must not include implementation-only source files, depend on
private scheduler state, or introduce a separate copy of production logic.

## 3. Responsibility of the executor

The executor owns the lifecycle of a submitted delivery operation from
admission through a terminal outcome. Its contract is to:

1. Validate the submission inputs and retry policy.
2. Admit valid work asynchronously without running the delivery callback on
   the submitting thread.
3. Execute the delivery callback and count each actual invocation.
4. Interpret `EventResult::Accepted()` as successful terminal delivery.
5. Retry non-accepted outcomes only within the configured attempt limit.
6. Apply the retry policy's bounded delay and deterministic per-event
   variation rules.
7. Route an exhausted or otherwise terminal failure to the configured
   `EventFailureHandler` exactly once.
8. Invoke the optional completion callback at most once, after the delivery
   operation has reached a terminal outcome.
9. Preserve the event identity, type, payload, attempt count, and terminal
   result across the failure path.
10. Stop accepting or scheduling work consistently when shutdown begins,
    without losing ownership of in-flight state or invoking callbacks after
    their documented lifetime.

The executor is not an event publisher, event router, durable queue, or
business-logic owner. It executes the supplied delivery operation and reports
its outcome. Durability is provided only by the configured failure store and
must not be inferred from an in-memory scheduler receipt.

## 4. Observable contract and terminology

### 4.1 Submission and receipt

A valid submission contains a nonzero event identifier, a non-empty event
type, a callable delivery operation, and a valid retry policy. Optional
completion and payload values must be preserved safely.

A successful receipt must identify the admitted task and the submitted event.
A rejected submission must return an unmistakable non-admitted receipt and
must not execute the delivery callback, completion callback, or failure
handler.

The receipt's scheduled-attempt field must have one documented meaning.
Tests must distinguish an attempt that was actually executed from a retry
that was merely scheduled. The count must never claim that a callback ran
when it did not. If the public receipt represents only initial admission, its
value must say so and must not be mistaken for the eventual total attempt
count.

### 4.2 Attempt accounting

- Attempt numbering starts at one for the first callback invocation.
- The count increases exactly once immediately before each actual invocation.
- A retry being enqueued does not itself increment the executed-attempt count.
- No attempt may execute after a terminal accepted result.
- No attempt may execute after the configured maximum is reached.
- The count passed to completion and failure handling must equal the number
  of callback invocations that actually occurred.
- Counter overflow must not wrap into a plausible smaller attempt count.

### 4.3 Success semantics

Any result for which `EventResult::Accepted()` is true is terminal success.
The executor must not retry it and must not create a dead letter for it.
This includes every accepted status defined by the public `EventResult`
contract, not only `EventStatus::Delivered`.

A successful completion receives the accepted result and the final executed
attempt count. It is invoked once if supplied. An exception thrown by the
completion callback must not cause the delivery to be retried, change the
already determined delivery result, or trigger dead-letter creation.

### 4.4 Failure semantics

A non-accepted result is retryable only while another attempt is permitted
and the retry can be scheduled. Once no further attempt is permitted, the
executor must make one terminal failure-handling call and one terminal
completion notification, if configured.

If retry scheduling is refused, the executor must not silently discard the
operation. It must enter the documented terminal-failure path, preserve the
original failure context, and expose the scheduler rejection in diagnostics
without falsely reporting a successful delivery.

The failure handler's boolean result must not be confused with delivery
success. Failure to persist a dead letter is a distinct operational failure
and must be observable through the documented diagnostics/return contract.
The test must not assume that a failed persistence write means the original
delivery succeeded.

## 5. Required behavioral test matrix

The test source should organize scenarios into small named helpers with
failure messages or scenario labels sufficient to identify the violated
invariant. The following matrix is the minimum behavioral coverage.

| Area | Required scenario | Required proof |
|---|---|---|
| Admission | Valid submission | Nonzero task identity, matching event identity, one asynchronous execution. |
| Admission | Zero event ID | Rejected receipt; no callback, completion, or dead letter. |
| Admission | Empty event type | Rejected receipt; no side effects. |
| Admission | Empty delivery callable | Rejected receipt; no side effects. |
| Admission | Invalid retry policy | Rejected receipt; no side effects. |
| Admission | Submission after shutdown | Rejected receipt and no callback execution. |
| Threading | Callback execution | Callback runs on executor worker context, not inline on the submitter. |
| Threading | Completion execution | Completion is not called before the terminal delivery result exists. |
| Success | First-attempt success | Exactly one invocation, no retry, no dead letter, completion count equals one. |
| Success | Success after retry | Exactly the expected invocations, one completion, no dead letter. |
| Success | Every accepted status | All accepted result categories terminate without retry. |
| Retry | Transient failure then success | Retry occurs and success stops further attempts. |
| Retry | Always-failing delivery | Exactly `maxAttempts` invocations and one terminal failure. |
| Retry | Maximum of one attempt | No retry is scheduled. |
| Retry | Delay progression | Delays follow the configured initial delay, multiplier, and cap. |
| Retry | Delay bounds | No computed delay is negative or exceeds the configured maximum. |
| Retry | Event-specific jitter | Deterministic event input produces bounded, reproducible jitter where the policy promises determinism. |
| Retry | Independent events | One event's retry sequence does not mutate another event's policy or state. |
| Exceptions | Standard exception | Converted to the documented listener-failure result and follows retry policy. |
| Exceptions | Non-standard exception | Converted to a safe failure result and follows retry policy. |
| Exceptions | Completion throws | No second completion, retry, or change to delivery outcome. |
| Dead letter | In-memory sink | One record with the correct event ID, type, reason, attempts, and payload. |
| Dead letter | Persistent sink | One record is recoverable after reopening the store. |
| Dead letter | Accepted result | No record is written. |
| Dead letter | Failure handler rejects write | Failure is visible; no false success is reported. |
| Payload | Payload preservation | Exact byte sequence reaches the terminal failure record. |
| Isolation | Concurrent submissions | Every admitted operation reaches one terminal outcome without cross-event state leakage. |
| Isolation | One callback blocks or fails | Other admitted operations continue according to scheduler capacity and documented ordering. |
| Lifecycle | Shutdown with pending retries | Pending work follows the documented cancel-or-drain policy. |
| Lifecycle | Shutdown during callback | In-flight callback ownership remains valid; no use-after-free or duplicate terminal callback. |
| Lifecycle | Repeated shutdown | Idempotent, safe, and does not deadlock. |
| Lifecycle | Destruction | No callback accesses a destroyed executor-owned object. |
| Accounting | Snapshot consistency | Pending/running/stopping values are coherent with the documented scheduler snapshot semantics. |
| Resources | Large payload and repeated failures | Resource limits and cleanup behavior remain bounded and observable. |

Each row must be represented by an assertion over externally observable
behavior. A test must not pass merely because a worker thread has started or
because a receipt is nonzero.

## 6. Retry-policy verification

Retry-policy arithmetic is owned by `EventRetryPolicy`, but the executor
tests must verify that the executor consumes the policy correctly.

For a policy with a maximum of (M) attempts, the executor must invoke the
delivery callback no more than (M) times. The first invocation is immediate
after asynchronous admission. For a failed attempt (k), where (k < M), a
retry may be scheduled using the delay associated with that failed attempt.
There must be no retry after attempt (M).

The suite must cover:

- A one-attempt policy.
- A multi-attempt policy with multiplier one.
- Exponential progression with a finite cap.
- A policy whose initial delay already equals the cap.
- A policy with zero initial delay, if valid under the policy contract.
- Deterministic jitter for a fixed event identity.
- Different event identities without requiring a particular random-looking
  ordering, unless the policy explicitly guarantees one.
- Invalid negative durations, invalid multiplier/jitter values, zero maximum
  attempts, and any other invalid configuration rejected by
  `EventRetryPolicy::Valid()`.

Tests should use generous upper timing bounds only as deadlock guards. They
must not assert exact wall-clock scheduling times, since OS scheduling and
timer resolution vary by platform.

## 7. Completion and terminal-state invariants

For every admitted operation, exactly one of the following terminal outcomes
must occur:

- **Accepted:** the delivery callback returns an accepted result.
- **Exhausted:** the maximum number of attempts is consumed without acceptance.
- **Retry unavailable:** a retry is required but cannot be scheduled.
- **Cancelled/stopped:** shutdown cancels the operation, if cancellation is
  part of the documented shutdown contract.

For every terminal outcome:

1. The operation is terminalized at most once.
2. Completion is called no more than once.
3. A dead letter is created only for terminal delivery failure, never for
   accepted delivery or a documented cancellation that is not classified as
   delivery failure.
4. Completion and failure handling observe the same final attempt count.
5. No subsequent retry callback is permitted.
6. No event's state, callback, or payload is reused by another submission.

The API documentation must define whether completion is called for shutdown
cancellation. Tests must encode that single policy consistently; they must
not accept either behavior nondeterministically.

## 8. Dead-letter and persistence contract

The executor is responsible for forwarding the terminal failure context. The
failure store is responsible for its own storage guarantees.

For in-memory and persistent sinks, verify the executor supplies:

- Original event ID.
- Original event type.
- Final failure reason and status context, to the extent represented by the
  dead-letter model.
- Exact number of executed attempts.
- Original payload bytes without accidental truncation or mutation.
- A single terminal record for one terminal operation.

The persistent test must use a unique directory or filename under the system
temporary directory, create the resource it inspects, and clean up its data
and associated journal/lock/backup files on every exit path. It must not use
a fixed global filename that can collide with another process or parallel
CTest invocation.

A successful in-memory write is not proof of restart durability. Persistent
coverage must destroy the first store instance, reopen the same test-owned
store, and verify the record and its relevant fields. Corruption, compaction,
retention, and backup restoration belong primarily to
`EventDeadLetterStoreTests`; this test should only cover the executor-to-store
handoff and the persistence property needed to prove that handoff.

## 9. Concurrency and isolation

The test must submit multiple independent operations concurrently and track
each by its event identity. Use atomics, promises/futures, latches, barriers,
or condition variables to coordinate progress. Arbitrary sleeps must not be
the primary synchronization mechanism.

The test must prove:

- Every admitted submission reaches one documented terminal state.
- Each delivery callback's invocation count is within its own retry limit.
- Each completion callback is invoked at most once.
- No completion for event A carries event B's attempt count or result.
- A terminal failure for one event does not create or mutate another event's
  dead letter.
- Concurrent submission and shutdown follow the documented admission
  boundary without data races, deadlocks, or use-after-free.
- Shared failure sinks remain valid for the entire executor lifetime.

Do not assert an incidental global callback order unless the API explicitly
guarantees ordering. The executor must not promise FIFO ordering merely
because a particular test run happened to observe it.

## 10. Shutdown and object lifetime

Shutdown semantics must be explicit and testable. The public contract must
state whether shutdown cancels pending retries or drains them, and whether an
already-running callback is allowed to finish. The executor's shutdown
operation must be safe to call repeatedly.

The tests must coordinate a callback that is known to be in flight, initiate
shutdown from a separate thread, release the callback, and verify bounded
termination and exactly-once terminal accounting. A separate pending-retry
case must prove the selected cancel-or-drain policy.

The executor holds a reference to its `EventFailureHandler`; therefore the
failure handler and its underlying sink must outlive the executor and every
operation that can still call them. Fixtures must declare and destroy these
objects in a safe order. Tests must not intentionally create a dangling
reference and then treat undefined behavior as a valid scenario.

A callback must not destroy or synchronously join its own worker in a way
that deadlocks. If self-shutdown is supported, its semantics and ownership
transfer must be explicitly documented and tested. Otherwise, the API must
reject or safely constrain that call path.

## 11. Deterministic fixtures and cleanup

- Use a per-test fixture with explicit ownership of queue/store, failure
  handler, executor, synchronization primitives, and temporary paths.
- Declare dependencies in lifetime-safe order: sink, failure handler,
  executor; destroy in reverse order.
- Generate unique temporary names using a collision-resistant token and,
  where available, process identity.
- Remove only files created by the fixture.
- Use RAII cleanup so assertion failures and exceptions do not leave artifacts.
- Avoid external network access, wall-clock assumptions, developer-specific
  paths, and dependence on test execution order.
- Use bounded waits with clear timeout diagnostics. A timeout is a test
  failure, not a successful skip.
- Keep tests independent and safe to run individually or in parallel.
- Avoid excessive sleeps and avoid polling loops where a condition variable,
  promise, or explicit completion signal can be used.

## 12. Diagnostics and assertion quality

Every scenario must make a failure actionable. Prefer named scenario helpers
and assertions that identify:

- The submitted event identity.
- The expected and observed attempt count.
- The expected terminal status.
- Whether completion was expected and how many times it ran.
- Whether a dead-letter record was expected.
- Whether the operation timed out or was rejected.

Assertions must remain active in all supported build configurations. The
module test CMake configuration is responsible for disabling `NDEBUG` for
test targets. The test must return a nonzero exit status when any invariant
fails and must not swallow unexpected exceptions.

Do not use a successful receipt as a substitute for waiting for terminal
completion. Do not infer completion from a nonzero retry task ID. Do not
treat an empty dead-letter queue as success unless the scenario expected no
terminal failure.

## 13. Build and execution

The test is registered by
`Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt` as
`EventDeliveryExecutorTests` and
`GPlatform.Events.EventDeliveryExecutorTests`.

From the repository root, the intended normal-suite workflow is:

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --config Debug --target EventDeliveryExecutorTests
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\.EventDeliveryExecutorTests$"
```

For a single-configuration generator, omit the configuration-specific
`--config` / `-C` arguments as appropriate. Use the same build directory
and configuration for build and CTest. These commands are local developer
commands; this document does not request or trigger GitHub Actions.

The test must also build under the supported compiler configurations and
inherit the selected EventBus sanitizer profile. Sanitizer runs should be
performed in separate build directories when changing instrumentation.

## 14. Acceptance criteria

The test source and the behavior it verifies are complete only when all of
the following are demonstrable:

1. Invalid submissions are rejected without side effects.
2. Valid submissions execute asynchronously.
3. Accepted results terminate immediately and are never retried.
4. Retry count never exceeds the configured maximum.
5. Retry delays obey the supplied policy and its cap.
6. Exceptions from delivery callbacks become controlled failures.
7. Completion is invoked at most once and carries the actual final attempt
   count and result.
8. Terminal failures are handed to the configured failure handler exactly
   once.
9. In-memory dead-letter records preserve event identity, type, reason,
   attempts, and payload.
10. Persistent dead-letter handoff survives closing and reopening the store.
11. Failure to schedule a retry or persist a dead letter is not silently
    represented as delivery success.
12. Concurrent submissions remain isolated and fully accounted for.
13. Shutdown behavior is explicit, bounded, repeatable, and free of
    use-after-free or duplicate completion.
14. Temporary resources are unique and cleaned on all paths.
15. The executable is independently selectable through CTest and produces a
    meaningful nonzero result on failure.
16. The test validates public behavior and does not depend on private
    implementation details or timing luck.

## 15. Relationship to adjacent contracts

- `../README.md` defines the EventBus architecture, responsibilities, and
  system-wide delivery principles.
- `../CMakeLists.txt` owns the production library, module options, and
  sanitizer policy.
- `CMakeLists.txt` in this directory owns test target creation and CTest
  registration.
- `EventRetrySchedulerTests.cpp` verifies the scheduler's own scheduling,
  cancellation, execution, accounting, and shutdown behavior.
- `EventFailureRecoveryTests.cpp` verifies EventBus-level listener failure
  isolation and recovery behavior.
- `EventDeadLetterStoreTests.cpp` verifies dead-letter storage semantics,
  persistence, and store lifecycle.
- `EventConcurrencyTests.cpp` verifies broader EventBus concurrency
  invariants.
- `EventDeliveryExecutorTests.cpp` owns the integration contract joining
  delivery attempts, retry policy, completion, terminal failure handoff,
  and executor lifecycle.

Changes to the executor's public semantics must update this specification,
the relevant API documentation, and the test source together. A test should
be strengthened when the contract becomes stronger; it must not be weakened
to preserve an accidental implementation behavior.
