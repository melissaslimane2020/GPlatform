# EventMetricsTests.cpp — Metrics Contract and Verification Specification

**Document status:** Normative target-state specification  
**Owning level:** Level 1 — Foundation  
**Owning system:** EventBus  
**Test source:** `Levels/Level_1_Foundation/EventBus/tests/EventMetricsTests.cpp`  
**Specification:** `Levels/Level_1_Foundation/EventBus/tests/EventMetricsTests.cpp.README.md`  
**Public dependency:** `GPlatform::Events`  
**Primary public headers:** `<GPlatform/Events/EventMetrics.hpp>` and `<GPlatform/Events/EventQueue.hpp>`  
**Language:** C++20  
**CTest identity:** `GPlatform.Events.EventMetricsTests`  
**Build owner:** `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`

This document defines the behavior that `EventMetricsTests.cpp` must prove when the EventBus metrics subsystem is production-ready. It is a normative contract and test plan, not an implementation inventory, a list of current defects, or evidence that every requirement is already implemented or passing.

---

## 1. Mission

`EventMetricsTests.cpp` is the focused verification boundary for the correctness, safety, boundedness, and public behavior of EventBus-local metrics.

It must prove that the metrics subsystem can observe event-pipeline activity without changing the event pipeline itself. Its central question is:

**Can concurrent EventBus activity be measured through bounded, privacy-aware, truthful metric values and immutable snapshots, while metric collection and export remain isolated from publication, delivery, acknowledgement, retry, and shutdown semantics?**

The test must cover the metric model as a public contract:

1. Counter semantics and accounting points.
2. Gauge ownership and health-state meaning.
3. Histogram boundaries, units, arithmetic, and consistency.
4. Bounded dimension aggregation and collision behavior.
5. Snapshot immutability and documented consistency.
6. Exporter isolation and exception behavior.
7. Scoped timing and generic measurement behavior.
8. Concurrent updates and concurrent snapshot readers.
9. Queue-owned metric integration without duplicate accounting.
10. Lifecycle, privacy, invalid input, and failure isolation.

The executable should remain deterministic and focused. It must not become a second EventBus integration suite, a benchmark, a distributed transport test, or a test of the internal implementation layout.

## 2. Ownership and architectural boundaries

EventMetrics is owned by Level 1 Foundation / EventBus. The test verifies the EventBus metrics contract through public interfaces and the exported `GPlatform::Events` target.

| Concern | Authoritative owner | Responsibility of this test |
|---|---|---|
| Event-pipeline metric definitions and accounting points | EventBus / EventMetrics | Verify the documented counters, outcomes, units, and update semantics |
| Queue depth, capacity, high-water mark, queue age, enqueue-to-dispatch observations | EventQueue | Verify queue measurements originate from queue state and are not independently double-counted |
| Consumer admission and per-consumer quota facts | Consumer admission subsystem | Verify only the documented bounded aggregate is exposed; do not recreate its quota test matrix |
| Callback execution and delivery outcomes | EventBusCore / delivery executor | Verify metric accounting at representative public integration boundaries |
| Retry execution and worker lifecycle | Retry worker and retry scheduler | Verify supplied observations are aggregated once and lifecycle state is truthful |
| Event history and audit records | EventHistory / EventAuditStore | Ensure metrics do not pretend to be a history or audit record |
| Durable delivery and recovery | EventJournal / EventOutbox / checkpoint and recovery owners | Ensure metrics do not claim persistence or delivery guarantees they do not own |
| General-purpose logs and diagnostic metric services | Level 1 LoggingDiagnostics | Verify only the adapter boundary; do not test the logging backend here |
| Trace IDs, spans, sampling, and trace export | Level 1 TracingProfiling | Verify metrics do not duplicate tracing ownership |
| Test registration and compiler/sanitizer policy | EventBus CMake configuration | Verify this executable remains registered against the public target |

The test must not:

- Include private implementation headers merely to inspect internal counters.
- Link EventBus production source files directly or create a duplicate library.
- Access private EventBusCore state, internal mutexes, or worker implementation details.
- Require a telemetry vendor, dashboard, network service, filesystem, or logging backend.
- infer queue depth, retry state, or health from unrelated counters.
- Turn metric collection into a prerequisite for event processing.
- Treat a successful exporter call as proof that an event was delivered.

## 3. Public contract under verification

### 3.1 Construction and initial state

A newly constructed metrics object must expose a fully initialized, valid state:

- All monotonic counters begin at zero.
- Every histogram has zero count, sum, maximum, and bucket counts.
- Every fixed dimension slot has zero outcome counters and a valid dimension/bucket identity.
- Gauges begin at their documented initial values.
- Health defaults must be explicit and must not imply that an unobserved component has passed a health check.
- No global singleton or state from another EventMetrics instance may leak into the new instance.

The test must distinguish an intentionally healthy initial default from an unknown/unavailable component. If the public API uses compatibility booleans, their exact interpretation must be asserted and documented.

### 3.2 Counter semantics

Counters represent monotonic totals over one EventMetrics instance's lifetime. The test must exercise each public counter operation independently and in combination:

- Published.
- Delivered, including its multi-increment argument.
- Failed.
- Rejected.
- Queued.
- Cancelled, including its multi-increment argument.
- SlowCallback.
- ConsumerAdmissionRejected.
- Per-dimension Published, Delivered, Failed, and Rejected outcomes.

For every counter, the test contract must identify what one increment represents: a publication attempt, accepted publication, callback invocation, terminal callback result, queue admission, cancellation, or another precisely named unit. These meanings must not be conflated.

Required properties:

- Taking a snapshot or exporting it never resets a counter.
- A retry must not silently count as a new publication unless the metric is explicitly an attempt counter.
- A partial fan-out may legitimately produce multiple consumer outcomes for one publication; global and dimension counters must state their respective units.
- Counter arithmetic must not wrap from the maximum unsigned value to zero. Saturation or another explicitly documented overflow policy is required.
- Multi-increment operations must behave correctly at zero, ordinary values, and numeric limits.
- Concurrent increments must not lose updates beyond a documented approximation policy. Exact atomic counters must be tested for exact totals.

The test must not assume that Published, Queued, Delivered, Failed, and Rejected are mutually exclusive. They describe different stages or outcomes and must be reconciled according to the accounting model.

### 3.3 Outcome semantics

The test must protect the following distinctions:

| Outcome | Required interpretation |
|---|---|
| Published | The event reached the documented publication accounting point; this does not imply queue admission or consumer delivery. |
| Delivered | A consumer callback completed successfully according to the delivery contract. |
| Failed | A named processing stage failed; it must not be used as a vague synonym for every non-success result. |
| Rejected | A validation, policy, authorization, capacity, or admission rule denied the operation. |
| Queued | Work was admitted to the relevant queue; it is not yet proof of dispatch or delivery. |
| Cancelled | Previously admitted work was cancelled according to the owning lifecycle contract. |

The same logical event may be published, queued, delivered to some consumers, rejected for another consumer, or partially failed. Tests must validate the documented accounting model rather than impose an artificial one-outcome-per-event rule.

### 3.4 Gauge semantics and ownership

The public snapshot may expose queue depth, active dispatches, pending tasks, and oldest event age. The test must verify that:

- Each gauge has one authoritative owner or a documented aggregation rule.
- Queue depth is not inferred from queued minus delivered counters.
- Pending tasks and queue depth remain distinct concepts.
- Active dispatches are not confused with worker-thread count.
- Oldest event age is a duration in microseconds, not a wall-clock timestamp.
- A gauge update replaces the current observation; it does not increment it.
- Zero is a valid measured value and is not silently treated as missing.
- Snapshot reads do not mutate gauges.

Where a gauge is supplied by a component snapshot, the EventBus aggregation path must use that snapshot once. It must not add a second independently maintained value that can drift from the authoritative component.

### 3.5 Health signals

Health fields describe the latest known state of supporting components. They are not event counters and must not trigger recovery.

The test must cover:

- Storage health transitions.
- Transport health transitions.
- Retry-worker running and stopped observations.
- Initial and unavailable/unknown semantics where represented by the API.
- The rule that reading metrics does not mark a component healthy.
- The rule that a worker-running flag comes from worker lifecycle state, not pending retry count.
- The rule that metric collection itself does not probe, restart, retry, or mutate the component being observed.

A boolean compatibility field must have a stable documented meaning. If a component is absent or has never reported health, the implementation must not silently present that absence as a successful health check.

## 4. Latency histogram contract

### 4.1 Metric kinds and units

The public latency kinds are independently meaningful and must not be merged:

- `EnqueueToDispatch`: elapsed time from successful queue admission to worker dequeue/start.
- `Callback`: elapsed time inside the explicitly defined consumer callback boundary.
- `RetryAttempt`: time spent executing one retry attempt, not the backoff wait before it.
- `Acknowledgement`: time spent processing the acknowledgement at the declared local or remote boundary.
- `StorageFlush`: time spent in the actual storage flush operation.

All elapsed durations must use `std::chrono::steady_clock` or an equivalent monotonic clock. Snapshot values expressed in microseconds must use one consistent conversion and rounding policy. Wall-clock time must never be used to compute elapsed duration.

### 4.2 Fixed bucket boundaries

The finite upper bounds are part of the metric schema:

`10, 50, 100, 250, 500, 1000, 2500, 5000, 10000, 50000, 100000, 1000000` microseconds.

There must be exactly one more bucket than finite upper bounds. The boundary convention is:

- Bucket 0: values less than or equal to 10 µs.
- Each middle finite bucket: values greater than the previous bound and less than or equal to its own upper bound.
- The final bucket: values greater than 1,000,000 µs.

The test must exercise zero, every exact finite boundary, values immediately above each boundary, and the overflow bucket. The expected bucket index must be calculated from the documented convention, not copied from an implementation loop.

### 4.3 Histogram invariants

For every valid observation:

1. Total count increases exactly once.
2. Exactly one bucket increases exactly once.
3. Sum increases by the normalized observation in microseconds.
4. Maximum becomes the greater of its previous value and the new normalized observation.
5. No adjacent bucket or unrelated histogram changes.

For every snapshot:

- Sum of all bucket counts equals histogram count.
- Empty histogram means count, sum, maximum, and every bucket are zero.
- Bucket bounds are monotonically increasing and stable for the schema version.
- The last bucket is an overflow bucket, not an exact upper bound.
- Percentiles must not be asserted as exact values when only bucket counts are available.

Negative or non-positive durations must follow a documented normalization policy and must never become huge unsigned values. Extremely large durations and conversion overflow must be handled safely. Invalid latency-kind values, including the `Count` sentinel and out-of-range casts, must never index outside the histogram array.

### 4.4 Multiple histogram instances

Each EventLatencyKind must update only its corresponding histogram. A callback observation must not affect retry, acknowledgement, storage, or enqueue-to-dispatch counts. The legacy/direct queue histogram field, if retained in a snapshot, must be tested as a documented compatibility view and must not be counted twice when combined with the latency array.

## 5. Bounded dimensions and privacy

The dimension model has three fixed categories:

- Consumer.
- EventType.
- Tenant.

Each category uses a fixed number of hash buckets. The test must prove that storage is bounded independently of the number of distinct input strings and that recording a new identity does not create an unbounded map or allocate per-identity storage on the hot path.

Required scenarios:

- Record each outcome for each dimension independently.
- Record all dimensions for one EventMetricDimensions value and verify that each category is updated once.
- Empty dimension values do not create a meaningful identity bucket unless the API contract explicitly says otherwise.
- Multiple distinct values that hash to the same bucket aggregate into that bucket.
- A collision does not masquerade as an identity-level lookup or exact attribution.
- Bucket indices remain within the fixed range.
- A large number of distinct dimension values does not change the fixed snapshot/storage size.
- Dimension totals remain bounded by the number of fixed slots, not the number of distinct identities.

The hash bucket is an aggregation key only. It is not anonymization, encryption, access control, or proof of identity. Raw consumer, event-type, and tenant strings must not be placed in exported metric labels by default. Event type identity must originate from stable registered schema names, not compiler-specific RTTI strings. Payloads, credentials, tokens, authorization headers, exception text, and arbitrary user content must never enter metric dimensions.

The test may use deterministic known strings to exercise the current documented hash function and collisions, but must not make a hash implementation detail an unversioned public identity guarantee. If the hash algorithm, bucket count, or privacy policy changes, the metric schema compatibility contract must be updated.

## 6. Snapshot contract

A snapshot is a value object representing a bounded observation of one EventMetrics instance.

The test must establish that:

- Snapshot creation does not reset or mutate source metrics.
- A returned snapshot remains unchanged after subsequent source updates.
- No mutable pointer or reference into internal storage escapes.
- Histogram count/sum/max/bucket relationships are valid.
- All fixed dimension entries carry the correct dimension and bucket indices.
- Repeated snapshots without intervening updates produce equivalent metric values.
- A snapshot taken during concurrent updates remains memory-safe and satisfies the documented weak- or strong-consistency guarantee.
- A snapshot after shutdown remains readable for the documented lifetime.
- Snapshot collection does not require an exporter, logger, filesystem, or network service.

A snapshot spanning multiple independent atomics is not automatically a globally atomic instant. Tests must not assert cross-counter transactional consistency unless the API explicitly provides it. Per-histogram invariants must nevertheless hold according to the histogram's synchronization design.

If schema version, collection timestamp, completeness, dropped-observation, or saturation metadata is added to the public snapshot, it must have a stable meaning and dedicated assertions. Missing component data must be distinguishable from a healthy component with zero activity.

## 7. Export boundary and failure isolation

`EventMetricsExporter` receives an immutable snapshot. It is an adapter boundary, not a collector and not an owner of EventBus state.

The test must verify:

- `ExportTo` supplies a value-equivalent snapshot.
- Export is invoked exactly once for one explicit export request.
- The exporter cannot mutate the source metrics through the supplied snapshot.
- Export is not invoked implicitly by counter updates or snapshot reads.
- An exporter exception propagates or is isolated according to the explicitly documented API contract; it must never corrupt metrics state.
- When used by EventBus integration, exporter failure cannot alter publication results, callback outcomes, acknowledgements, retry decisions, or shutdown completion.
- Export adapters run outside EventBus internal locks.
- A slow exporter cannot block a metrics update or hold a queue/dispatch critical section.
- Export buffering, if introduced by an adapter, is bounded and has explicit backpressure/drop accounting.
- No payload or sensitive identifier is exported.

The core metrics test must not require a concrete telemetry vendor. A small deterministic fake exporter is sufficient to verify the public boundary. Lock-isolation behavior should be verified through a controlled integration test at the owner boundary, not by reaching into private locks.

## 8. Scoped latency recorder

If the public API provides a scoped recorder, the test must prove:

- Construction captures the monotonic start time.
- Destruction records at most one observation.
- Normal scope exit records one observation.
- Early return records one observation.
- Exception unwinding records one observation without suppressing or replacing the original exception.
- Copy construction and copy assignment are prohibited.
- Move behavior is prohibited or explicitly tested according to the declared contract.
- The recorder cannot outlive the EventMetrics object it references.
- Nested recorders are independent observations unless an inclusive/exclusive policy is explicitly specified.
- Destruction is non-throwing.

A recorder's measured interval must match the exact scope in which it is created. Tests should use tolerant lower/upper bounds rather than brittle exact wall-time assertions.

## 9. Measurement wrapper

If a generic measurement wrapper is exposed, the test must validate its callable semantics as carefully as its timing behavior:

- The callable executes exactly once.
- Its return type, value, and value category are preserved.
- Both void and non-void callables are supported if promised by the API.
- Exceptions propagate unchanged.
- One latency observation is recorded on normal return and exceptional exit.
- Invalid metric kinds are handled safely.
- Instrumentation does not invoke the callable a second time.
- The wrapper's own instrumentation failure cannot hide the callable's original exception.

A generic boolean return value must not automatically be interpreted as storage health merely because the selected metric kind is StorageFlush. Storage health must be updated only through a typed storage result or an explicit result policy. The test must protect this distinction.

## 10. Queue and EventBus integration

The EventMetrics test may include small integration checks against public queue and EventBus interfaces, but must leave exhaustive behavior to their owning tests.

### 10.1 Queue integration

The queue owns queue depth, capacity, high-water mark, accepted/rejected/dropped counts, blocked producer observations, oldest queued event age, and enqueue-to-dispatch timing.

The test must verify a representative lifecycle:

1. Construct a queue with explicit positive capacity and policy.
2. Push a task and observe successful admission.
3. Pop the task through the public wait operation.
4. Execute the task.
5. Inspect the queue snapshot and verify the enqueue-to-dispatch histogram contains the expected observation.
6. Verify depth returns to zero and the task is not counted twice.

A queue's own metrics snapshot is authoritative for queue facts. EventMetrics aggregation must merge those facts once and must not add a second independent queue-depth counter. Capacity, overflow, drop-oldest, blocked-producer, timeout, priority fairness, and close/drain matrices remain owned by EventQueue and its focused tests.

### 10.2 EventBus integration

A small integration scenario should verify that a representative publication and callback update the appropriate EventBus metric categories without changing the EventResult or callback behavior.

At minimum, distinguish:

- Publication accepted versus queued.
- Callback invocation versus successful delivery.
- Callback failure versus terminal publication failure.
- Consumer admission rejection versus queue rejection.
- Local delivery versus remote acknowledgement.

The test must not duplicate EventCoreTests, EventConcurrencyTests, EventRoutingContractTests, EventDurabilityTests, or distributed transport suites. Those suites own the exhaustive behavioral matrices.

## 11. Concurrency and memory safety

EventMetrics is callable from multiple publisher, dispatch, retry, acknowledgement, queue, and snapshot-reader threads. The test must prove thread safety through public operations.

Required concurrency scenarios:

- Several writer threads increment the same counter; the final exact total matches the number of operations.
- Several writer threads update different counters concurrently; no cross-counter corruption occurs.
- Several threads observe the same histogram; count and bucket totals remain consistent.
- Multiple snapshot readers run while writers update counters and histograms.
- Multiple writers record bounded dimensions while readers inspect snapshots.
- Gauge and health updates race with snapshot reads without data races.
- Export requests operate on captured snapshots and do not mutate active collection.
- Queue activity and queue metric snapshots execute concurrently under a controlled workload.
- Repeated construction/destruction of independent EventMetrics instances does not leak state between instances.

Use barriers, latches, promises, futures, or explicit atomic gates to establish the required ordering. Do not rely on arbitrary sleeps as the primary synchronization mechanism. Every test-owned thread must be joined on all normal paths, and every blocking gate must have a deterministic release path.

The test must not claim lock-free behavior merely because atomics are used. The guarantee is data-race safety and bounded behavior under the documented synchronization model. ThreadSanitizer should be used where the toolchain supports it.

## 12. Invalid input, arithmetic, and robustness

The test must cover defensive behavior at every public boundary:

- Invalid EventLatencyKind values.
- The `Count` sentinel where it is not a valid observation kind.
- Invalid EventMetricOutcome values.
- Invalid EventMetricDimension values where accepted by any public API.
- Empty dimension values.
- Zero and negative durations.
- Very large durations and conversion boundaries.
- Counter and histogram arithmetic near numeric limits.
- Repeated snapshot/export calls.
- Exporter exceptions.
- Reentrant or slow exporter behavior where the integration contract permits it.

Invalid enum values must be rejected or ignored safely according to the API contract. They must never cause out-of-bounds access, undefined behavior, or corruption of an unrelated metric. Public `noexcept` declarations must be honored; tests must not expect exceptions from an operation declared non-throwing.

## 13. Determinism and test quality

The executable must be deterministic and suitable for normal CTest execution.

- Use explicit input values and explicit EventBus/queue configuration.
- Assert semantic results, not private implementation details.
- Avoid exact elapsed-time assertions that depend on scheduler timing.
- Use bounded waits with clear failure messages for asynchronous coordination.
- Avoid sleeps except for deliberately broad timing bounds where no synchronization primitive can express the contract.
- Keep each scenario isolated so one failure identifies one contract area.
- Use named helper functions for substantial scenarios rather than one opaque `main`.
- Avoid test-order dependencies, global mutable state, external services, and platform-specific assumptions.
- Ensure assertions remain enabled in the configured test target.
- Do not turn performance measurements into pass/fail thresholds in this unit test.

Performance and throughput claims belong in EventBus benchmarks. This test verifies correctness, not speed.

## 14. Required scenario matrix

| Scenario | Required evidence |
|---|---|
| Initial state | All counters/histograms/dimensions are initialized; gauge and health defaults have explicit meaning |
| Counter operations | Every counter increments by the correct amount and never resets on snapshot/export |
| Counter overflow | Maximum-value behavior follows the documented saturation/overflow policy |
| Outcome accounting | Published, delivered, failed, rejected, queued, and cancelled retain distinct meanings |
| Histogram kinds | Each latency kind updates only its own histogram |
| Histogram boundaries | Zero, exact bounds, just-above bounds, and overflow bucket map correctly |
| Histogram invariants | Bucket sum equals count; sum and max are correct |
| Invalid durations | Negative/non-positive and extreme durations are safely normalized or rejected |
| Invalid enum values | No invalid index, undefined behavior, or unrelated metric mutation |
| Dimension outcomes | Every outcome is recorded for consumer, event type, and tenant dimensions |
| Dimension collisions | Colliding identities merge within a bounded bucket and are never treated as exact identities |
| Dimension cardinality | Storage and snapshot shape remain fixed as distinct values increase |
| Gauge updates | Current values replace prior values and remain distinct from counters |
| Health transitions | Storage, transport, and retry-worker state report only their documented observations |
| Snapshot behavior | Snapshot is immutable, non-resetting, and internally valid |
| Concurrent writers | Exact counters and histogram invariants survive multi-threaded updates |
| Concurrent readers | Snapshot readers can run while updates continue without data races |
| Export success | Fake exporter receives the intended immutable snapshot exactly once |
| Export failure | Export failure does not corrupt metrics or EventBus outcomes |
| Scoped recorder | Normal, early-return, and exceptional exits record at most one observation |
| Measurement wrapper | Callable runs once; return/exception semantics are preserved |
| Queue integration | Queue-owned enqueue-to-dispatch data is observed and merged exactly once |
| EventBus integration | Representative publication/delivery/failure accounting matches externally visible behavior |
| Instance isolation | New instances start independently and do not inherit prior values |

The matrix is the coverage contract. A scenario must not be considered covered merely because a neighboring test invokes the same method once.

## 15. Build, registration, and execution contract

The test is owned by:

- `Levels/Level_1_Foundation/EventBus/tests/EventMetricsTests.cpp`
- `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`
- `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`

The executable must:

- Be declared in the EventBus test inventory as `EventMetricsTests`.
- Link only to `GPlatform::Events` for production functionality.
- Require C++20.
- Inherit the EventBus module's warning and sanitizer configuration.
- Be registered with CTest as `GPlatform.Events.EventMetricsTests`.
- Remain part of the normal EventBus unit/contract suite when `GPLATFORM_EVENTS_BUILD_TESTS` is enabled.
- Not require stress, benchmark, fuzzer, or hardware-specific options for its ordinary deterministic cases.

Typical module-level verification commands are:

```powershell
cmake -S Levels/Level_1_Foundation/EventBus -B build/eventbus-metrics -DGPLATFORM_EVENTS_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_STRESS_TESTS=OFF
cmake --build build/eventbus-metrics --config Debug --target EventMetricsTests
ctest --test-dir build/eventbus-metrics -C Debug --output-on-failure -R "^GPlatform\\.Events\\.EventMetricsTests$"
```

A sanitizer profile should be configured separately where supported, for example with `-DGPLATFORM_EVENTS_SANITIZER=THREAD` on a compatible GCC/Clang environment. Sanitizer availability and runtime support are platform/toolchain dependent.

The test source must not change global repository build policy, add production dependencies, or register duplicate test targets.

## 16. Failure diagnosis and reporting

A failure should identify the violated metric contract, not merely report that an aggregate assertion failed.

Assertions and helper names should make it possible to distinguish:

- Wrong accounting point or counter unit.
- Lost or duplicated counter update.
- Incorrect histogram bucket boundary.
- Histogram count/bucket inconsistency.
- Incorrect duration conversion or overflow.
- Dimension collision/cardinality misunderstanding.
- Snapshot mutation or reset.
- Incorrect health/gauge semantics.
- Exporter exception leakage or lock coupling.
- Queue metric double counting.
- Concurrency race or lost update.

Test output must not print raw tenant identifiers, payloads, secrets, credentials, or arbitrary application content. Diagnostic text should use synthetic identifiers and bounded descriptions.

## 17. Explicit non-goals

This test does not own or prove:

- EventBus routing authorization or schema validation.
- Event ordering, queue fairness, and all overflow policies.
- Exhaustive subscriber lifecycle and cancellation races.
- Retry scheduling policy, durable retry guarantees, or dead-letter retention.
- Journal, outbox, checkpoint, recovery, or audit persistence.
- TCP framing, distributed security, remote delivery, or exactly-once semantics.
- Logging backend retention, alerting, or dashboard rendering.
- Trace/span creation, propagation, sampling, or profiling.
- Performance claims, throughput targets, or latency SLOs.
- Production exporter connectivity to a vendor service.

Those contracts belong to their respective EventBus components, Level 1 owners, integration tests, or benchmark targets. EventMetricsTests may verify narrow integration seams without taking over those responsibilities.

## 18. Compatibility and evolution

Metric names, units, counter meanings, dimension categories, hash behavior, bucket boundaries, and health semantics are externally observable contracts.

Any change to them must be reviewed for:

- Source/API compatibility.
- Snapshot layout compatibility.
- Export schema compatibility.
- Counter accounting-point changes.
- Time-unit or rounding changes.
- Histogram boundary changes.
- Dimension bucket count or hash changes.
- Privacy and redaction policy changes.
- Health aggregation changes.
- Legacy snapshot-field behavior.

A metric whose meaning changes must receive a new name or schema version. An existing metric name must never be silently reused for a different quantity. Tests must be updated alongside the contract and migration notes.

## 19. Acceptance criteria

The EventMetrics test contract is satisfied only when all applicable conditions hold:

- [ ] Every public counter has an unambiguous unit and accounting point.
- [ ] Counter updates are thread-safe and overflow behavior is explicit.
- [ ] Every latency kind has a documented boundary and unit.
- [ ] Every valid latency observation updates exactly one bucket.
- [ ] Histogram count, sum, maximum, and bucket totals remain consistent.
- [ ] Invalid kinds and extreme durations cannot corrupt metric storage.
- [ ] Dimension storage is fixed-size and collision semantics are explicit.
- [ ] Raw sensitive identifiers and event payloads are excluded from metrics.
- [ ] Gauges have authoritative owners and are not inferred from unrelated counters.
- [ ] Health observations do not trigger recovery or imply unobserved health.
- [ ] Snapshots are immutable, non-resetting, and honest about consistency.
- [ ] Export receives immutable snapshots and is isolated from event processing.
- [ ] Scoped timing and measurement wrappers preserve callable/exception semantics.
- [ ] Concurrent writers and snapshot readers are covered.
- [ ] Queue and EventBus integration does not duplicate authoritative accounting.
- [ ] The test links the public EventBus target and is registered exactly once.
- [ ] Relevant sanitizer profiles can run where supported.
- [ ] The test remains deterministic and separate from benchmarks and stress-only profiles.
- [ ] Documentation describes intended guarantees without claiming unverified implementation or test results.

## 20. Governing principle

**EventMetricsTests.cpp must prove that EventBus observability is bounded, truthful, privacy-aware, concurrency-safe, and behaviorally invisible to the event-processing contract.** A metric is not correct merely because it increments; it is correct only when its meaning, unit, ownership, consistency limits, and operational interpretation are all defensible.
