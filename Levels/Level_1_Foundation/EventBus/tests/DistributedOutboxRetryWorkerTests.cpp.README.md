# DistributedOutboxRetryWorkerTests.cpp — Normative Test Specification

> **Document type:** Normative test, reliability, persistence, concurrency, and lifecycle specification  
> **Test source:** `Levels/Level_1_Foundation/EventBus/tests/DistributedOutboxRetryWorkerTests.cpp`  
> **Test target:** `DistributedOutboxRetryWorkerTests`  
> **CTest name:** `GPlatform.Events.DistributedOutboxRetryWorkerTests`  
> **Owner:** Level 1 — Foundation / EventBus  
> **Primary type under test:** `GPlatform::Events::DistributedOutboxRetryWorker`  
> **Durable state owner:** `GPlatform::Events::EventOutbox`

## 1. Purpose and normative status

This document defines what `DistributedOutboxRetryWorkerTests.cpp` must prove about the distributed Outbox retry worker. It is a target-state specification, not a report that every described case is already implemented or that the current test executable has passed.

The test is the executable regression boundary for the coordination between:

1. A durable `EventOutbox`, which owns pending event records and retry metadata.
2. An `EventRetryPolicy`, which owns retry limits, exponential backoff, and deterministic jitter.
3. A caller-supplied sender, which attempts transport delivery and reports a local send outcome.
4. An optional exhausted-event callback, which can transfer an event to its authoritative quarantine/dead-letter owner.
5. The owning `EventBus`, which retains and shuts down retry workers it starts.

The suite must verify observable behavior through public EventBus APIs. It must not reach into private worker state, duplicate retry-policy calculations, inspect implementation-only thread members, or reimplement Outbox journal encoding.

The worker provides durable **at-least-once** retry coordination. A successful sender callback is not proof that a remote consumer processed or committed an event. A lost acknowledgement, timeout, or process failure may cause a duplicate send. The suite must never encode an exactly-once delivery claim.

The document is normative: implementation and tests must converge on these contracts. A requirement written here is not evidence that it is currently implemented.

## 2. Ownership and architectural boundaries

### 2.1 Authoritative components

| Component | Owns | What this test must verify |
|---|---|---|
| `DistributedOutboxRetryWorker` | Background retry coordination, attempt dispatch, stop/cancellation behavior, worker metrics | Scheduling, retry state transitions, callback handling, deadlines, and deterministic termination |
| `EventOutbox` | Durable event records, retry metadata, acknowledgement, expiry, recovery, idempotency and journal state | State survives destruction/reconstruction and is not discarded by worker failure |
| `EventRetryPolicy` | Retry budget, backoff, jitter and policy validation | Worker respects configured attempt limits and policy-derived delays |
| Injected sender | Serialization/security/transport integration and local send result | Worker invokes it with the same logical event and propagates failure safely |
| Exhausted-event handler | Durable quarantine/dead-letter transfer | Worker acknowledges only after the handler confirms successful ownership transfer |
| `EventBus` / internal lifecycle coordinator | Worker registration, retained ownership, coordinated shutdown | Bus shutdown requests worker termination and retains dependencies until safe release |
| CTest / EventBus CMake | Test target creation, compile policy and registration | Test remains independently buildable and discoverable |

### 2.2 Explicit non-ownership

The worker test must preserve these boundaries:

- The worker is not a transport implementation and must not open sockets or contact a remote service.
- The worker is not an acknowledgement decoder or receiver-side deduplication store.
- The worker is not a second retry database, journal, queue, or dead-letter store.
- The worker does not own event identity, sequence allocation, payload mutation, or business semantics.
- The worker does not convert a local transport write into a remote processing acknowledgement.
- The worker does not guarantee interruption of a legacy callback that has no cancellation contract.
- The test must not depend on Level 2 or higher-level systems.

All transport outcomes must be simulated with deterministic in-process callbacks, promises, futures, and explicit synchronization.

## 3. Public contract under test

The suite must be based on the public declarations in:

- `include/GPlatform/Events/DistributedOutboxRetryWorker.hpp`
- `include/GPlatform/Events/EventOutbox.hpp`
- `include/GPlatform/Events/EventRetryPolicy.hpp`
- `include/GPlatform/Events/EventBus.hpp`

The implementation references that explain the behavior are:

- `src/DistributedOutboxRetryWorker.cpp`
- `src/EventOutbox.cpp`
- `src/EventRetryPolicy.cpp`
- `include/GPlatform/Events/detail/EventBusCore.hpp` and its lifecycle/durable-delivery collaborators.

The test must consume the exported `GPlatform::Events` target. It must not compile these implementation files directly or create a second copy of their logic.

### 3.1 Sender contracts

The preferred `Sender` receives:

- A const reference to the pending `OutboxEvent`.
- A diagnostic output string.
- A `std::stop_token` for cooperative cancellation.
- An absolute `std::chrono::steady_clock::time_point` deadline.

The sender must be invoked with the original logical event identity and immutable event content. A retry is another delivery attempt for the same event, not a newly created event. Tests must protect preservation of identity, sequence, destination peer/topic, schema version, idempotency metadata, trace context, classification, and payload wherever those fields are part of the fixture.

The sender's `true` result means only that its documented local-send operation succeeded. The Outbox item remains pending until the authoritative acknowledgement integration acknowledges it. The suite must explicitly distinguish:

- persisted / pending,
- attempt recorded,
- sender invoked,
- local send reported successful,
- remote processing acknowledged.

These are different states and must not be collapsed into one success flag.

The compatibility `LegacySender` has no stop token or deadline. It may be prevented from starting after cancellation, but a callback already executing cannot be forcibly interrupted safely. Tests must prove that bounded stop can time out while such a callback is blocked, and that the worker can be joined after the callback is released.

### 3.2 Retry policy

The worker must use the supplied valid `EventRetryPolicy`. It must not duplicate or silently override the policy's:

- maximum attempt count,
- initial and maximum delay,
- multiplier,
- jitter ratio,
- deterministic event/attempt-dependent delay behavior.

Tests must use controlled policy values, usually zero jitter, when asserting exact state or timing relationships. Timing assertions must allow scheduler tolerance and must not require a particular operating-system thread scheduling order.

### 3.3 Exhaustion and quarantine

When the retry budget is exhausted, the worker must not silently drop the event.

- If the exhausted callback durably accepts the event into its authoritative quarantine/dead-letter owner, the worker may acknowledge the Outbox record.
- If the callback is absent, returns false, or throws, the Outbox record must remain recoverable and be parked from automatic retry until an explicit operator redrive or other documented recovery action.
- A failed quarantine transfer must never be represented as a successful quarantine.
- A successful quarantine transfer and the subsequent Outbox acknowledgement must be observable as distinct operations.

The test must not implement a fake second dead-letter persistence system. A deterministic callback is sufficient to test the worker's hand-off contract; durable dead-letter persistence belongs to the dead-letter store's own suite.

## 4. Required behavioral scenarios

The executable must cover each scenario below with focused fixtures and explicit assertions. Cases may share a fixture helper, but unrelated contracts must not be hidden inside one opaque test block.

### 4.1 Initial attempt and durable failure state

Given an event appended to an Outbox:

1. Start a worker with a sender that deterministically returns false and supplies a bounded diagnostic.
2. Wait for a synchronization signal proving the sender was invoked.
3. Stop and join the worker.
4. Verify that the event remains pending.
5. Verify that the attempt count was durably incremented.
6. Verify that the failure diagnostic and next-attempt scheduling state are retained.
7. Reopen the same Outbox journal and verify that the retry state is recovered.

The test must prove persistence by destroying the first Outbox instance and constructing a new instance from the same journal. Inspecting only the original object's in-memory snapshot is insufficient.

### 4.2 Recovery and resumed delivery

After a failed attempt has been persisted and the Outbox has been reopened:

- The recovered event must retain its identity, payload, attempt count, last error, and scheduled retry metadata.
- The worker must resume from the recovered state rather than resetting the budget.
- A sender that reports success must be invoked when the event becomes eligible.
- The attempt count must reflect the new attempt.
- The event must remain pending until the test explicitly performs the acknowledgement.

The test must not assert that sender success removes the Outbox record.

### 4.3 Retry budget exhaustion

The suite must cover both terminal paths:

**Successful quarantine transfer**

- Seed an event whose retry count has reached the configured maximum and whose next-attempt time is eligible.
- Invoke the exhausted callback.
- Verify the callback receives the correct event and diagnostic context.
- Have the callback confirm successful transfer.
- Verify the Outbox record is acknowledged only after that confirmation.
- Verify exhausted and quarantined metrics are updated consistently.

**Unsuccessful or unavailable quarantine**

- Repeat with no callback, a callback returning false, and a callback that throws.
- Verify the event remains in the Outbox.
- Verify it is parked so the worker does not hot-loop on an exhausted record.
- Verify the exhausted count is visible and the quarantined count is not falsely incremented.
- Verify any storage failure is reflected in the storage-health metrics.

A callback failure must not erase the original event or overwrite it with an unrelated event identity.

### 4.4 Explicit operator redrive

A parked exhausted event must be recoverable through the Outbox's explicit retry-reset operation.

The suite must verify that redrive:

- targets the exact event identity,
- resets the retry-attempt count,
- clears attempt/deadline state according to the Outbox contract,
- sets the requested next-eligible time,
- preserves a bounded operator reason/diagnostic,
- survives Outbox reconstruction.

The worker must not autonomously reset an exhausted retry budget.

### 4.5 Reentrant worker stop

The sender callback may indirectly request worker shutdown. The suite must exercise a callback that calls `Stop()` on its own worker.

Required guarantees:

- The worker requests cancellation without attempting to join its own thread.
- The callback can return without self-join deadlock or termination.
- The worker transitions to a non-running state.
- The stopping state remains observable as defined by the snapshot contract.
- Destruction after the worker has safely exited does not access freed state.

Use a synchronization gate to control when the callback calls stop. Do not use an unbounded spin loop or an arbitrary sleep as the only proof of progress.

### 4.6 Bounded stop with a blocked legacy sender

The test must block a legacy sender on a promise/future gate after recording that it has entered.

- Call `StopFor` with a short finite timeout.
- Verify it returns false when the callback cannot finish before the deadline.
- Verify the call returns within a generous upper bound that detects an accidental unbounded join.
- Release the callback.
- Call `StopFor` again with a sufficient timeout.
- Verify successful join and a non-running snapshot.

The test must not destroy the Outbox or callback dependencies while the legacy callback is still executing. The legacy reference constructor is non-owning and requires the caller to keep the referenced Outbox alive through worker termination.

### 4.7 Cooperative cancellation

For the preferred sender contract, the callback must observe its stop token and/or deadline.

The suite must verify:

- the sender starts,
- a stop request becomes observable by the callback,
- the callback exits cooperatively,
- `StopFor` completes within its bound,
- the worker reports non-running after join.

This scenario must not claim that C++ can forcibly terminate an arbitrary blocked callback. The guarantee depends on sender cooperation and cancellable downstream operations.

### 4.8 Attempt deadline enforcement

The worker must provide a monotonic deadline to each sender attempt and request attempt cancellation when that deadline expires.

The test must use a controlled callback that observes cancellation and signals completion. It must verify that the deadline path is distinguishable from an ordinary transport rejection and that the worker can subsequently stop cleanly.

Wall-clock Unix timestamps are for durable scheduling metadata. They must not be used to measure elapsed callback deadlines; deadline enforcement must use the steady clock.

### 4.9 EventBus bounded shutdown integration

The suite must exercise the worker through `EventBus::StartDistributedOutboxRetry`, not only through direct construction.

- Start a worker owned by an EventBus.
- Block its legacy sender on a deterministic gate.
- Request `ShutdownForStatus` with a finite timeout.
- Verify the bus reports `TimedOut` while the callback is still blocked.
- Release the callback.
- Request shutdown again with a sufficient timeout.
- Verify the bus reaches `Stopped` and the retry worker is no longer running.

The test must preserve the distinction between a timed-out shutdown request and completed shutdown. A timeout is not permission to destroy resources still in use.

### 4.10 EventBus shutdown validation and reentrancy

The EventBus integration coverage must include:

- a negative shutdown timeout returning the documented invalid-timeout status,
- a shutdown call made reentrantly from an EventBus subscriber callback returning the documented reentrant-call status,
- a subsequent external shutdown completing normally.

The reentrant case must prove that the bus does not self-deadlock and that the failed reentrant request does not prevent a later valid shutdown.

### 4.11 Shared dependency lifetime

The shared-ownership worker constructor must retain the complete lifetime bundle required by the Outbox and sender callback.

The suite must:

1. Create shared Outbox and sender-dependency owners.
2. Retain weak references for observation.
3. Start a worker whose sender uses those dependencies.
4. Release the caller's shared references while the callback is active.
5. Verify the dependencies remain alive while the worker can still access them.
6. Stop and join the worker.
7. Release the worker and verify the dependencies can then expire.

A non-null lifetime token is meaningful only if it actually owns every object captured or referenced by the sender and exhausted callbacks. The test must model the real dependency bundle, not use an unrelated token that masks dangling references.

### 4.12 EventBus retains the worker and dependencies

The EventBus-started worker must remain owned by the bus even if the caller drops the returned worker handle.

The suite must release caller-held Outbox, dependency, and worker references while the worker is active, then verify:

- the bus keeps the worker and its dependency bundle alive,
- bus shutdown requests and waits for worker termination,
- the dependency bundle is released only after safe worker termination and bus ownership release.

This case protects the integration boundary between worker lifetime and EventBus lifecycle management.

## 5. Snapshot and metrics invariants

The suite must validate externally visible metrics without depending on their internal storage representation.

| Metric/state | Required meaning |
|---|---|
| `attempts` | Number of attempts durably admitted by the worker for sending |
| `sent` | Number of sender callbacks that reported local-send success |
| `sendFailures` | Number of attempts that failed or exceeded their send deadline |
| `exhausted` | Number of events observed at or beyond the retry budget |
| `quarantined` | Number of exhausted events whose quarantine callback succeeded and whose Outbox acknowledgement completed |
| `storageFailures` | Number of failed durable Outbox state transitions |
| `running` | Whether the worker execution loop is active |
| `stopping` | Whether stop has been requested |
| `storageHealthy` | Most recently observed health of worker-owned Outbox transitions |
| `transportHealthy` | Most recently observed sender outcome health |
| `retryLatency` | Measured duration of sender attempts |
| `storageLatency` | Measured duration of worker-owned persistence operations |

Metrics are diagnostic snapshots, not durable event state. They must not replace the Outbox journal as the source of truth. Tests must avoid assuming that a counter increment is itself an acknowledgement or a proof of remote processing.

Where concurrent updates are possible, assertions must wait for the relevant synchronization boundary before reading the snapshot. Do not assert transient intermediate values without an explicit ordering guarantee.

## 6. Concurrency, timing, and determinism

The test is a concurrency and lifecycle test, so synchronization quality is part of its correctness.

Required practices:

- Use promises, futures, condition variables, latches, or equivalent explicit handshakes to prove callback entry and release.
- Use atomics only for values that are genuinely shared across threads and whose memory-order requirements are understood.
- Bound every wait with a timeout and fail with a useful diagnostic when the expected transition does not occur.
- Never rely on a sleep alone to prove that a callback ran, a worker stopped, or a state transition completed.
- Keep retry delays short but nonzero where the scenario requires scheduler activity.
- Use zero jitter for assertions that require reproducible retry intervals.
- Use steady-clock measurements for elapsed-time and timeout assertions.
- Allow reasonable scheduling tolerance; do not test millisecond-perfect execution.
- Avoid tests that can hang indefinitely if the worker regresses.
- Do not detach worker threads to make teardown appear successful.

A timeout test must check both sides of its contract: the operation must return before an outer safety bound, and it must return the expected timeout result while the controlled operation remains blocked.

## 7. Persistence and fixture isolation

Every test case that writes an Outbox journal must own an isolated journal path.

The complete suite must:

- Create unique paths beneath `std::filesystem::temp_directory_path()`.
- Avoid a single fixed filename shared by independent processes or parallel test invocations.
- Use a per-test identifier and, where appropriate, process identity or a collision-resistant token.
- Ensure the parent directory exists when the fixture requires one.
- Remove only artifacts created by that fixture.
- Clean up journal files and related lock/temporary files on both success and failure paths through RAII.
- Keep each test independent when run alone, serially, or in parallel.
- Reopen the exact journal created by the preceding phase when testing recovery.
- Avoid reading or deleting a developer's existing files.

If an artifact must be retained after failure for diagnosis, the test must report its exact path and make retention an explicit test-fixture policy.

## 8. Failure handling and assertion quality

Every failed invariant must make the executable return a non-zero exit status.

The suite must:

- Keep assertions active in all supported configurations.
- Avoid compiling away test checks through `NDEBUG`.
- Distinguish a timeout from a callback failure, storage failure, invalid configuration, and successful stop.
- Check both the returned status and the resulting durable state.
- Verify that a failed operation did not partially mutate the Outbox.
- Avoid swallowing unexpected exceptions or converting them into success-shaped results.
- Use diagnostic messages that identify the scenario, event identity, and violated invariant.
- Avoid logging payloads, credentials, authentication proofs, or other sensitive event data.

A test must not pass merely because a worker thread exited. It must also prove the expected durable state and lifecycle outcome.

## 9. Build and CTest integration

The test target is owned by:

`Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`

It must be registered through the EventBus normal test gate and must:

1. Build as a separate executable named `DistributedOutboxRetryWorkerTests`.
2. Compile with C++20.
3. Link to `GPlatform::Events`.
4. Receive the owning EventBus test warning and sanitizer configuration.
5. Keep assertions enabled.
6. Register the stable CTest name `GPlatform.Events.DistributedOutboxRetryWorkerTests`.
7. Avoid adding test-only dependencies to the production EventBus library.
8. Remain selectable independently with CTest's regular-expression filter.

The parent module owns `GPLATFORM_EVENTS_BUILD_TESTS`, `GPLATFORM_EVENTS_BUILD_STRESS_TESTS`, `GPLATFORM_EVENTS_SANITIZER`, and the sanitizer helper. This source must not invent or override those settings.

### 9.1 Configure and build

From the repository root, on a supported host:

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --config Debug --target DistributedOutboxRetryWorkerTests
```

### 9.2 Run only this test

```powershell
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\.DistributedOutboxRetryWorkerTests$" --output-on-failure
```

For a single-configuration generator, omit the configuration selector if the generator does not use it. Use the same build directory and configuration for build and test.

### 9.3 Sanitizer verification

Where supported by the active compiler and platform, run this target under the EventBus-owned AddressSanitizer, ThreadSanitizer, or UndefinedBehaviorSanitizer profile. Do not combine incompatible sanitizer runtimes. Sanitizer selection belongs to the parent EventBus CMake configuration, not this test source.

The test should be suitable for ThreadSanitizer because it exercises worker state, callback synchronization, stop requests, and shared ownership. A sanitizer run supplements deterministic assertions; it does not replace them.

## 10. Required quality extensions

Beyond the core scenarios, a production-grade suite should add focused cases when the corresponding public contract is available:

- Invalid constructor arguments are rejected synchronously without leaving a running thread.
- Empty Outbox behavior does not invoke the sender.
- Future-scheduled events are not sent before eligibility.
- Multiple pending events are processed in the documented deterministic order.
- A failed durable `RecordAttempt` prevents sender invocation.
- A failed durable `ScheduleRetry` increments storage-failure diagnostics and leaves the event recoverable.
- Sender exceptions are contained and converted to bounded failure diagnostics.
- Empty sender diagnostics receive a safe fallback reason.
- An exhausted callback exception does not terminate the worker.
- Expired Outbox events are not sent.
- A stop request prevents starting another event attempt.
- Repeated stop requests are idempotent.
- Concurrent `StopFor` callers do not race to join the same thread.
- A zero timeout has a defined, bounded result.
- Extreme timeout and timestamp values do not overflow deadline arithmetic.
- EventBus destruction and repeated shutdown preserve the same ownership and termination guarantees.
- Multiple workers do not accidentally process the same Outbox item concurrently unless an explicit lease/claim contract is added to the public Outbox API.

These additions must test supported public behavior. Do not invent a leasing guarantee or assert cross-worker exclusivity unless the production contract explicitly provides it.

## 11. Explicit non-goals

This test must not attempt to prove:

- Remote peer receipt or business processing.
- Exactly-once delivery across process or network failure.
- TCP framing, TLS, encryption, authentication, authorization, or peer discovery.
- Receiver-side duplicate suppression or acknowledgement validation.
- Dead-letter journal correctness.
- General EventBus publish/subscribe semantics unrelated to retry-worker lifecycle.
- Performance throughput or latency targets.
- Reliability of external network services.

Those concerns belong to their respective transport, security, acknowledgement, Outbox, dead-letter, EventBus, integration, or benchmark suites.

## 12. Acceptance criteria

The test source is complete only when all of the following are true:

- Every required scenario in Section 4 has an executable assertion.
- Recovery cases reconstruct the Outbox from the same persisted journal.
- Sender success is distinguished from acknowledgement.
- Exhaustion cannot silently discard an event.
- Quarantine acknowledgement follows successful transfer only.
- Operator redrive is explicit and durable.
- Stop, timeout, cancellation, deadline, reentrancy, and EventBus shutdown are bounded and observable.
- Shared dependency lifetime is verified through weak ownership observations.
- Fixtures are unique, isolated, and cleaned up safely.
- The target builds through the exported EventBus library and is independently selectable in CTest.
- The test passes on supported configurations and is clean under applicable sanitizers.
- No test requires a remote service, public network, machine-specific path, or manually prepared persistent state.

A passing test run is evidence for the scenarios actually executed on that toolchain and platform. It is not proof of behavior on untested platforms, nor a substitute for process-level and transport-level integration coverage.
