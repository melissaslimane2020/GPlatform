# EventBusBenchmarks.cpp — Engineering Specification

## 1. Purpose and status of this document

This document defines the engineering contract that `benchmarks/EventBusBenchmarks.cpp` is expected to satisfy. It describes the intended benchmark design and the evidence required from its measurements; it is not a line-by-line description of an implementation snapshot and it does not certify that any benchmark has been executed.

The source is an opt-in, standalone performance executable for the in-process EventBus product path. Its purpose is to measure the cost and behavior of representative synchronous and asynchronous event workloads under controlled producer, consumer, payload, traffic-shape, retry, and backpressure conditions.

The benchmark must remain a measurement tool, not a correctness-test substitute, a production service, or a new owner of EventBus behavior.

## 2. Architectural ownership and boundaries

- **Owning level:** Level 1 — Foundation.
- **Owning system:** EventBus.
- **Source:** `Levels/Level_1_Foundation/EventBus/benchmarks/EventBusBenchmarks.cpp`.
- **This specification:** `Levels/Level_1_Foundation/EventBus/benchmarks/EventBusBenchmarks.cpp.README.md`.
- **Build registration:** `Levels/Level_1_Foundation/EventBus/benchmarks/CMakeLists.txt`.
- **Owning build contract:** `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`.
- **Public API consumed:** `GPlatform::Events`, exported by the EventBus library target.
- **Executable target:** `GPlatformEventBusBenchmarks`.

The benchmark consumes EventBus through its public exported API and links the owning library target. It must not compile private EventBus implementation sources directly, reach into internal implementation headers, or create a second dispatch engine, queue, retry scheduler, subscription registry, or metrics implementation.

The benchmark owns only:
- workload construction and parameter selection;
- producer and consumer orchestration for the measurement;
- benchmark-local event types and callback behavior;
- measurement boundaries and sample collection;
- result validation and machine-readable, parseable output.

EventBus remains the sole owner of publication, subscription, routing, dispatch, queue admission, delivery, retry, backpressure, and shutdown semantics. Operating-system APIs used for process telemetry are measurement inputs only; they must not change EventBus behavior.

## 3. Intended workload coverage

The executable should provide a compact but representative view of the in-process EventBus. Each scenario must be separately named and independently interpretable. Results from different scenario families must never be merged into a single headline throughput number.

### 3.1 Synchronous dispatch

Measure the synchronous `Publish` path with:
- one and multiple producer threads;
- one and multiple independent subscribers;
- small, medium, and large payloads;
- steady and burst-oriented traffic patterns.

The benchmark must distinguish publication attempts from successful deliveries. A successful synchronous result is counted according to the public EventBus result contract, not inferred from the number of calls made.

Each producer must create its own event instance and sequence identity. Workload state shared by producer threads must use explicit synchronization or suitable atomic operations. Subscriber callbacks should perform a small, deterministic amount of work and should not introduce unrelated I/O, logging, allocation storms, or nondeterministic external dependencies.

The measured publication latency must be named precisely. If the synchronous API returns after the selected delivery work has completed, the reported latency is the call duration for that contract. The benchmark must not label it as end-to-end consumer processing latency unless the measured boundary actually includes all relevant consumer work.

### 3.2 Asynchronous dispatch

Measure the asynchronous `PublishAsync` path with the same producer, subscriber, payload, and traffic-shape dimensions where applicable.

The scenario must separately record:
- publication attempts;
- accepted queue admissions;
- rejected admissions;
- completion callbacks observed;
- successful deliveries;
- terminal non-delivery outcomes;
- work still outstanding at the end of the measurement.

An accepted enqueue is not equivalent to a completed delivery. Throughput and latency labels must state whether they refer to admission, completion, or successful delivery. The preferred delivery-latency boundary begins immediately before publication and ends when the corresponding completion callback reports its terminal result.

Completion callbacks may execute concurrently. Shared sample buffers and counters must be synchronized, and callback work must remain bounded. A scenario must not report success while accepted work remains outstanding.

### 3.3 Retry behavior

A retry scenario should use a deterministic consumer that fails a known number of initial attempts and then succeeds. It must:
- configure retry behavior through the public subscription policy;
- use a stable event identity for all attempts of the same logical event;
- distinguish attempts from logical events;
- verify the expected terminal outcome for every submitted event;
- report retry configuration and the number of successful logical deliveries;
- fail the executable if the configured retry path does not produce its expected result.

Intentional failures must be clearly identified as benchmark-generated faults. They must not be confused with unexpected benchmark or EventBus failures.

### 3.4 Backpressure and bounded admission

A backpressure scenario should use a deliberately constrained queue or consumer admission budget and a deterministic slow consumer. It must demonstrate both accepted and rejected work under the configured overload condition.

The output must identify the effective queue capacity, producer count, consumer behavior, admission timeout, and workload size. It must report accepted and rejected counts independently and verify that all accepted operations reach a terminal completion before the scenario is considered successful.

A rejected admission is an expected measurement outcome in this scenario, not automatically a benchmark failure. The scenario is invalid if it fails to produce the intended overload condition, silently loses accepted work, or leaves outstanding completion callbacks at the end of its bounded wait.

### 3.5 Workload matrix

The workload matrix should make the following independent dimensions visible in scenario names and output:
- dispatch mode: synchronous or asynchronous;
- traffic shape: steady or burst;
- producer count;
- subscriber/consumer count;
- payload size;
- retry or backpressure policy, when applicable.

A scenario name must be stable enough for comparison between revisions. If a parameter changes the workload semantics, it must be represented in the scenario identity or emitted as a separate explicit field.

## 4. Measurement model

### 4.1 Timing source

Use a monotonic, steady clock for elapsed-time and latency measurements. Wall-clock timestamps may be recorded as run metadata, but must not be used to calculate durations.

Measure and document distinct phases where useful:
1. setup and subscription registration;
2. process-metric baseline capture;
3. workload execution/admission;
4. asynchronous drain and completion;
5. final process-metric capture;
6. result validation and reporting.

The benchmark must define whether setup, thread creation, drain time, and reporting are included in each elapsed-time denominator. The chosen boundary must be consistent across comparable scenarios. If admission time and completion-drain time are both important, report them separately rather than hiding them in one ambiguous duration.

### 4.2 Latency distributions

For each scenario, collect individual samples at the declared boundary and report at least:
- p50;
- p95;
- p99;
- maximum;
- sample count.

Percentiles must be computed from a sorted, well-defined sample population using one documented quantile convention. The same convention must be used across revisions and platforms.

The sample population must be explicit. Do not mix rejected publication attempts with successful-delivery latency samples and then label the result as successful-delivery latency. If both attempted-call latency and successful-completion latency are useful, publish them as separate metrics with separate sample counts.

Latency sample collection must not dominate the measured workload. Use per-thread buffers where practical, merge after worker completion, and avoid a single contended lock on the hot path unless lock contention is itself the subject of the scenario.

### 4.3 Throughput

Throughput must state its numerator and time interval. Examples include:
- successful synchronous publications per second;
- accepted asynchronous admissions per second;
- successfully completed asynchronous deliveries per second.

Never use the generic label `throughput` without identifying the counted operation. Report attempted, accepted, rejected, completed, and delivered counts as separate values when they differ.

Use a sufficiently long workload to reduce timer granularity and startup noise. Avoid integer overflow in operation counters and intermediate arithmetic. If the elapsed duration is zero or invalid, emit an explicit invalid/unavailable measurement rather than manufacturing a plausible rate.

### 4.4 Process telemetry

Where supported, the benchmark may report:
- process CPU time and derived CPU utilization;
- resident-set size (RSS);
- process read-byte delta;
- process write-byte delta.

Every telemetry field must have a documented unit and sampling scope. Process-wide measurements are not per-event allocation or per-subscriber measurements. RSS deltas can be zero or negative in reality; the benchmark must not silently turn a decrease into evidence of zero memory use. OS I/O counters may remain unchanged when data is served from cache or when the platform exposes different accounting semantics.

Platform-specific sampling must be isolated behind small helpers. Failed or unsupported telemetry reads must be represented as unavailable, not as a measured zero. Unit conversion must account for platform differences, including the units returned by resource-usage APIs. Windows-only system libraries must be linked only where required by the owning benchmark build.

Telemetry sampling must not add filesystem writes, network calls, or expensive process inspection to the measured hot path.

## 5. Correctness and result validation

Performance output is trustworthy only when the benchmark proves that the measured workload completed according to its declared contract.

Each scenario must validate, as applicable:
- every producer thread was joined;
- every accepted asynchronous operation received exactly one terminal completion callback;
- successful delivery counts match the expected subscriber fan-out;
- rejected admission counts match the observed admission results;
- retry attempts and terminal delivery outcomes match the configured retry policy;
- backpressure actually occurred when the scenario claims to measure it;
- no accepted work remains outstanding at the end;
- subscriptions and EventBus instances are released or shut down deterministically.

Counters shared across threads must use appropriate atomics and memory ordering. A counter used only for independent increments can use relaxed ordering; a counter used to coordinate completion or observe preceding callback work requires a release/acquire or stronger synchronization relationship.

The executable must return a non-zero exit status if a required invariant fails, a worker cannot be created, a scenario times out, or the benchmark cannot establish a valid measurement. Expected rejections in an overload scenario must be validated against that scenario's declared policy rather than treated as unexplained errors.

All waits must be bounded. A timeout must be reported with the scenario name and outstanding counts. A timeout must not be followed by a success-shaped result.

## 6. Resource lifetime and concurrency safety

- Each scenario should own its EventBus instance, subscriptions, worker threads, sample buffers, and counters.
- Subscriptions must remain alive for the complete interval in which their callbacks are expected to run.
- Worker threads must be joined before their captured state is destroyed.
- Completion callbacks must not outlive stack objects they reference.
- EventBus shutdown must occur after producers have stopped and accepted asynchronous work has been drained, or through a documented cancellation/shutdown path whose result is checked.
- No detached threads are permitted.
- No callback may access a sample vector or counter after its owning scenario has returned.
- Avoid data races in benchmark state, including state used only by error reporting and timeout paths.
- Do not hold benchmark locks while invoking EventBus APIs or waiting for callback completion unless the scenario explicitly measures that lock interaction.
- Avoid recursive publication or blocking waits inside callbacks unless a dedicated scenario is explicitly designed to measure that behavior.

The benchmark must not change the EventBus public contract to make a scenario easier to measure.

## 7. Inputs and command-line contract

The executable should support a documented, bounded workload-size argument. Parsing must:
- reject malformed input;
- reject zero and values outside the documented safe range;
- detect numeric overflow and trailing non-numeric characters;
- provide a concise usage/error message;
- use deterministic defaults when no argument is supplied.

Any fixed-size scenario, such as a dedicated overload experiment, must clearly disclose its own event count and effective configuration in the output. It must not imply that a command-line argument controls a scenario when that scenario uses a separate fixed workload.

The benchmark should avoid an uncontrolled parameter explosion. Add command-line switches only when they improve repeatability or enable a necessary workload dimension, and document their defaults and bounds.

## 8. Output and result schema

The output should be line-oriented and machine-readable. A run-level record should identify:
- benchmark name and schema/version;
- executable version or repository commit SHA when supplied by the invocation environment;
- event count and hardware concurrency;
- operating system, architecture, compiler, and build configuration when available;
- timing boundary and percentile convention.

Each scenario record should include:
- stable scenario identifier;
- dispatch mode and workload parameters;
- attempted, accepted, rejected, completed, and delivered counts as applicable;
- elapsed duration and its measurement boundary;
- throughput metric name, value, and unit;
- latency sample count and p50/p95/p99/max in nanoseconds;
- process telemetry values, units, and availability state;
- validation outcome.

Keep output keys stable and avoid locale-dependent decimal formatting. Do not emit human-only banners into a stream intended to be parsed as structured output. If human-readable output is retained, keep it explicitly separate from the machine-readable result format.

A benchmark result is incomplete without its environment and revision metadata. The executable may accept metadata from the caller; it must not guess a commit SHA or compiler identity.

## 9. Reproducibility and fair comparisons

For meaningful comparisons between revisions:
1. Build the same commit configuration and optimization level, preferably Release.
2. Use the same compiler/toolchain version and relevant compile flags.
3. Run on the same host, CPU power profile, operating system, and background-load conditions.
4. Keep payload sizes, producer/consumer counts, queue capacity, retry policy, and event counts identical.
5. Warm up the process and relevant code paths before collecting comparison samples when warm-up affects the workload.
6. Repeat each scenario multiple times and compare distributions and run-to-run variation, not one isolated number.
7. Preserve the raw output, exact command, environment description, and commit SHA.
8. Investigate outliers and host contention rather than deleting inconvenient measurements without a documented rule.

A single benchmark execution is an observation, not a performance guarantee. Do not publish universal performance claims from one machine or one run.

## 10. Isolation from correctness tests and production behavior

This executable is an opt-in performance tool:
- it is built only when `GPLATFORM_EVENTS_BUILD_BENCHMARKS=ON`;
- it is not registered as a CTest correctness test;
- it must not run during CMake configuration, ordinary compilation, installation, or application startup;
- it must not be triggered automatically by GitHub Actions;
- it must not require production credentials, external services, or non-local infrastructure;
- it must not mutate repository data or user project data;
- temporary files, if ever required by a future scenario, must use a unique isolated temporary directory and deterministic cleanup.

The benchmark must remain separate from the distributed TCP, journal, history, durable Outbox ACK, and Outbox retry benchmark executables. Those executables represent different product paths and their measurements must not be combined with in-process EventBus results.

## 11. Build integration and invocation

The benchmark is registered by the EventBus benchmark CMake subdirectory as:

```text
GPlatformEventBusBenchmarks
```

The target must link the exported EventBus target, use C++20, inherit the repository's warning policy, and receive only the platform libraries needed for its telemetry implementation.

From the repository root, the intended opt-in build flow is:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_BENCHMARKS=ON
cmake --build build --config Release --target GPlatformEventBusBenchmarks
```

Run the executable explicitly:

```powershell
.\build\Levels\Level_1_Foundation\EventBus\benchmarks\Release\GPlatformEventBusBenchmarks.exe 10000
```

The exact executable path is generator- and platform-dependent. For single-configuration generators, the executable may be emitted without a `Release` directory. Use the path produced by the selected generator.

The benchmark must never be described as having run merely because it compiled. Record the actual command, exit code, host, build configuration, and output when reporting a measured result.

## 12. Failure behavior and diagnostics

Failures must be explicit and attributable. At minimum, report:
- scenario identifier;
- failed invariant or operation;
- expected and observed counts where relevant;
- timeout duration and outstanding work;
- telemetry fields that could not be sampled;
- process exit status.

Do not swallow thread creation failures, callback failures, EventBus result failures, or telemetry errors. A telemetry failure may be non-fatal if the metric is optional, but the output must mark that metric unavailable. A correctness invariant failure invalidates the scenario and must affect the process exit status.

Diagnostic output must not contain secrets, private event payloads, or unrelated user data. Benchmark event payloads should be synthetic and deterministic.

## 13. Acceptance criteria

The source conforms to this specification when all applicable criteria below are satisfied:

### Architecture and build
- [ ] The benchmark is located under the EventBus owner's `benchmarks/` directory.
- [ ] It links only through the public `GPlatform::Events` target for EventBus behavior.
- [ ] It is compiled as C++20 with the owning warning and platform-link settings.
- [ ] It is opt-in and is not registered as a CTest correctness test.
- [ ] It remains independent of the other EventBus benchmark executables.

### Workload and correctness
- [ ] Synchronous and asynchronous dispatch scenarios are clearly distinguished.
- [ ] Producer count, subscriber count, payload size, and traffic shape are explicit.
- [ ] Retry and bounded-backpressure scenarios verify their intended behavior.
- [ ] Accepted, rejected, completed, and delivered operations are counted separately.
- [ ] Every accepted asynchronous operation reaches a terminal completion before success is reported.
- [ ] All worker threads are joined and all scenario-owned resources have deterministic lifetimes.
- [ ] All waits and workload parameters are bounded.

### Measurement quality
- [ ] A monotonic clock is used for all durations.
- [ ] Every latency metric declares its measurement boundary and sample population.
- [ ] Percentiles use one documented, stable calculation convention.
- [ ] Throughput identifies its numerator and elapsed-time denominator.
- [ ] Process telemetry declares units, sampling scope, and availability.
- [ ] Measurement overhead is controlled and does not dominate the hot path.

### Reproducibility and reporting
- [ ] Scenario identifiers and output keys are stable.
- [ ] Run metadata identifies the build environment and source revision when available.
- [ ] Output can be retained and parsed without relying on locale-specific formatting.
- [ ] Invalid measurements and invariant failures produce explicit diagnostics and non-zero exit status.
- [ ] Documentation and reports distinguish compilation, execution, and verified performance observations.

## 14. Non-goals

This benchmark does not:
- prove correctness of all EventBus features;
- prove absence of data races or memory errors;
- replace unit, integration, concurrency, stress, fuzz, or failure-injection tests;
- measure distributed WAN performance, TLS/mTLS overhead, or remote peer behavior;
- establish durable journal or Outbox performance;
- measure per-allocation memory costs from process RSS;
- guarantee production latency or throughput;
- define or modify EventBus runtime policy.

Those concerns belong to the owning implementation, dedicated test suites, and the separate benchmark executables that exercise their corresponding product paths.

## 15. Related authoritative documents

- [EventBus system architecture and runtime contract](../README.md)
- [EventBus benchmark suite overview and workload matrix](README.md)
- [Benchmark target registration](CMakeLists.txt)
- [EventBus build options and target definition](../CMakeLists.txt)
- [Level 1 test ownership rules](../../../../TEST_OWNERSHIP.md)
- [Level 1 architecture overview](../../README.md)

---

**Documentation rule:** Update this specification whenever the benchmark's workload matrix, measurement boundary, output schema, command-line contract, platform telemetry, or build registration changes. Keep claims evidence-based: a documented requirement is not proof that the implementation or a particular benchmark run satisfies it.
