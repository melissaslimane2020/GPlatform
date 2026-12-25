# EventMetrics.hpp — Normative Architecture and Engineering Contract

## 1. Document status and intent

This document defines the **target product contract** for `EventMetrics.hpp` in GPlatform. It describes what the public metrics model, instrumentation primitives, snapshots, and export boundary are required to mean when the EventBus observability subsystem is production complete.

This is a normative design document, not an implementation inventory. Requirements in this document must not be interpreted as proof that every capability is already implemented. The implementation, tests, and this contract must converge deliberately.

The contract applies to:

- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventMetrics.hpp`
- EventBus-owned metric instrumentation and aggregation.
- The EventBus queue and retry-worker measurements that are incorporated into EventBus snapshots.
- The EventBus integration boundary with Level 1 LoggingDiagnostics and TracingProfiling.

It does not redefine the ownership of logging, tracing, profiling, event history, durable journals, transport, or business state.

## 2. Product identity

`EventMetrics` is the EventBus-local measurement model. It answers quantitative questions about the event pipeline: how much work entered, how much was delivered, how much failed or was rejected, how long important stages took, how much work is waiting, and whether critical supporting components are healthy.

It is not:

- An event journal or an audit log.
- A replacement for `EventHistory`, `EventAuditStore`, or the durable `EventOutbox`.
- A distributed tracing implementation.
- A logging facade or diagnostic message store.
- A source of truth for consumer business state.
- A scheduler, queue, retry engine, transport, or health-recovery controller.
- A guarantee that every metric sample is durable or globally synchronized.

**Core principle:** metrics observe EventBus behavior without changing event semantics. Measurement must never become a prerequisite for successful publication, delivery, acknowledgement, retry, or shutdown.

## 3. Ownership and dependency boundaries

### 3.1 EventBus owns event-pipeline semantics

EventBus owns the definitions and instrumentation points for:

- Publication attempts and their outcomes.
- Queue admission, queue wait, and dispatch activity.
- Consumer admission and callback execution.
- Delivery and failure outcomes.
- Retry attempts initiated by EventBus-owned delivery/retry components.
- Acknowledgement and storage-flush timing when those operations are part of the EventBus contract.
- EventBus-specific health observations.

The metric model must not reach into unrelated subsystem internals to infer these values. Each owning component supplies a measurement through a narrow, explicit interface or contributes an immutable component snapshot.

### 3.2 Queue owns queue facts

The queue is authoritative for queue depth, capacity, high-water mark, overflow outcomes, blocked producers, and enqueue-to-dispatch timing. EventBus may aggregate these values into a wider snapshot, but must not maintain a second independently updated queue-depth counter that can drift from the queue.

### 3.3 Consumer admission owns consumer quota facts

Per-consumer admission state is authoritative for in-flight work, pending work, admission rejection, callback failures, and slow-callback observations. EventBus metrics may provide bounded aggregate views. A global aggregate must not be presented as a per-consumer exact breakdown.

### 3.4 LoggingDiagnostics owns general-purpose metrics and logs

The EventBus metrics model is domain-specific and optimized for event-pipeline semantics. LoggingDiagnostics owns general-purpose diagnostic metric registration, logging, aggregation, retention, alerting, and diagnostic export services.

An adapter may translate EventBus snapshots into general-purpose counters, gauges, and histograms. Neither system should duplicate ownership or create a dependency cycle. EventBus must not call a logger or an external exporter from a callback's latency-sensitive critical section.

### 3.5 TracingProfiling owns traces and spans

TracingProfiling owns TraceId, SpanId, parent relationships, sampling, trace context propagation, profiling sessions, and trace export. EventMetrics owns aggregate numeric measurements. A metric may be correlated with a trace through approved identifiers or exemplars, but it must not copy full trace payloads or recreate span ownership.

### 3.6 No reverse dependency

The EventBus public metrics header must remain usable without requiring a logging backend, tracing exporter, dashboard, telemetry vendor, network connection, or platform-specific diagnostics implementation.

## 4. Architectural objectives

The final design must satisfy all of the following:

1. Correctly define every metric's event, unit, scope, update point, and reset/lifetime behavior.
2. Keep instrumentation bounded in memory and predictable in CPU cost.
3. Be safe under concurrent publishers, dispatch workers, retry workers, and snapshot readers.
4. Avoid blocking, allocation, I/O, logging, and exporter callbacks on hot paths unless an explicitly selected instrumentation mode permits them.
5. Make loss, overflow, approximation, saturation, and partial snapshots visible.
6. Avoid unbounded metric cardinality and accidental disclosure of tenant or consumer identifiers.
7. Separate monotonic duration measurement from wall-clock timestamps.
8. Provide immutable snapshots suitable for concurrent inspection and external export.
9. Prevent instrumentation failures from changing EventBus delivery outcomes.
10. Remain portable across supported C++20 platforms.
11. Support deterministic unit tests and repeatable performance benchmarks.
12. Preserve API and metric-schema compatibility through explicit versioning and migration.

## 5. Metric type system

The metric vocabulary must distinguish three fundamental types.

### 5.1 Counter

A counter represents a monotonically increasing total within one EventMetrics instance's lifetime.

Examples:

- Published attempts.
- Delivered callback invocations.
- Failed callback or pipeline outcomes.
- Rejected publication/admission attempts.
- Queued tasks.
- Cancelled tasks.
- Slow callback observations.

Counter requirements:

- Counters must never be decremented or reset as an incidental side effect of taking a snapshot.
- Updates must be safe from concurrent threads.
- The overflow policy must be explicit. Saturating at the maximum representable value is preferred to wrapping to zero and presenting a false decrease.
- A counter's scope and increment point must be documented.
- Retrying an operation must not silently double-count a logical event unless the metric is explicitly an attempt counter.
- The metric schema must distinguish logical events from attempts and callback invocations.

### 5.2 Gauge

A gauge represents a value that can increase and decrease.

Examples:

- Current queue depth.
- Active dispatches.
- Pending tasks.
- Oldest queued event age.
- Current health state.
- Retry-worker running state.

Gauge requirements:

- A gauge must have one authoritative owner or a clearly defined aggregation rule.
- Its update and observation semantics must be explicit.
- A value of zero must be distinguishable from an unavailable or not-yet-observed value where that distinction matters.
- A gauge must not be reconstructed from unrelated counters unless the relationship is mathematically valid and documented.
- Queue depth and pending work must not be conflated.

### 5.3 Histogram

A histogram represents a distribution of observations across bounded buckets.

It must expose at least:

- Observation count.
- Sum in the declared unit.
- Maximum observed value.
- Bucket counts.
- The exact bucket boundary convention.
- Overflow-bucket semantics.

Histogram requirements:

- Bucket boundaries must be monotonically increasing and fixed for a metric schema version.
- Every valid observation must increment exactly one bucket and the total count exactly once.
- The sum and count must use a documented overflow policy.
- The final bucket must represent values above the last finite boundary.
- Empty histograms must be represented unambiguously.
- A histogram snapshot must be internally valid even if it is only a weakly consistent view of concurrent updates.
- Percentiles must not be fabricated from bucket data. Any estimated percentile must be labelled as an estimate and identify the resolution limitation.

## 6. Event outcome semantics

The outcome model must use stable, explicit meanings.

| Outcome | Required meaning |
|---|---|
| Published | A publication reached the defined publication accounting point. This does not imply consumer delivery. |
| Delivered | A consumer callback completed successfully according to the delivery contract. |
| Failed | A defined processing stage failed. The stage must be identifiable in the metric schema. |
| Rejected | An operation was denied or not admitted by a validation, policy, authorization, quota, or capacity rule. |

The implementation must not treat these outcomes as mutually exclusive without a documented accounting model. A single publication can be published, delivered to some consumers, rejected by another consumer's admission quota, and partially failed. Global counters and per-dimension counters must state whether they count publications, attempts, callbacks, or consumer outcomes.

The following distinctions are mandatory:

- Publication accepted by the API is not equivalent to queued.
- Queued is not equivalent to dispatched.
- Dispatched is not equivalent to delivered.
- Transport accepted is not equivalent to remote acknowledgement.
- A retry scheduled is not equivalent to a retry executed.
- A callback failure is not necessarily a terminal event failure.
- A partial fan-out must remain distinguishable from total failure and total success.

## 7. Latency model

### 7.1 Clock source

Durations must be measured with `std::chrono::steady_clock` or an equivalent monotonic clock. Wall-clock time must never be used to calculate elapsed durations because clock adjustments can move backwards or forwards.

Snapshots express latency in an explicit unit. If the public representation is microseconds, every conversion and rounding rule must be stated. Sub-microsecond values may round down; they must not become negative.

### 7.2 Required latency dimensions

The EventBus latency model must support independent measurement of the stages that materially explain pipeline performance:

- Enqueue-to-dispatch: time from successful queue admission to worker dequeue/start.
- Callback: time spent executing one consumer callback, including only the work explicitly included by the instrumentation point.
- Retry attempt: duration of one retry operation, not the delay before the retry unless a separate retry-wait metric is defined.
- Acknowledgement: time spent processing the acknowledgement operation at the defined local or remote boundary.
- Storage flush: time spent in the actual flush operation, not the entire lifetime of a storage component.

Future additions such as serialization, middleware, transport send, transport round-trip, or end-to-end delivery must be separate metric kinds with documented start/end boundaries. They must not be silently folded into an existing histogram.

### 7.3 Bucket contract

The default histogram boundaries should cover the short local dispatch path and the longer persistence/retry tail. The selected boundaries are part of the metric schema and must be reviewed against real workload benchmarks.

For a finite upper-bound array:

- Bucket 0 contains values less than or equal to the first bound.
- Each subsequent finite bucket contains values greater than the preceding bound and less than or equal to its own bound.
- The final bucket contains values greater than the final finite bound.
- The number of buckets is the number of finite bounds plus one.

The implementation and tests must use the same boundary convention. Boundary values must be tested exactly, including zero and the largest finite boundary.

### 7.4 Invalid and extreme durations

- Negative durations must never be converted into huge unsigned values.
- Non-positive durations may be normalized to zero only when that is the documented clock/conversion policy.
- Conversion overflow must be detected or safely saturated.
- Extremely large durations must not corrupt the sum or bucket selection.
- A failed timing operation must not leave a partially updated histogram.

## 8. Metric dimensions and cardinality

The metric model may provide bounded dimensions such as:

- Consumer.
- Stable event type.
- Tenant scope, when explicitly permitted by the host's privacy policy.

Dimensions exist to support operational diagnosis, not to expose arbitrary application data.

Requirements:

1. The number of stored dimension buckets must have a strict configured upper bound.
2. High-cardinality labels must never create unbounded maps or per-value heap allocations on the dispatch path.
3. Hash-bucket aggregation must document that collisions merge unrelated identities and cannot be used as a unique lookup.
4. A hash bucket is not anonymization, encryption, or a security boundary.
5. Raw tenant identifiers, consumer names, payload fields, credentials, and user content must not be exported by default.
6. Any detailed identity-level breakdown must be opt-in, access-controlled, bounded, and subject to retention policy.
7. Empty or absent dimensions must have a documented behavior and must not accidentally map to a meaningful identity.
8. Hashing must use a stable, documented algorithm if bucket continuity across process runs is required. If per-process salting is used for privacy, snapshots must state that bucket identifiers are not comparable across runs.
9. The metric schema must define how dimension collisions and dropped dimension observations are counted.
10. Event type labels must come from stable registered schema names, not compiler-specific type names.

The dimension model must not imply that a bucket number is a tenant ID, consumer ID, or event type.

## 9. Snapshot contract

A snapshot is an immutable value object representing a bounded observation of EventBus metrics.

It should include:

- Global counters.
- Queue and dispatch gauges.
- Health observations.
- Latency histograms.
- Bounded dimension counters.
- Snapshot schema/version metadata when required by external compatibility.
- Collection time metadata only when its clock domain is explicitly identified.
- Completeness or loss metadata where observations may have been dropped.

Snapshot requirements:

- Taking a snapshot must not mutate or reset the source metrics.
- Snapshot creation must not block event processing for an unbounded duration.
- No reference or pointer into mutable internal metric storage may escape.
- Each histogram's count, sum, maximum, and buckets must be coherent with one another.
- A snapshot across multiple independent atomics is not automatically a globally atomic instant. The API must document weak consistency or provide an explicit stronger snapshot mechanism where a consumer needs one.
- Queue-owned measurements must be merged exactly once.
- Retry-worker measurements must be aggregated from valid worker snapshots and must not be counted twice.
- Health aggregation must define its rule. For example, aggregate storage health is healthy only if all relevant active storage participants are healthy; an absent participant must not be mistaken for a successful health check.
- A missing component snapshot must be distinguishable from a healthy component with zero activity.

A snapshot is an observation, not a transaction, event-history record, or durable checkpoint.

## 10. Health signals

Health fields describe the latest known state of supporting EventBus components; they are not counters.

The model must distinguish at least:

- Storage health.
- Transport health.
- Retry-worker running state.

The final health contract should also distinguish unknown, healthy, degraded, failed, and stopped where a boolean cannot represent the required operational state. If a boolean compatibility field remains public, its interpretation must be precisely documented.

Health requirements:

- A successful metric read must not itself mark a component healthy.
- A stale health value must be identifiable as stale or unknown.
- Worker-running state must be derived from worker lifecycle state, not inferred from pending retry count.
- A transport health signal must identify the scope it covers (local transport object, peer, or aggregate).
- Health collection must not trigger recovery, restart, retry, or policy mutation.
- Health reporting must not expose secret connection details or credentials.

## 11. Instrumentation API and hot-path rules

The instrumentation surface should remain small, explicit, and unsurprising.

Expected operations include:

- Increment a named counter or outcome.
- Record a latency observation.
- Update a gauge or component-health state.
- Record bounded outcome dimensions.
- Capture an immutable snapshot.
- Export a previously captured snapshot.

The final API must define argument validity, thread-safety, noexcept behavior, and failure semantics for every public operation.

Hot-path rules:

- Counter and histogram updates should avoid dynamic allocation.
- No filesystem, network, console, or logger I/O may occur during metric updates.
- No exporter callback may run while an EventBus internal lock is held.
- No metric update may call back into EventBus publication or dispatch.
- No metric failure may recursively publish another EventBus event.
- Lock-free behavior must not be claimed unless it is verified for the target atomic types and platforms.
- Memory ordering should be the weakest ordering that preserves the documented semantics; relaxed ordering is appropriate for independent statistical counters when no cross-field synchronization is promised.
- If an update can fail or be dropped, that condition must be observable through a bounded loss counter or snapshot status.

## 12. Scoped latency recorder

A scoped recorder may measure a duration from construction to destruction.

Its contract must define:

- The recorder holds a valid reference or lifetime-safe handle to the metric owner for its entire lifetime.
- Copying is prohibited.
- Moving is either prohibited or precisely specified.
- Destruction records at most one observation.
- Destruction is non-throwing.
- The measured interval includes exactly the scope in which the recorder is created.
- The recorder must not outlive the metrics object it references.
- Nested recorders are independent observations unless an explicit inclusive/exclusive model is defined.
- Early returns and exception unwinding still produce one duration observation.
- A disabled instrumentation mode should avoid unnecessary clock reads where practical.

A recorder must never silently turn a callback failure into success or suppress the original exception.

## 13. Measurement wrapper

A generic measurement wrapper may time an operation and return its original result.

Its contract must guarantee:

- The callable is invoked exactly once.
- The callable's return type and value category are preserved.
- Exceptions propagate unchanged unless a separate explicitly named error-conversion API is introduced.
- Timing is recorded on both normal return and exceptional exit.
- The timing category is validated before indexing metric storage.
- Any health side effect is narrowly tied to an explicitly documented operation and result contract.
- A generic callable returning `bool` must not automatically be interpreted as storage health merely because its latency kind is StorageFlush. Health updates belong to a typed storage operation or an explicit result policy.
- The measurement wrapper must not catch and discard exceptions.
- The instrumentation overhead must be benchmarked separately from the measured callable.

## 14. Export boundary

`EventMetricsExporter` is an adapter boundary, not the owner of metric collection.

Exporter contract:

- Receives an immutable snapshot.
- Does not receive mutable references to EventMetrics internals.
- Must not be invoked while internal EventBus or metric locks are held.
- Must document whether export is synchronous or queued.
- Must bound buffering and define backpressure/drop behavior.
- Must isolate exporter exceptions and failures from publication and delivery.
- Must not recursively export the same snapshot without an explicit recursion guard.
- Must not export event payloads or sensitive identifiers.
- Must expose export failure/loss separately from event processing outcomes.
- Must support graceful shutdown and clear ownership of any worker or buffer it creates.

The EventBus should capture a snapshot first and hand it to an exporter outside its critical sections. A production adapter may translate the snapshot into Level 1 LoggingDiagnostics metrics or a TracingProfiling-compatible metric stream. The core EventBus header must not depend on a concrete vendor exporter.

## 15. Privacy and security

Metrics can still reveal sensitive operational information even when event payloads are omitted.

The final contract must enforce:

- No payload serialization or payload retention for metrics.
- No raw secret, token, credential, or authorization header collection.
- No unrestricted tenant, project, workspace, or consumer identifiers in exported labels.
- Explicit privacy policy for dimension hashing and identity-level diagnostics.
- Access control at any external snapshot or dashboard boundary.
- Bounded metric names and dimension metadata.
- No untrusted string used as a format string, filesystem path, or exporter destination.
- No assumption that hashing makes a sensitive identifier safe to disclose.
- No inclusion of exception text that may contain secrets in metric labels.
- Clear separation between operational counters and security audit records.

Authorization decisions and security-sensitive denials remain subject to the EventBus security and audit contracts. Metrics are not a substitute for those records.

## 16. Lifecycle and reset semantics

An EventMetrics instance belongs to one EventBus runtime state/lifetime unless a broader aggregation owner is explicitly defined.

The contract must define:

- Construction state and initial counter values.
- Whether metrics remain readable during draining and after shutdown.
- When worker measurements stop changing.
- Whether snapshots can be captured after shutdown.
- Whether reset is supported. If it is, reset must be explicit, synchronized, and must not be triggered by export or snapshot.
- How a new EventBus instance obtains a fresh metric lifetime.
- How aggregate metrics across multiple EventBus instances are distinguished.

Metrics are process-local unless a separate aggregation layer combines snapshots. No implicit persistence or cross-process aggregation is promised.

## 17. Failure isolation

Instrumentation is best-effort observability and must fail safely.

- A failed exporter must not fail event publication.
- A failed metric adapter must not fail a consumer callback.
- A metric allocation must not occur on the normal hot path.
- Counter saturation must not wrap.
- Histogram overflow must not corrupt adjacent counters.
- Invalid enum values must be rejected or safely ignored without out-of-bounds access.
- A missing optional component must be reported as unavailable, not silently healthy.
- A snapshot failure must not mutate event state.
- Diagnostics must not create an unbounded recursive failure loop.

The EventBus must continue according to its delivery contract when optional metrics export is disabled or unavailable.

## 18. Compatibility and schema evolution

Metric names, units, dimensions, bucket boundaries, and outcome semantics form an observable contract.

Changes must be reviewed for:

- Source/API compatibility.
- Snapshot layout compatibility.
- Export schema compatibility.
- Bucket boundary changes.
- Counter semantic changes.
- Renaming or removal of dimensions.
- Changes to hash algorithm or bucket count.
- Changes to health aggregation.
- Changes to time units or rounding.
- Changes to event accounting points.

A metric that changes meaning must receive a new name or schema version. Reusing an old name with new semantics is prohibited. Consumers must be able to identify the schema version or deployment version associated with exported snapshots.

## 19. Required invariants

The implementation and tests must enforce these invariants:

1. Every valid latency observation increments exactly one histogram bucket.
2. Histogram bucket sum equals histogram count.
3. The sum of dimension buckets is bounded by the configured dimension storage and never allocates per identity on the hot path.
4. Snapshot does not reset counters or histograms.
5. Export receives a stable immutable snapshot.
6. Export failure cannot change an EventResult.
7. A callback exception remains a callback failure even when timing is recorded.
8. A rejected publication is not counted as delivered.
9. Queue depth is sourced from the queue's authoritative state.
10. Retry-worker latency is merged once per active worker snapshot.
11. No payload or secret is included in metric output.
12. Invalid enum values cannot index outside fixed arrays.
13. Counter overflow follows the documented saturation policy.
14. Concurrent updates and snapshots are free of data races.
15. Health state is not inferred from the success of metric collection itself.

## 20. Required test strategy

### 20.1 Unit tests

Tests must cover:

- Initial zero values and default health semantics.
- Each counter increment and multi-increment operation.
- Saturating counter behavior at numeric limits.
- Every latency kind and invalid enum handling.
- Zero, negative, exact-boundary, just-above-boundary, and overflow-bucket observations.
- Histogram count, sum, maximum, and bucket consistency.
- Duration conversion overflow.
- Dimension recording for every dimension and outcome.
- Empty dimension handling.
- Hash collisions and documented aggregation behavior.
- Dimension bucket bounds and no dynamic identity growth.
- Gauge updates and health transitions.
- Snapshot immutability and non-reset behavior.
- Exporter invocation and exporter failure isolation.
- Scoped recorder normal return, early return, and exception unwinding.
- Measurement wrapper return-type preservation and exception propagation.
- Storage health update only for an explicit typed storage result.
- Empty and unavailable component snapshots.

### 20.2 Concurrency tests

Tests must run many publishers, consumers, and snapshot readers concurrently and verify:

- No data races.
- No lost updates beyond the documented approximation policy.
- No counter wraparound.
- No out-of-range bucket writes.
- No deadlocks or lock-order inversions.
- No snapshot mutation after it has been returned.
- No exporter execution while internal locks are held.
- Stable behavior during queue close and EventBus shutdown.
- Correct aggregation while retry workers start and stop.

Run the relevant suite under ThreadSanitizer where supported. AddressSanitizer and UndefinedBehaviorSanitizer should cover memory and arithmetic/indexing errors.

### 20.3 Integration tests

Integration coverage must validate:

- EventBus publication and delivery accounting.
- Partial fan-out and consumer admission rejection.
- Callback retry and terminal failure accounting.
- Queue admission, queue wait, and dispatch timing.
- Retry-worker and storage-flush aggregation.
- EventBus snapshot consistency with queue and consumer snapshots.
- LoggingDiagnostics adapter translation.
- TracingProfiling correlation without ownership duplication.
- Privacy redaction at export boundaries.
- Disabled diagnostics and failed exporter behavior.

### 20.4 Performance tests

Benchmarks must measure:

- Counter-only update cost.
- Histogram update cost.
- Dimension recording cost.
- Snapshot cost as histogram and dimension counts grow.
- Export adapter cost separately from collection.
- Single-thread and contended multi-thread update throughput.
- EventBus throughput and p50/p95/p99 latency with metrics disabled and enabled.
- Memory overhead per EventMetrics instance.
- Impact of snapshots under sustained event load.

Benchmark output must identify compiler, build type, platform, CPU, worker count, workload, sample count, and instrumentation configuration. Performance claims must be based on reproducible measurements, not assumed from the use of atomics.

## 21. Operational interpretation

Operators and dashboards must interpret metrics conservatively:

- A rising queue depth may indicate producer pressure, consumer slowdown, or insufficient worker capacity; it does not identify the cause alone.
- A high callback latency distribution identifies slow callbacks but does not prove the EventBus scheduler is the bottleneck.
- A high rejection count must be separated by rejection reason where the contract allows it.
- A retry-worker running flag does not prove that retries are succeeding.
- A healthy transport flag does not prove that a remote consumer acknowledged a particular event.
- A zero delivery count may mean no subscribers, no traffic, or a broken instrumentation path; context is required.
- A histogram overflow bucket indicates observations above the configured range, not an exact maximum percentile.
- A dimension bucket is an aggregate group, not an identity.

Alerts must use rates, windows, workload context, and health freshness rather than treating one instantaneous snapshot as a complete diagnosis.

## 22. Public API design expectations

The public header should remain a compact, self-contained C++20 contract. It should expose only types and operations that consumers genuinely need.

Design expectations:

- Strongly typed enums with explicit underlying types.
- Stable sentinel values such as `Count` used only for array sizing and never accepted as a real metric kind.
- Value-initialized snapshot structures.
- Fixed-size storage for bounded hot-path histograms and dimension counters.
- Explicitly documented thread-safety on every public method.
- `noexcept` only where the implementation can honor it.
- No hidden global singleton.
- No platform-specific types.
- No mandatory dependency on third-party telemetry libraries.
- No event payload ownership.
- No accidental exposure of mutable internal counters.
- Clear separation between collection, snapshot, and export.

The header's include list should contain only the standard-library dependencies required by its public declarations and inline implementation. It should compile as a standalone public include.

## 23. Integration map

| Component | Relationship to EventMetrics |
|---|---|
| `EventQueue` | Supplies authoritative queue depth, queue age, and enqueue-to-dispatch histogram. |
| `EventBusCore` | Owns EventBus-level counters, callback latency, bounded dimensions, and combined snapshots. |
| `EventDeliveryExecutor` | Supplies retry/delivery timing and attempt outcomes through its owning EventBus path. |
| `DistributedOutboxRetryWorker` | Supplies retry, storage, and transport observations; EventBus aggregates worker snapshots. |
| `EventBusSnapshot` | Embeds an immutable EventMetrics snapshot for inspection. |
| `EventDiagnostics` | Formats a safe diagnostic summary; it must not become a second metrics collector. |
| `LoggingDiagnostics` | Receives translated metric snapshots through an adapter. |
| `TracingProfiling` | Correlates metrics with traces/spans using its own trace context contract. |
| `EventHistory` / `EventAuditStore` | Remain separate historical and audit records; metrics do not replace them. |

## 24. Acceptance criteria

The EventMetrics contract is ready for production use only when:

- Metric definitions and accounting points are documented and reviewed.
- Counters, gauges, histograms, dimensions, and health semantics are unambiguous.
- All updates are concurrency-safe and bounded.
- Snapshot semantics and consistency limits are explicit.
- Export is isolated from event processing and internal locks.
- Privacy and cardinality protections are verified.
- Unit, concurrency, integration, sanitizer, and performance coverage is present.
- EventBus metrics reconcile with authoritative queue and consumer measurements.
- The public header compiles independently for supported toolchains.
- Compatibility and metric-schema evolution are documented.
- Operational dashboards do not overstate what any metric proves.

## 25. Final engineering principle

EventMetrics must make the EventBus measurable without making it dependent on measurement. Its numbers must be explainable, bounded, privacy-aware, concurrency-safe, and honest about uncertainty. A metric is useful only when its meaning is stable enough that an engineer can make a correct decision from it.
