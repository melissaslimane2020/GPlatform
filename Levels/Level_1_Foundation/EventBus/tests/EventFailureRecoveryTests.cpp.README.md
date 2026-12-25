# EventFailureRecoveryTests.cpp — Failure Isolation and Recovery Test Contract

## 1. Purpose and status of this document

This document defines the intended engineering contract for:

`Levels/Level_1_Foundation/EventBus/tests/EventFailureRecoveryTests.cpp`

It is the normative target-state specification for the test source. It explains what the test must prove, how each scenario must be isolated, which EventBus guarantees it protects, and how the test is built and diagnosed. It is not a claim that every scenario below is already implemented or that the current executable has passed them.

The test owns the local EventBus failure-isolation and recovery boundary. Its central question is not merely whether a callback exception can be observed. It is whether a failure in one delivery path leaves the bus, unrelated subscribers, later publications, subscription lifecycle, and recovery records in a well-defined state.

The suite must be deterministic, self-contained, bounded, repeatable, and based on public EventBus contracts. It must not depend on private implementation details or convert an unverified recovery attempt into a success assertion.

## 2. Ownership and architectural boundary

- **Owning level:** Level 1 — Foundation.
- **Owning subsystem:** `Levels/Level_1_Foundation/EventBus/`.
- **Test source:** this file.
- **Test target:** `EventFailureRecoveryTests`.
- **CTest identity:** `GPlatform.Events.EventFailureRecoveryTests`.
- **Production library:** `GPlatform::Events`.
- **Public umbrella include:** `<GPlatform/Events/Events.hpp>`.
- **Language contract:** C++20.
- **Build registration owner:** `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`.
- **Production implementation owner:** EventBus library sources and public headers, not this test.

This test verifies local in-process delivery failure and its observable recovery consequences. It does not own or redefine:

- durable event journal semantics;
- persistent dead-letter storage format and crash recovery;
- distributed transport, remote acknowledgement, or cross-process retry;
- transactional consumer commit/rollback;
- the global event schema or routing policy;
- generic subscription lifecycle behavior already owned by the dedicated lifecycle tests.

It may exercise these facilities through their public APIs where necessary to establish a failure-recovery integration contract, but it must not duplicate their complete test suites.

## 3. Public interfaces and relevant collaborators

The test should prefer the umbrella header when it uses multiple public EventBus facilities:

```cpp
#include <GPlatform/Events/Events.hpp>
```

The principal public concepts relevant to this test are:

| Public concept | Role in the failure-recovery contract |
|---|---|
| `EventBus` | Publishes events, owns local subscriptions, exposes routing configuration and shutdown. |
| `EventResult` / `EventStatus` | Reports the publication outcome, including listener failure. |
| `EventSubscription` | Provides explicit ownership, reset, and lifecycle control for registered listeners. |
| `DeadLetter` | Carries the identity, type, reason, attempt count, timestamp, optional payload, provenance, and correlation metadata of a failed event. |
| `DeadLetterQueue` | Provides bounded, in-memory dead-letter storage with push, snapshot, erase, and size operations. |
| `EventFailureHandler` | Routes a non-accepted result to the configured in-memory queue or persistent dead-letter store. |
| `EventDeadLetterStore` | Persistent dead-letter collaborator; its persistence guarantees belong to its own contract and tests. |
| `EventRetryPolicy` / retry scheduler | Defines retry policy and scheduling when the tested delivery path explicitly integrates retry. |

The test must not assume that constructing a `DeadLetterQueue` automatically connects it to `EventBus::Publish`. A queue is a separate object. The test must explicitly exercise the public failure-handler integration or explicitly push a constructed dead-letter record when testing queue capacity and storage behavior.

Likewise, the existence of retry-policy types does not imply that every synchronous listener exception is automatically retried. A test may assert retry behavior only for a public delivery path whose contract explicitly enables and owns retry.

## 4. Core behavioral contract

The test suite must establish the following invariants.

### 4.1 Listener exception containment

A listener exception must not escape the EventBus publication boundary as an uncaught exception when the documented contract is to convert it into an `EventResult`.

The test must cover at least:

- a listener throwing a standard exception;
- a listener throwing a non-standard exception, if the public contract promises containment for all C++ exceptions;
- an exception with an empty diagnostic message;
- more than one failing listener in the same publication;
- a failure after another listener has already completed;
- a failure before another eligible listener is invoked.

The test must inspect the returned result and verify the documented failure status. It must not merely wrap `Publish` in a catch block and conclude that failure handling works.

If the implementation intentionally allows a particular exception category to escape, that behavior must be stated explicitly and tested as a separate contract. The test must never silently broaden or narrow the production exception policy.

### 4.2 Isolation between subscribers

A failing subscriber must not prevent other eligible subscribers from receiving the same event unless a documented delivery policy explicitly specifies fail-fast behavior.

For a continue-after-failure policy, the scenario must verify all of the following:

1. The failing callback was invoked exactly once for the publication.
2. The healthy callback was invoked exactly once.
3. The publication reports a listener-failure outcome.
4. The delivered count reflects the documented meaning of successful deliveries, not the number of callbacks merely attempted.
5. The failure of one callback does not overwrite the healthy callback's observable side effect.
6. No callback is invoked twice because another callback failed.

Use separate counters or recorded event identities for failing and healthy callbacks. Do not use a single aggregate counter that cannot distinguish attempted, successful, and failed deliveries.

### 4.3 Bus remains usable after failure

After a listener failure, the same bus instance must remain usable unless the documented policy explicitly transitions it into a terminal state.

The test must publish a subsequent event and verify:

- the bus accepts the next publication under the same routing conditions;
- healthy listeners continue to receive it;
- the failed callback is still registered or has been removed only when an explicit policy says so;
- the previous failure does not contaminate the next result;
- counters and result messages are scoped to the correct publication;
- no stale exception or failure state leaks into an unrelated event type.

A new bus instance is not sufficient evidence of recovery. At least one scenario must prove recovery on the same instance.

### 4.4 Failure identity and diagnostic fidelity

Failure records must be traceable to the event and delivery attempt that produced them.

Where the public API supplies the relevant data, assert preservation of:

- event ID;
- event type;
- failure reason;
- attempt count;
- failure timestamp validity;
- source and schema version;
- tenant, workspace, project, and partition identity;
- trace, span, and correlation identifiers;
- failure category and retry policy;
- payload and payload-redaction metadata.

Do not fabricate unavailable context just to make the record look complete. Fields not supplied by the tested API must be documented as absent or defaulted according to the public contract.

Failure diagnostics must not include secrets or unrestricted sensitive payload data. If payload redaction is required by the event classification, the test must verify the redaction marker and the absence of the protected bytes.

## 5. Dead-letter queue contract

The in-memory `DeadLetterQueue` is a bounded, synchronized container. Its behavior must be tested independently from listener exception containment.

### 5.1 Capacity and admission

Test at least these cases:

| Scenario | Required observable result |
|---|---|
| Positive capacity with available space | `Push` succeeds. |
| Capacity reached | Additional `Push` fails without changing existing entries. |
| Zero capacity | Every `Push` fails; size remains zero. |
| Capacity one | Exactly one entry can be retained at a time. |
| Repeated push of distinct IDs | Each accepted entry remains independently observable. |
| Push after erase | The freed capacity can be used again. |

A rejected push must not silently evict an earlier dead letter. If an eviction policy is ever introduced, it must be an explicit public contract with its own tests rather than an undocumented side effect.

### 5.2 Snapshot semantics

A snapshot must represent a stable copy of the queue contents at the time of the call.

Verify that:

- snapshot size matches the queue size at the observation point;
- each accepted record is present with its expected identity and metadata;
- mutating the returned snapshot does not mutate the queue;
- taking a snapshot does not remove or acknowledge records;
- repeated snapshots without mutation return equivalent content.

Do not depend on unspecified ordering unless insertion order is explicitly part of the public contract. If order is part of the contract, assert it directly and document it.

### 5.3 Erase semantics

Verify that:

- erasing an existing ID succeeds;
- the erased record is absent from later snapshots;
- size decreases exactly once;
- erasing the same ID again returns false;
- erasing an unknown ID returns false;
- erasing one ID does not remove another record;
- a freed slot can be reused.

The test must use unique event IDs so that a duplicate-ID policy is not accidentally inferred from unrelated test data.

### 5.4 Concurrency and boundedness

Because the queue protects its storage with synchronization, a bounded concurrency scenario should exercise simultaneous producers and snapshot/size readers.

The scenario must verify:

- no data race under the supported concurrency model;
- no accepted record is corrupted;
- size never exceeds capacity;
- each successful push corresponds to one retained record unless a concurrent erase is part of the same explicitly modeled scenario;
- readers do not observe partially constructed records;
- all worker threads are joined before the queue is destroyed.

Use barriers, promises, latches, or other explicit synchronization. Arbitrary sleeps are not a correctness mechanism.

## 6. Failure handler integration

The public `EventFailureHandler` has two construction paths: one backed by an in-memory `DeadLetterQueue`, and one backed by an `EventDeadLetterStore`.

The in-memory path must verify:

- an accepted result is not recorded as a dead letter;
- an invalid event ID is rejected;
- an empty event type is rejected;
- a non-accepted result with a valid ID and type is recorded;
- the record retains the supplied event identity, type, reason, attempt count, and payload;
- an empty result message uses the documented fallback reason;
- a full queue causes the handler to report failure rather than claim successful storage.

The persistent-store path must be tested only with the public store contract and an isolated temporary store. It must verify that the handler's boolean result corresponds to the store's actual write result. Restart durability, corruption recovery, and on-disk format compatibility remain owned by the dedicated dead-letter-store and durability tests.

The test must distinguish these separate facts:

- a listener threw;
- the publisher reported a failed result;
- a failure handler was invoked;
- the dead-letter write succeeded;
- the record can later be read;
- the record was replayed or resolved.

One fact does not prove the next.

## 7. Retry and replay boundaries

A listener exception, a retry decision, a scheduled retry, and a successful replay are different states.

The test must not describe an event as recovered merely because it was inserted into a dead-letter queue. A dead-letter record is evidence of a terminally recorded failure, not evidence of successful delivery.

When a retry-enabled public path is exercised, verify:

- the configured maximum-attempt boundary;
- the attempt number associated with each delivery;
- retryable versus non-retryable failure classification;
- no retry after cancellation or terminal shutdown;
- no duplicate concurrent retry for the same delivery identity;
- backoff and scheduling are bounded and deterministic under a controllable clock or scheduler;
- successful retry terminates further attempts;
- exhausted retry attempts produce exactly one terminal failure record;
- a failed retry does not erase the original event identity or correlation context.

If the current public API does not expose deterministic clock/scheduler control, keep retry timing assertions in the dedicated retry-scheduler or delivery-executor tests. Do not add flaky wall-clock sleeps to this test.

Replay must be treated as a new delivery attempt with explicit provenance. Verify idempotency or duplicate suppression only where the relevant public contract promises it. Do not infer exactly-once processing from a successful callback count in a single-process test.

## 8. Routing, lifecycle, and shutdown interactions

Failure recovery must remain consistent with routing and subscription ownership.

The test should cover focused integration cases for:

- no eligible subscribers;
- routing rejection before listener invocation;
- a listener failure after successful routing;
- subscription reset after a failed delivery;
- a later publication after reset;
- bus shutdown after a failed delivery;
- publication attempted after shutdown;
- an admitted callback that fails while shutdown is requested;
- repeated shutdown calls and destruction after all work has completed.

Do not duplicate the exhaustive lifecycle matrix in `EventSubscriptionLifecycleTests.cpp`. This test should include only the cases needed to prove that a listener failure does not corrupt lifecycle state.

For asynchronous delivery, use explicit completion signals and bounded waits. A shutdown timeout must be asserted as a timeout, not treated as a successful stop. Every worker must be released and joined even when an assertion fails; use RAII guards or a test-scope cleanup strategy.

## 9. Required scenario matrix

The following matrix is the minimum target-state coverage. It is intentionally more complete than the current compact smoke test.

| ID | Scenario | Primary assertions |
|---|---|---|
| FR-01 | One throwing listener | Failure status; no uncaught exception; exact failed-call count. |
| FR-02 | Throwing listener followed by healthy listener | Isolation; healthy callback runs once; correct delivered semantics. |
| FR-03 | Multiple throwing listeners | All eligible failures are accounted for without aborting unrelated work. |
| FR-04 | Standard exception diagnostic | Stable failure classification and useful reason. |
| FR-05 | Non-standard exception | Containment or explicitly documented propagation policy. |
| FR-06 | Empty exception diagnostic | Non-empty, deterministic fallback diagnostic. |
| FR-07 | Same-bus subsequent publication | Bus remains usable; next result is independent. |
| FR-08 | Different event type after failure | No cross-event failure contamination. |
| FR-09 | Subscription reset after failure | Reset is effective; no later callback after reset completes. |
| FR-10 | In-memory failure-handler success | One complete dead-letter record is retained. |
| FR-11 | Accepted result passed to handler | No dead letter is created. |
| FR-12 | Invalid ID or event type | Handler rejects invalid input without mutation. |
| FR-13 | Empty failure message | Fallback reason is recorded. |
| FR-14 | Queue capacity reached | Push/handler reports failure; existing entries remain intact. |
| FR-15 | Zero-capacity queue | No record is accepted. |
| FR-16 | Snapshot isolation | Returned copy cannot mutate stored records. |
| FR-17 | Erase and reuse capacity | Exact erase result and size transitions. |
| FR-18 | Failure metadata preservation | Identity, provenance, trace, classification, and attempts are retained. |
| FR-19 | Sensitive payload redaction | Protected payload is not exposed where redaction is required. |
| FR-20 | Concurrent queue access | Capacity and record integrity invariants hold. |
| FR-21 | Retryable failure path | Retry count and terminal outcome match the configured policy. |
| FR-22 | Non-retryable/exhausted path | No extra attempts; exactly one terminal record. |
| FR-23 | Cancellation during retry | No retry occurs after cancellation takes effect. |
| FR-24 | Failure during shutdown | Shutdown state and admitted-work completion remain consistent. |
| FR-25 | Repeated execution | No leaked state, resources, or order dependence between repetitions. |

If a scenario is not supported by the public API, the README and test must identify the owning test or missing API contract. Do not simulate a capability through private implementation access.

## 10. Test structure and implementation quality

The source should remain a standalone executable consistent with the existing EventBus test convention. It should not require an external unit-test framework unless the owning subsystem deliberately adopts one.

Recommended structure:

1. Define small, uniquely named event types for each independent scenario.
2. Keep each scenario in a local scope with its own bus, subscriptions, counters, and queue.
3. Use named helper functions only for repeated setup or assertions that improve readability.
4. Give each scenario a descriptive name in comments or a small local runner so failures can be mapped to the matrix.
5. Use `assert` consistently with the existing suite and ensure assertions remain enabled by the CMake target's `-UNDEBUG` or `/UNDEBUG` setting.
6. Avoid one-line compressed test bodies; every invariant should be readable.
7. Avoid global mutable state and cross-scenario fixtures.
8. Ensure subscriptions are explicitly reset where lifecycle ordering matters.
9. Ensure bus shutdown and worker joins happen before referenced state is destroyed.
10. Return a non-zero process status on any failed assertion or uncaught test exception.

Test helper code must not hide the expected status or convert a failed condition into a default value. An assertion should identify the invariant being checked.

## 11. Determinism, timeouts, and cleanup

Every asynchronous or concurrent scenario must have a finite upper bound.

- Prefer promises/futures, condition variables, latches, and barriers over sleeps.
- Use steady-clock deadlines for elapsed-time assertions.
- Never wait indefinitely for a callback, worker, retry, or shutdown.
- Release blocked callbacks in cleanup paths.
- Join every started thread.
- Do not detach test threads.
- Use unique temporary directories and files for persistence scenarios.
- Remove only resources created by the current test.
- Avoid public network access and developer-specific absolute paths.
- Do not make tests depend on execution order or on a previous test's dead-letter records.
- Do not use random inputs without a recorded seed and reproducible failure output.

A timeout must fail the scenario with a diagnostic identifying the blocked operation. It must not silently skip the assertion.

## 12. Diagnostics and observability

A failure report should make it possible to identify:

- the scenario ID;
- the event type and ID, where available;
- the expected and observed `EventStatus`;
- expected versus observed callback counts;
- expected versus observed dead-letter queue size;
- the failing attempt number;
- the relevant timeout or synchronization stage.

Do not log payload contents by default. For classified or redacted events, diagnostics must use safe identifiers and metadata only.

The test must not depend on production logs being enabled. Its primary evidence is the public return values and explicitly recorded test observations.

## 13. Build and execution contract

The existing EventBus test CMake configuration declares `EventFailureRecoveryTests` as a normal EventBus test target, links it to `GPlatform::Events`, enables C++20, keeps assertions active, applies the selected EventBus sanitizer, and registers the CTest name `GPlatform.Events.EventFailureRecoveryTests`.

From the repository root, the intended Windows PowerShell workflow is:

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --config Debug --target EventFailureRecoveryTests
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\.EventFailureRecoveryTests$" --output-on-failure
```

For a single-configuration generator, omit the configuration argument where appropriate. Use the same build directory and configuration for build and CTest.

The module-level sanitizer selector is `GPLATFORM_EVENTS_SANITIZER`. Supported values are `NONE`, `ADDRESS`, `THREAD`, and `UNDEFINED`, subject to compiler/platform support enforced by the parent EventBus CMake file. Do not combine incompatible sanitizer runtimes.

This workflow is a local build/test instruction. It does not require or authorize running GitHub Actions or any other repository workflow.

## 14. Relationship to neighboring tests and documentation

| Neighbor | Boundary |
|---|---|
| `tests/CMakeLists.txt` | Declares and registers this executable; this source must not duplicate CMake policy. |
| `tests/EventSubscriptionLifecycleTests.cpp` | Owns comprehensive subscription reset, wait, pause/resume, and shutdown lifecycle coverage. |
| `tests/EventRetrySchedulerTests.cpp` | Owns scheduler timing, cancellation, execution, and retry scheduling behavior. |
| `tests/EventDeadLetterStoreTests.cpp` | Owns persistent dead-letter storage, querying, and removal semantics. |
| `tests/EventDurabilityTests.cpp` | Owns restart-safe durable delivery and persistence boundaries. |
| `tests/EventConcurrencyTests.cpp` | Owns broad EventBus concurrency stress and race coverage. |
| `tests/DistributedReliabilityTests.cpp` | Owns remote acknowledgement, duplicate handling, and distributed recovery. |
| `src/EventFailureHandler.cpp` | Implements the public failure-handler routing to memory or persistent storage. |
| `src/DeadLetterQueue.cpp` | Implements synchronized in-memory push, snapshot, erase, and size operations. |
| `include/GPlatform/Events/DeadLetterQueue.hpp` | Defines the public dead-letter data and queue contract. |
| `include/GPlatform/Events/EventFailureHandler.hpp` | Defines the public failure-handler entry point. |

This file must test the integration seam without turning into a second copy of every neighboring test.

## 15. Acceptance criteria

The test is considered complete only when all applicable criteria below are demonstrated:

- Listener exceptions are contained according to the public EventBus policy.
- A failing listener does not suppress other eligible listeners under continue-after-failure semantics.
- Publication results and delivered counts have unambiguous meanings.
- The same EventBus instance remains usable after a recoverable listener failure.
- Failure records preserve the event identity and available diagnostic context.
- The in-memory dead-letter queue enforces its capacity without silent loss.
- Snapshot, erase, and size operations have stable, independently verified semantics.
- Failure-handler results reflect whether storage actually accepted the record.
- Accepted results and invalid failure inputs do not create false dead letters.
- Retry behavior is tested only where the public API owns retry, with bounded and deterministic execution.
- Shutdown and subscription cleanup remain correct when a callback fails.
- Concurrent queue access respects capacity and data-integrity invariants.
- Assertions remain active in supported build configurations.
- The executable is independently selectable through CTest.
- No test requires CI, a public network, a developer-specific path, or execution-order dependence.
- All asynchronous work and temporary resources are cleaned up on every exit path.

## 16. Current baseline versus required target

The current source is a compact smoke test. It creates one local event type, registers one throwing listener and one healthy listener, checks a listener-failure result and one successful delivery, manually pushes one dead-letter record, checks a capacity rejection, resets subscriptions, and shuts down the bus.

That baseline is useful as a minimal regression check, but it does not by itself prove the full contract described here. In particular, the test source should not be documented as already covering persistent storage, retries, replay, concurrent queue access, diagnostic metadata, redaction, shutdown races, or restart recovery unless those scenarios are implemented and verified.

The README describes the required destination. It must be updated alongside the test whenever the public behavior, scenario inventory, CMake target, or ownership boundary changes.
