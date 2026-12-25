# EventConcurrencyTests — Concurrency Contract and Verification Specification

## 1. Purpose

`EventConcurrencyTests.cpp` is the dedicated executable regression boundary for concurrent use of the Level 1 EventBus. It must establish that the public EventBus contract remains correct when multiple producer threads publish simultaneously, subscriptions are created and retired while publication is in progress, asynchronous delivery is completing on worker threads, and shutdown races with admitted work.

This document specifies the required behavior and evidence for the test source. It is a target-state engineering contract, not a claim that every scenario below is already implemented or that the current test executable has passed.

The test is intentionally concerned with externally observable guarantees. It must exercise the public API and must not reach into private EventBus implementation state to make assertions easier.

## 2. Ownership, location, and boundaries

- **Owning level:** Level 1 — Foundation.
- **Owning system:** `Levels/Level_1_Foundation/EventBus/`.
- **Test source:** `tests/EventConcurrencyTests.cpp`.
- **This specification:** `tests/EventConcurrencyTests.cpp.README.md`.
- **Public dependency:** `GPlatform::Events`, consumed through `<GPlatform/Events/Events.hpp>` or the narrow public EventBus headers required by a scenario.
- **Build registration:** `tests/CMakeLists.txt`.
- **CTest identity:** `GPlatform.Events.EventConcurrency`.
- **Language contract:** C++20.

The test belongs beside the EventBus system because it verifies EventBus concurrency semantics. It is not a generic thread-pool test, a Level 6 runtime test, or a benchmark. It must not create a second event bus implementation, link private implementation sources directly, or depend on unrelated higher-level systems.

The EventBus implementation owns its synchronization, queue admission, subscriber lifecycle, worker coordination, and shutdown state. This test owns only its fixtures, producer/observer threads, synchronization gates, counters, and assertions.

## 3. Public behavior under test

The test must validate the following externally visible contracts.

### 3.1 Concurrent publication

- Multiple independent producer threads may call the supported publication APIs concurrently on one running EventBus.
- Each publication result must describe the actual outcome of that publication. A successful synchronous result must not be counted as delivered unless the expected subscriber callback actually ran.
- A publication accepted for asynchronous processing must eventually reach exactly one terminal completion outcome, subject to the documented shutdown/cancellation contract.
- No accepted publication may silently disappear, complete twice, or be attributed to another publication.
- Concurrent producers must not corrupt event payloads, routing context, event identity, subscriber state, or result accounting.
- The test must distinguish admission from delivery. `AcceptedQueued` means accepted into the asynchronous path; it is not proof that a subscriber callback has completed.

### 3.2 Subscription creation, replacement, and retirement

- A subscription becomes eligible for new delivery only according to the public registration contract.
- Reset/destruction closes admission for future deliveries without invalidating a callback that was already safely admitted.
- A callback already in flight must retain valid access to its captured state until it returns.
- Replacing a subscription must not leave the old callback eligible for new publications after retirement has taken effect.
- Concurrent registration and retirement must not cause duplicate invocation, use-after-free, iterator invalidation, deadlock, or lost completion.
- A publication racing with subscription retirement may legitimately observe either the old registration or no registration, depending on the documented admission linearization point. The test must not assume an arbitrary winner; it must assert that the observed outcome belongs to the allowed set and that accounting remains exact.
- A publication with no eligible subscriber must return the documented no-subscriber outcome and must not invoke a retired callback.

### 3.3 Asynchronous completion

- Every accepted asynchronous publication must invoke its completion callback exactly once, including the no-subscriber path and supported failure/cancellation paths.
- Completion must report a valid terminal `EventResult`; queued/accepted intermediate states must not be misreported as terminal delivery.
- Completion accounting must be independent of callback scheduling order.
- Completion callbacks must not run while an internal EventBus lock is held if that would expose user code to lock inversion or re-entrant deadlock.
- The test must prove completion cardinality, not merely wait until a counter appears to stop changing.

### 3.4 Queue pressure and backpressure

- Queue capacity and overflow policy must be treated as observable contract inputs.
- Under a reject-newest policy, an admission that exceeds available capacity must report the documented rejection outcome and must not later execute.
- Under policies that permit waiting or dropping, the test must verify the precise documented behavior without assuming that every attempted publication is accepted.
- Accepted work must remain bounded by configured queue and per-consumer limits.
- Rejected, dropped, timed-out, or cancelled work must be accounted for separately from delivered work.
- A stress scenario must never depend on an unbounded queue or unlimited worker creation.

### 3.5 Shutdown and lifecycle

- Shutdown must stop new admission according to the EventBus lifecycle contract.
- Work accepted before shutdown must either complete or be represented by the documented drain/cancel result.
- A draining shutdown must not report `Stopped` while admitted callbacks or completion callbacks remain outstanding.
- A bounded shutdown call must return the documented timeout result when a deliberately held callback prevents completion.
- A later shutdown attempt must be able to finish after the held callback is released.
- Repeated shutdown calls must not double-join workers, corrupt lifecycle state, or lose completion notifications.
- Test-owned threads must always be joined, and every gate that can hold a worker must be released on all normal test paths.

## 4. Required scenario matrix

The executable should remain a focused concurrency regression suite. Scenarios may be implemented as small, named helper functions within this source, but each must have independent setup, clear invariants, and deterministic teardown.

| Scenario | Required concurrent actors | Required assertions |
|---|---|---|
| Multi-producer synchronous publication | Several producer threads and one or more subscribers | Every expected publication has one valid result; callback count and payload aggregate match the submitted workload exactly. |
| Multi-producer asynchronous publication | Several producers, EventBus workers, completion observers | Every accepted item completes once; terminal statuses are valid; no completion is lost or duplicated. |
| Subscription churn | Publisher threads racing with a registrar/retirer thread | Only contract-permitted outcomes occur; retired slots receive no later admissions; no invalid status or lifetime failure occurs. |
| In-flight callback retirement | A publisher holding a callback and a thread resetting the subscription | Reset prevents future admission; the already-admitted callback safely finishes; idle/wait APIs report their documented state. |
| Consumer admission limits | Producers competing for a bounded consumer budget | In-flight and pending limits are never exceeded; overload is explicit; accounting returns to zero after completion. |
| Queue saturation | Producers and controlled queue consumers | Capacity is respected; each accepted/rejected/dropped item is accounted for exactly once. |
| Shutdown while work is held | Worker callback, shutdown caller, release controller | Timeout and stopped states are correct; no premature stopped state; release permits deterministic completion. |
| Repeated lifecycle race | Repeated isolated bus instances with controlled gates | No stale worker, callback, subscription, or state leaks between instances. |

The scenario matrix is the required coverage map. A scenario may be split across multiple test helpers, but it must not be silently omitted because another test happens to exercise a similar API in a single-threaded context.

## 5. Deterministic synchronization requirements

Concurrency tests must control ordering explicitly. They must not attempt to prove a race by hoping that the operating system schedules threads in a particular order.

Preferred synchronization mechanisms include:

- `std::promise` and `std::future` for one-shot readiness and release handshakes;
- `std::shared_future` for a release signal shared by multiple workers;
- `std::atomic` flags with explicit acquire/release ordering when a simple state flag is sufficient;
- `std::latch` or `std::barrier` when a fixed number of actors must reach a known phase;
- bounded waits that fail with a useful assertion rather than blocking the test process forever.

Rules:

1. Every wait for a worker, callback, producer, or completion must have a finite deadline.
2. Every deliberately blocked callback must have a guaranteed release path before its owning thread is joined.
3. Do not use arbitrary sleeps as the primary synchronization or correctness mechanism.
4. If a short polling loop is unavoidable because the public API exposes only a snapshot, use a monotonic deadline, a small bounded polling interval, and an assertion that identifies the missing condition.
5. Use `std::chrono::steady_clock` for elapsed-time and timeout assertions.
6. Do not assert a specific interleaving unless the test has established that interleaving with an explicit gate.
7. A timeout is a test failure with diagnostic context, not a reason to continue using possibly live threads or destroyed fixtures.
8. Use RAII guards for release signals and thread joining where practical so an earlier assertion cannot strand a worker.

A concurrency regression must be reproducible enough that a failure points to a violated invariant rather than a scheduling lottery.

## 6. Accounting and memory-ordering model

Every scenario must define its accounting equations before launching threads.

For asynchronous publication, track at least:

- attempted publications;
- accepted publications;
- rejected/non-accepted publications;
- terminal completion callbacks;
- delivered terminal outcomes;
- no-subscriber terminal outcomes;
- other documented terminal failures/cancellations;
- subscriber callback invocations.

The test must assert the relevant conservation equations. For example:

```text
attempted = accepted + rejected
accepted = completedExactlyOnce
completedExactlyOnce = delivered + noSubscribers + otherAllowedTerminalOutcomes
```

These equations must be adapted only where the selected public API explicitly defines additional outcomes. Do not classify a rejected admission as a completion if the API contract does not promise a completion callback for rejected work.

Use atomic counters for values updated by multiple threads. Choose memory ordering deliberately:

- relaxed ordering is suitable for independent statistical counters when no synchronization is derived from the counter;
- release/acquire ordering is required when a counter or flag publishes associated state to another thread;
- a future/promise handoff may provide the synchronization edge for state protected by that handoff.

Do not use a stronger memory order as a substitute for a missing ownership or synchronization design. Avoid reading non-atomic state concurrently unless it is protected by a mutex or a proven happens-before relation.

Counter overflow must be impossible for the bounded workload or explicitly guarded. Prefer unsigned fixed-width counters for event totals and check conversions when aggregating payload values.

## 7. Test fixture and lifetime rules

- Construct each EventBus instance with explicit, bounded configuration so queue capacity, worker count, and overflow behavior are visible in the test.
- Configure local test event routing through the supported public router API; do not bypass validation by reaching into internal state.
- Keep callback captures alive until every callback that could reference them has completed.
- Keep subscription handles alive for the exact period required by the scenario and reset them explicitly when the test needs to observe retirement.
- Join all producer, churn, controller, and observer threads before destroying the bus or any state they access.
- Prefer one bus instance per isolated scenario. Do not share mutable fixtures between independent CTest invocations.
- Avoid process-global names, fixed filesystem paths, external network access, and dependencies on wall-clock time.
- If a scenario uses persistence or temporary files in the future, it must use a unique temporary directory and remove only artifacts it created.
- Do not detach test threads.
- Do not catch and suppress unexpected exceptions from worker or completion code. Capture them safely and fail the owning scenario after all actors have been joined.
- A failed assertion must not leave an unreleased promise, blocked worker, or joinable thread whose destructor terminates the process without a useful failure explanation.

## 8. Failure reporting and diagnostics

Each scenario must make failures attributable. At minimum, diagnostic output or assertion context should identify:

- scenario name;
- producer/worker iteration or event identifier where applicable;
- attempted, accepted, rejected, completed, delivered, and terminal-outcome totals;
- expected versus observed callback/completion cardinality;
- shutdown status and bus state when lifecycle behavior is under test;
- the bounded wait that expired, if a timeout occurred.

Do not log event payloads or sensitive routing metadata merely to diagnose a race. Use synthetic event types and non-sensitive identifiers.

The process must return a non-zero exit status when an invariant fails. Assertions must remain enabled for this target in every supported build configuration. A test that times out, skips its central race, or exits while a worker is still active must never report success.

## 9. Build and CTest contract

The owning directory is `Levels/Level_1_Foundation/EventBus/tests`. The test is built as the `EventConcurrencyTests` executable, links only the public `GPlatform::Events` target, and compiles as C++20.

The CMake registration must preserve the following behavior:

- Build and register the concurrency target when either `GPLATFORM_EVENTS_BUILD_TESTS` or `GPLATFORM_EVENTS_BUILD_STRESS_TESTS` is enabled.
- Do not enable the full normal EventBus suite merely because the stress option is enabled.
- Apply the owning EventBus sanitizer helper to the test target.
- Keep assertions active with the compiler-specific options already used by the owning test configuration.
- Register the stable CTest name `GPlatform.Events.EventConcurrency`.
- Apply an explicit bounded timeout.
- When the stress option is enabled, attach the labels `events;stress;concurrency`.
- When only the normal test option is enabled, attach the labels `events;concurrency`.
- Do not register the executable when both test and stress options are disabled.
- Do not add a duplicate target or duplicate CTest registration elsewhere in the repository.

The test source must not introduce new global compiler flags, sanitizer options, or production dependencies.

## 10. Developer workflows

Run these commands from the repository root on a supported C++20 toolchain. They configure and execute local CMake/CTest targets only; they do not invoke GitHub Actions.

### Normal EventBus test profile

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --config Debug --target EventConcurrencyTests
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\.EventConcurrency$" --output-on-failure
```

### Concurrency-only stress profile

```powershell
cmake -S . -B build-events-stress -DGPLATFORM_BUILD_TESTS=OFF -DGPLATFORM_EVENTS_BUILD_TESTS=OFF -DGPLATFORM_EVENTS_BUILD_STRESS_TESTS=ON
cmake --build build-events-stress --config RelWithDebInfo --target EventConcurrencyTests
ctest --test-dir build-events-stress -C RelWithDebInfo -L "stress" --output-on-failure
```

### Sanitizer profile

Use only a sanitizer supported by the active compiler, platform, and EventBus CMake configuration. ThreadSanitizer and AddressSanitizer must not be combined in one incompatible runtime configuration. The selected sanitizer must instrument the EventBus library and this test consistently.

A sanitizer build is additional evidence, not a substitute for deterministic synchronization and correct assertions. Record the exact compiler, CMake generator, configuration, sanitizer selection, command, and exit status when reporting results.

## 11. Acceptance criteria

The source is acceptable only when all applicable criteria are satisfied:

- [ ] Concurrent synchronous publishers preserve exact callback and result accounting.
- [ ] Concurrent asynchronous publishers preserve exact admission and completion accounting.
- [ ] Every accepted asynchronous publication reaches exactly one permitted terminal completion.
- [ ] Subscription creation, reset, replacement, and destruction are safe under concurrent publication.
- [ ] Already-admitted callbacks remain safe while future admission is closed.
- [ ] No retired subscription receives a callback admitted after retirement has linearized.
- [ ] Per-consumer in-flight and pending limits are never exceeded.
- [ ] Queue capacity and overflow behavior are verified without losing accounting.
- [ ] Shutdown timeout, drain, repeated shutdown, and final stopped state are deterministic.
- [ ] All synchronization waits are bounded and all test threads are joined.
- [ ] No detached threads, unbounded waits, timing-luck assertions, or external services are used.
- [ ] Assertions remain enabled and failures return a non-zero process status.
- [ ] The target builds through the public `GPlatform::Events` CMake target and is discoverable through its stable CTest name.
- [ ] The normal and stress-only configuration gates behave independently.
- [ ] The test passes on each supported platform/toolchain where it is enabled, with sanitizer evidence recorded when available.

A checked item means there is executable test evidence for that behavior. Documentation, target registration, or successful compilation alone does not satisfy a runtime acceptance criterion.

## 12. Non-goals

This test is not responsible for:

- benchmarking throughput or latency; performance measurement belongs under EventBus `benchmarks/`;
- proving lock-free progress or wait-free guarantees that the public API does not promise;
- testing the internal implementation by accessing private classes or synchronization primitives;
- testing distributed TCP reliability, durable journal recovery, schema migration, or security-provider cryptography;
- validating higher-level game runtime scheduling or application lifecycle;
- claiming exhaustive proof that no data race exists solely because a finite stress run passes.

Those concerns belong to their respective owner-level tests, integration tests, benchmarks, or dedicated analysis tools.

## 13. Change discipline

When the public EventBus concurrency contract, subscription admission rules, queue policy, asynchronous completion semantics, shutdown behavior, or CMake feature gates change:

1. Update this specification and the owning EventBus test inventory.
2. Add or revise the smallest deterministic regression scenario that proves the changed behavior.
3. Verify that the test still links only the public owner target.
4. Run the focused CTest target, then the relevant broader EventBus suite where the environment permits.
5. Record unrun platform/sanitizer profiles explicitly.
6. Re-read the changed source, CMake registration, and this document together to ensure they describe the same contract.

The governing principle is simple: concurrency correctness must be demonstrated through observable invariants, controlled interleavings, bounded lifetimes, and exact accounting—not inferred from a high thread count or a successful process exit.
