# EventHistory Benchmarks — Performance and Correctness Contract

## 1. Purpose

`GPlatformEventHistoryBenchmarks` is the opt-in, standalone benchmark for the bounded, in-memory diagnostic history exposed by `GPlatform::Events::EventHistory`.

Its purpose is to measure the cost and resource behavior of retaining and querying recent event-delivery records under explicitly described workloads. It must help engineers answer:

- How much append throughput and append latency does the history sustain?
- How does query cost change with retained capacity, filter selectivity, and requested result count?
- What is the cost of copying returned records to the caller?
- How do concurrent appenders and readers contend on the history's synchronization?
- How do record metadata size, diagnostic reason size, and redaction classification affect the cost?
- Does the implementation preserve its bounded-retention and query correctness guarantees under every measured workload?

This benchmark measures the in-memory diagnostic history only. It is not a benchmark of EventBus publication, subscriber execution, durable audit storage, EventJournal persistence, distributed transport, or end-to-end event delivery. Results from those paths must be reported separately.

The benchmark is an engineering instrument, not a performance promise. No throughput, latency, memory, or scalability target is satisfied merely because an executable completed successfully.

## 2. Ownership and boundaries

- **Owning component:** Level 1 Foundation, EventBus.
- **Production API under measurement:** `<GPlatform/Events/EventHistory.hpp>`.
- **Benchmark source:** `EventHistoryBenchmarks.cpp`.
- **Build integration:** `benchmarks/CMakeLists.txt`, target `GPlatformEventHistoryBenchmarks`.
- **Build switch:** `GPLATFORM_EVENTS_BUILD_BENCHMARKS`, which is OFF by default.
- **Execution model:** an explicitly launched standalone executable. It is not a CTest test and must not run automatically during configure, build, install, or normal application startup.

The benchmark must not add production dependencies to EventBus, change public EventHistory behavior, or introduce benchmark-only branches into production code. Any optional measurement helper must remain isolated to the benchmark target.

## 3. Product contract that the benchmark must respect

The benchmark must treat EventHistory as a bounded diagnostic snapshot, not as a durable event log or source of truth.

The behavior to validate and measure includes:

1. **Bounded retention:** the number of retained records never exceeds configured capacity. A capacity of zero retains no records. Once full, insertion replaces the oldest retained record according to the documented retention policy.
2. **Append ordering:** records returned by the default query are in the documented newest-first order. Repeated wraparound must not duplicate, skip, or reorder retained records.
3. **Filtering:** every supported filter is applied with its documented semantics, including event identity, event type, source, tenant, workspace, channel, trace identity, correlation identity, sequence boundary, and status.
4. **Result limit:** a query returns no more than its requested limit. A zero limit returns no records. A limit smaller than the number of matches returns the newest matching records, not an arbitrary subset.
5. **Isolation:** records returned to callers are values/snapshots. A caller must not be able to mutate retained history by changing a returned record.
6. **Classification-aware redaction:** Confidential and Restricted records must not expose fields prohibited by the data-classification policy. Benchmark validation must check the returned values, not merely count records.
7. **Bounded diagnostic text:** any documented reason/detail limit is enforced before retained memory can grow without bound.
8. **Thread safety:** concurrent operations must preserve the above invariants and must not introduce data races, deadlocks, or invalid snapshots.

The benchmark is not allowed to weaken any of these guarantees to improve a reported number. In particular, it must not benchmark an unsafe lock-free approximation or omit redaction and record-copy costs while labelling the result as the production API's latency.

## 4. Required workload suite

A complete benchmark suite should expose independently identifiable scenarios. Each scenario must print its workload parameters and its own measurements; results from different scenarios must never be silently aggregated.

### 4.1 Append throughput and latency

Measure repeated appends at multiple history capacities and record profiles.

Required dimensions:

- Small, representative, and metadata-heavy records.
- Empty, typical, and maximum-supported diagnostic reason lengths.
- Public, Internal, Confidential, and Restricted classifications.
- Capacities that fit in cache, moderate capacities, and large operational capacities.
- Initial fill and steady-state wraparound as separate phases.

Report total append operations, elapsed wall time, operations per second, and append latency distribution. Clearly state whether the measured interval includes record construction, record copying/moving, redaction, lock acquisition, and slot replacement. Prefer separate measurements when these costs need to be distinguished.

### 4.2 Query throughput and latency

Measure queries against both partially filled and full histories.

Required query shapes:

- Unfiltered newest-first query.
- Selective event-type and source filters.
- Event ID and status filters.
- Sequence-boundary queries.
- Trace/correlation and tenant/workspace/channel filters.
- Combined filters with high and low selectivity.
- Small, medium, and full-capacity result limits.
- Zero-result and zero-limit queries.

Record the retained capacity, actual retained count, expected match count, returned count, and requested limit for every scenario. Query latency must include the cost of materializing the returned snapshot because that is part of the public API's caller-visible operation. If scan time and result-copy time are measured separately, label them as diagnostic sub-measurements and do not confuse them with end-to-end Query latency.

### 4.3 Concurrent readers and writers

Measure realistic contention with controlled thread counts:

- One writer and one reader.
- Multiple writers and one reader.
- One writer and multiple readers.
- Multiple writers and multiple readers.

Use a deterministic workload plan and verify that all threads finish. Report reader and writer operation counts separately, per-operation latency distributions, total elapsed time, and any failed or rejected operation. The benchmark must not infer correctness from elapsed time or from the final history size alone.

Concurrent workloads must define whether readers query continuously, periodically, or in fixed batches. Do not compare results from different scheduling patterns as though they were equivalent.

### 4.4 Retention and wraparound

Exercise histories at capacity boundaries:

- Capacity zero.
- Capacity one.
- First insertion and initial fill.
- Exactly-at-capacity state.
- One operation beyond capacity.
- Many complete wraparound cycles.

Validate the exact retained sequence range and newest-first order after each phase. Measure steady-state replacement separately from initial allocation/fill so the two costs are not conflated.

### 4.5 Redaction and record-size cost

Measure the append and query cost of records with different metadata footprints and classification levels. The benchmark must validate that the retained and queried records obey the classification policy in every scenario.

Never print original sensitive field values, payload contents, credentials, or diagnostic secrets as benchmark output. Use synthetic values and report sizes/counts only.

### 4.6 Allocation and memory behavior

Where reliable platform instrumentation is available, report process memory before and after a workload and explain the metric's scope. Distinguish:

- History slot capacity and retained record count.
- Benchmark-owned sample-vector memory.
- Process RSS or working-set observations.
- Allocation counts/bytes, if measured by a dedicated allocator instrument.

Do not label process RSS delta as EventHistory's allocation footprint. A bounded record count does not by itself prove a fixed byte ceiling because record strings and returned query snapshots consume memory.

## 5. Measurement methodology

A trustworthy run must:

1. Use an optimized Release build for performance comparisons. Debug and sanitizer builds are for correctness diagnostics and must not be mixed into performance baselines.
2. Print the benchmark name, scenario name, command-line parameters, build/configuration metadata when available, compiler identity, operating system, hardware concurrency, and commit identifier when supplied by the caller or build.
3. Separate setup, warm-up, measured execution, and validation. Warm-up operations must not silently enter the measured sample set.
4. Use `std::chrono::steady_clock` for elapsed-time measurements. Do not use wall-clock time for latency intervals.
5. Collect enough samples to make percentile reporting meaningful. State the percentile convention and sample count.
6. Report at least p50, p95, p99, and maximum latency for sufficiently sampled scenarios. For very small sample counts, identify percentiles as statistically weak rather than presenting them as stable estimates.
7. Report total elapsed time and throughput independently of per-operation latency. Do not derive one metric from a differently scoped interval.
8. Repeat runs and compare distributions. A single run is not a regression verdict.
9. Keep the host, power mode, compiler, build flags, and background-load conditions consistent when comparing commits.
10. Avoid console output, logging, filesystem activity, and unrelated allocations inside measured loops unless that activity is explicitly the subject of the scenario.
11. Use deterministic seeds and workload parameters where randomness is required. Print the seed.
12. Fail the process when a correctness invariant fails, a worker does not finish within its declared deadline, or the measured sample set is incomplete.

For concurrent runs, the benchmark must specify whether latency is measured from operation invocation to return, or from invocation through a completed reader/writer action. These are different measurements and must have different labels.

## 6. Output contract

Output must be machine-readable, stable, and self-describing. One line per scenario is preferred. A versioned JSON Lines format is suitable; a stable key-value format is also acceptable if values are escaped and field names are documented.

At minimum, each scenario should expose:

- benchmark and output schema version;
- scenario identifier;
- requested operation count;
- history capacity and retained record count;
- record profile/classification and relevant metadata/reason sizes;
- reader and writer thread counts;
- query filter shape and requested result limit, where applicable;
- successful operation count and validation status;
- elapsed nanoseconds/seconds and throughput;
- p50, p95, p99, and maximum latency in nanoseconds;
- memory/allocation metrics with their exact scope, when available;
- compiler/build/OS/hardware context or an explicit indication that a field is unavailable.

Do not emit a plausible zero for an unavailable metric. Use an explicit unavailable marker or omit the field according to the output schema. Keep summary output separate from raw samples; raw samples should be optional because they can be large.

## 7. Correctness gates and exit codes

Performance numbers are valid only if the scenario's correctness checks pass.

The benchmark must validate:

- retained size never exceeds capacity;
- zero-capacity behavior;
- exact retained sequence identities after wraparound;
- newest-first ordering;
- filter correctness against an independently computed expected result;
- result-limit behavior;
- classification redaction for every relevant classification;
- returned-snapshot isolation;
- exact successful/completed operation counts;
- worker completion and absence of benchmark-detected timeout;
- no invalid or missing latency samples.

Use documented exit codes consistently. Invalid command-line input should be distinguishable from a workload correctness failure and from an internal benchmark/runtime failure. A nonzero exit code must never be converted into a successful-looking summary.

The dedicated unit tests remain the primary deterministic correctness suite. The benchmark adds workload-scale validation; it does not replace `EventHistoryTests` or sanitizer/concurrency testing.

## 8. Command-line and workload configuration

The executable should support a documented, validated configuration surface rather than silently accepting malformed values.

The interface should allow the caller to select:

- operation count;
- one or more capacities;
- scenario or scenario group;
- reader and writer counts;
- record profile/classification;
- query limit and filter selectivity;
- warm-up and repetition counts;
- output format and optional output destination.

All numeric inputs must be parsed with error detection, range-checked before allocation, and rejected if trailing characters or overflow are present. Upper bounds must protect the benchmark host from accidental unbounded memory or runtime consumption. Defaults must be documented and deterministic.

A short/default profile should finish quickly enough for local developer use. A full profile should be explicitly requested. Do not make the benchmark a hidden long-running build step.

## 9. Build and execution

Enable the benchmark with:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_BENCHMARKS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target GPlatformEventHistoryBenchmarks
```

Run it explicitly:

```powershell
.`build\Levels\Level_1_Foundation\EventBus\benchmarks\GPlatformEventHistoryBenchmarks.exe`
```

The exact executable path depends on the generator and build layout. Multi-configuration generators may place the executable under a configuration directory such as `Release`.

The benchmark must remain opt-in. It must not be registered as a CTest test, run by default, or be triggered through CI workflows. Developers explicitly launch it when they need performance data.

## 10. Interpretation and regression policy

- Compare only equivalent scenarios with equivalent capacities, record profiles, query limits, thread counts, build modes, and host conditions.
- Treat p50 as typical observed latency, p95/p99 as tail observations, and maximum as an outlier-sensitive sample, not as a guaranteed upper bound.
- Throughput is workload- and host-dependent. It is not a universal EventHistory capacity guarantee.
- Query cost depends on retained history size, filter selectivity, result limit, synchronization contention, and the cost of copying matching records.
- Append cost can change between initial fill and full-capacity replacement.
- A faster result is invalid if it omits production redaction, synchronization, snapshot-copying, or required correctness checks.
- A regression threshold should be adopted only after collecting a stable baseline across repeated runs on controlled hardware. Thresholds must account for measurement noise and should be scoped per scenario.
- Preserve raw result artifacts with commit SHA and environment metadata when using results to justify an optimization.

No absolute performance target is specified by this document. Targets must be established from measured product requirements and representative deployment hardware, not invented from a developer workstation result.

## 11. Relationship to tests and neighboring benchmarks

- `tests/EventHistoryTests.cpp` verifies deterministic functional behavior such as bounded wraparound, query filters, redaction, zero capacity, and reason/limit boundaries.
- `GPlatformEventHistoryBenchmarks` measures the cost of those public operations under repeatable workload profiles.
- `GPlatformEventBusBenchmarks` measures event publication and consumer-delivery workloads. Its throughput and latency are not EventHistory measurements.
- `GPlatformEventJournalBenchmarks` measures durable journal append/recovery/replay. Its storage metrics are not in-memory history metrics.
- The broader EventBus benchmark guide documents the other standalone benchmark targets and common interpretation rules.

Do not combine these executables' results into a single EventBus performance number.

## 12. Change-control requirements

When the EventHistory API, retention semantics, filter set, redaction policy, or record layout changes:

1. Update the functional tests first or in the same change.
2. Update benchmark scenarios so every changed behavior remains represented.
3. Keep scenario names and output fields stable where semantics have not changed.
4. Version the output schema when consumers would otherwise misinterpret changed fields or measurement scope.
5. Record the exact commit and environment for before/after comparisons.
6. Do not claim an optimization based only on a microbenchmark if representative concurrent and query workloads regress.

This document defines the target contract for a mature EventHistory benchmark. It describes what the benchmark is required to measure and prove; it does not assert that every scenario or metric listed here is already implemented by the current executable.
