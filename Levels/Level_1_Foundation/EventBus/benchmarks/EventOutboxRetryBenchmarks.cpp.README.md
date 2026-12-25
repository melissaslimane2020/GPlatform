# EventOutboxRetryBenchmarks.cpp — Durable Retry Benchmark Contract

## 1. Purpose

`EventOutboxRetryBenchmarks.cpp` is the opt-in, standalone performance benchmark for the durable retry lifecycle implemented by `GPlatform::Events::DistributedOutboxRetryWorker` and `GPlatform::Events::EventOutbox`.

Its purpose is to quantify the cost and observable behavior of this controlled lifecycle:

1. A producer appends a durable event to the Outbox.
2. The retry worker discovers the pending event and records an attempt before invoking the sender.
3. The sender deliberately fails the first delivery attempt.
4. The worker persists the retry state and makes the event eligible again according to the retry policy.
5. A subsequent sender attempt succeeds.
6. The successful sender path commits the Outbox acknowledgement.
7. The benchmark verifies that the event is no longer pending and that the worker reports the expected lifecycle counters.

The benchmark is a measurement and verification client. It is not a second retry engine, a production transport, a delivery service, a recovery implementation, or a substitute for correctness tests.

The central question is:

> For a fixed, reproducible set of durable Outbox events, what retry-attempt cost, enqueue-to-success latency distribution, drain throughput, process resource delta, and final delivery state does the EventBus retry worker produce when the first sender attempt fails and a later attempt succeeds?

## 2. Ownership and architectural boundary

**Owner:** Level 1 — Foundation / EventBus.

**Source file:** `Levels/Level_1_Foundation/EventBus/benchmarks/EventOutboxRetryBenchmarks.cpp`

**Companion documentation:** `Levels/Level_1_Foundation/EventBus/benchmarks/EventOutboxRetryBenchmarks.cpp.README.md`

The benchmark must use only supported public EventBus interfaces:

- `GPlatform/Events/DistributedOutboxRetryWorker.hpp`
  - `DistributedOutboxRetryWorker`
  - `DistributedOutboxRetryWorker::Sender`
  - `DistributedOutboxRetryWorker::Snapshot()`
  - bounded shutdown through `StopFor()`
- `GPlatform/Events/EventOutbox.hpp`
  - `EventOutbox`
  - `OutboxEvent`
  - `EventId`
  - append, pending-state, and acknowledgement operations
- `GPlatform/Events/EventRetryPolicy.hpp` (through the worker's public dependency)
  - deterministic retry-policy configuration for a controlled benchmark scenario
- `BenchmarkProcessMetrics.hpp`
  - process CPU, resident-memory, and process-I/O observations

The benchmark must not include implementation files from `src/`, inspect private Outbox maps, alter journal records directly, encode or decode journal payloads itself, or bypass the worker's public lifecycle. The production implementation remains the single authority for retry scheduling, attempt persistence, deadline handling, cancellation, and worker lifecycle.

### 2.1 What is being measured

The benchmark measures the local durable Outbox and retry-worker path with a deterministic in-process sender. It includes the cost of the durable attempt/retry state updates performed by the worker and the durable acknowledgement performed by the benchmark sender after simulated delivery succeeds.

It does **not** measure:

- TCP framing, socket I/O, TLS/mTLS, WAN latency, packet loss, or a remote peer;
- production broker or service availability;
- consumer business logic or external side effects;
- multi-process contention or multi-host coordination;
- exactly-once delivery;
- a general-purpose production workload distribution.

The sender is deliberately synthetic. Its successful return means that the benchmark's simulated delivery and durable acknowledgement both succeeded. This makes the measured lifecycle repeatable; it must never be presented as a real network-delivery benchmark.

## 3. Production contracts the benchmark must respect

The benchmark's workload and interpretation must follow these invariants.

### 3.1 Durable admission

- Every measured event has a valid, non-zero, unique `EventId`.
- The event is appended through `EventOutbox::Append` before the worker starts.
- A failed append is a failed benchmark setup, not a rejected delivery sample.
- The benchmark must distinguish the number of events prepared, successfully appended, delivered, acknowledged, and still pending.
- The benchmark must not silently skip an event and then calculate throughput from the requested count.

### 3.2 Attempt persistence and retry

- An attempt is counted only when the worker successfully records the attempt in the durable Outbox state.
- The sender is invoked only through the worker's sender callback.
- A deliberate first-attempt failure must be deterministic and attributable to the event identity, not to a random timing race.
- A failed sender invocation must return a meaningful error string so the worker can persist the retry reason.
- Retry timing must be controlled by a valid `EventRetryPolicy`, with bounded attempts and a bounded delay.
- The benchmark must not sleep for the retry interval itself or implement a parallel retry loop. The worker owns retry eligibility and scheduling.
- The successful attempt must not be counted as delivered until the sender reports success.
- If the sender cannot durably acknowledge the event, it must report failure. The benchmark must not count transport success while leaving the event pending and then call the run complete.

### 3.3 Acknowledgement and pending state

- A successful acknowledgement removes the event from the pending set.
- The benchmark must verify both the worker snapshot and the Outbox pending state. A successful sender counter alone is insufficient.
- A zero pending count is meaningful only when it is paired with the expected successful delivery and acknowledgement counts.
- The benchmark must not infer exactly-once behavior from a single successful run. The worker's durable retry semantics are at-least-once across relevant failure windows; an external consumer may observe duplicates and must use idempotency where required.
- Acknowledgement is performed by the successful sender path in this controlled benchmark. The worker itself records attempts and reacts to the sender result; the benchmark must not describe the worker as automatically acknowledging the event.

### 3.4 Time and lifecycle

- All elapsed durations and latency samples use `std::chrono::steady_clock`.
- Wall-clock Unix timestamps are used by the durable Outbox retry record format, not for benchmark elapsed-time calculations.
- The worker, Outbox, sender callable, sender dependency lifetime token, and temporary journal must remain valid for the complete period in which the worker can access them.
- The worker must be stopped with a bounded wait and the result of `StopFor` must be checked.
- The benchmark must not read the final snapshot or destroy its resources until the worker has stopped.
- A timeout or failed stop is a benchmark failure, not a successful result with a warning.

## 4. Workload definition

The command-line argument is the number of distinct events in one run.

| Property | Contract |
|---|---:|
| Default event count | 1,000 |
| Minimum event count | 1 |
| Maximum event count | 10,000 |
| Payload size | 512 bytes per event |
| Payload contents | Deterministic repeated byte value |
| Event type | `benchmark.retry` |
| Event source | `outbox-retry-benchmark` |
| Event identity | Sequential, unique, non-zero IDs within the run |
| First sender result | Failure for every event |
| Later sender result | Success after the deliberate first failure |
| Retry policy | 3 maximum attempts; 1 ms initial and maximum delay; multiplier 1.0; jitter 0.0 |
| Worker acknowledgement timeout | 250 ms |
| Worker polling interval | 1 ms |
| Drain deadline | 30 seconds |
| Bounded worker stop | 2 seconds |

The event count is a workload-size parameter, not a producer-concurrency parameter. This scenario is intentionally a single benchmark producer followed by the worker's retry loop. It must not be labelled a multi-producer or parallel-sender benchmark.

The 512-byte payload is a fixed comparison workload. It is not a claim that all production events have this size. Different payload sizes, concurrency levels, retry distributions, and storage configurations require separate scenarios.

### 4.1 Input handling

The executable must accept at most one positional argument:

```text
GPlatformOutboxRetryBenchmarks [event-count]
```

The argument must be parsed as an unsigned integer with complete-string validation and explicit range checks before allocating event-sized buffers or creating the journal. Empty input, signs where not supported, trailing characters, non-numeric text, overflow, zero, and values above the maximum must fail cleanly with a concise diagnostic and a non-zero exit code. Parsing exceptions must not escape `main`.

No argument selects the documented default. Extra positional arguments must be rejected rather than ignored.

## 5. Required execution phases

The benchmark should have explicit phases so the timing boundary and failure source remain unambiguous.

### Phase A — Isolated storage setup

1. Create a unique journal path inside the operating system's temporary directory.
2. Ensure the path cannot collide with another benchmark process or a previous run.
3. Establish deterministic cleanup ownership immediately after path creation.
4. Construct a shared `EventOutbox` for that path.
5. Allocate per-event attempt tracking and latency storage only after validating the count.
6. Fail setup if the temporary directory, journal, or Outbox cannot be initialized.

The benchmark must not use a shared fixed journal filename. Cleanup must run on every exit path, including append failure, timeout, exception, and normal completion. Cleanup errors should be reported without hiding the primary benchmark failure.

### Phase B — Durable event population

For each event:

1. Assign a unique ID in the range `1..count`.
2. Set the fixed type, source, schema version, and deterministic payload.
3. Capture the event's enqueue-start timestamp from `steady_clock`.
4. Append it through `EventOutbox::Append`.
5. Record the enqueue-complete timestamp only after append succeeds.

The benchmark must preserve per-event timestamps so the delivery latency can be associated with the correct event. The append phase is outside the worker-drain throughput interval, but it is included in enqueue-to-success latency because the latency origin is captured before the durable append.

### Phase C — Deterministic sender fault injection

The sender callback must:

1. Validate that the event ID maps to a valid benchmark event index before accessing per-event state.
2. Increment the total sender-callback invocation counter exactly once per invocation.
3. Atomically claim the event's attempt ordinal.
4. On the first invocation for that event, return `false` with a stable, intentional failure reason.
5. On the subsequent invocation, attempt `EventOutbox::Acknowledge(event.id)`.
6. If acknowledgement fails, return `false` with an explicit acknowledgement error.
7. If acknowledgement succeeds, record the event's enqueue-to-success latency and return `true`.

The sender must be safe if the worker's execution model changes in the future. Per-event attempt state must use appropriate atomic or synchronized access, and shared latency storage must be protected or use independent per-thread buffers. No unsynchronized vector mutation is permitted.

The sender callback must not block indefinitely. It should observe the supplied stop token and deadline if it performs any wait or simulated I/O. The baseline scenario should avoid artificial sleeps inside the callback so it measures the retry and persistence path rather than a fabricated transport delay.

### Phase D — Worker execution and drain

1. Configure the deterministic retry policy described in the workload table.
2. Capture process metrics immediately before the measured worker phase.
3. Capture the worker-phase start timestamp.
4. Construct the retry worker with explicit shared ownership of the Outbox and sender dependencies.
5. Wait until the Outbox is empty or the 30-second drain deadline expires.
6. Record the drain completion timestamp.
7. Request bounded worker shutdown and require `StopFor(2s)` to return success.
8. Only after shutdown, read the final worker snapshot and process metrics.

The worker-phase elapsed time is the interval from worker startup to the observed end of the drain wait. It is the denominator for the worker-phase drain throughput. It excludes the earlier event-population phase and the subsequent worker join. This boundary must be retained in output documentation so results from different benchmark versions remain comparable.

If a separate full-lifecycle duration is added, it must be reported under a distinct field and must not silently replace the worker-phase throughput denominator.

### Phase E — Verification and reporting

Before printing a successful result, verify:

- every requested event was appended;
- every event reached the sender at least twice in this controlled first-failure scenario;
- the number of deliberate first-send failures equals the event count;
- the worker's successful-send count equals the event count;
- the number of recorded successful delivery-latency samples equals the event count;
- the Outbox pending count is zero;
- the worker reports healthy storage and transport at completion;
- the worker has stopped successfully;
- no sender callback remains in flight.

A failed invariant must produce a non-zero exit code. The output may still include diagnostic counters, but it must not be presented as a successful benchmark sample.

## 6. Metrics and precise meanings

All output is machine-readable `key=value` text on standard output. Diagnostics and fatal errors go to standard error. Field names must remain stable unless the companion README and any consuming scripts are updated together.

| Field | Meaning |
|---|---|
| `scenario` | Stable scenario identifier: `durable_outbox_retry` |
| `events` | Number of events successfully appended and expected to complete |
| `sender_calls` | Total invocations of the sender callback, including deliberate failures |
| `attempts` | Durable attempts recorded by the retry worker |
| `sent` | Sender invocations that returned success after the benchmark's durable acknowledgement succeeded |
| `send_failures` | Sender invocations that returned failure, including the intentional first-attempt failures |
| `remaining_outbox` | Number of events still pending after worker shutdown |
| `throughput_events_s` | Successfully completed events divided by worker-phase elapsed seconds |
| `p50_ns` | Median enqueue-to-success latency in nanoseconds |
| `p95_ns` | 95th-percentile enqueue-to-success latency in nanoseconds |
| `p99_ns` | 99th-percentile enqueue-to-success latency in nanoseconds |
| `storage_healthy` | Final worker storage-health flag, encoded as 1 or 0 |
| `transport_healthy` | Final worker transport-health flag, encoded as 1 or 0 |
| `process_cpu_percent` | Process CPU time delta divided by worker-phase wall time, multiplied by 100 |
| `rss_delta_mib` | Non-negative process resident-memory delta in MiB |
| `io_read_delta_mib` | Non-negative process read-I/O counter delta in MiB |
| `io_write_delta_mib` | Non-negative process write-I/O counter delta in MiB |

The process metric fields are supplied by `BenchmarkProcessMetrics.hpp`. They are process-level observations, not per-event allocations or storage-device telemetry. A zero I/O delta does not prove that no journal writes occurred; operating-system caching and counter semantics affect these values. RSS delta is not a peak-memory measurement and may be zero when the process reuses already committed pages.

### 6.1 Percentile convention

Latency samples must be sorted in ascending order after all worker activity has stopped. For a non-empty vector of size `N`, the benchmark uses the zero-based floor-index convention:

```text
index(p) = floor(p * (N - 1))
percentile(p) = sorted_samples[index(p)]
```

The percentile values are therefore observed samples, not interpolated estimates. Empty samples must never be reported as a successful run; zero is only a safe diagnostic placeholder when the benchmark is already failing.

### 6.2 Latency interpretation

The recorded latency begins immediately before durable append and ends after a later sender attempt has durably acknowledged the event. It therefore includes:

- the initial append operation;
- the worker's discovery and scheduling delay;
- the first sender invocation and its failure handling;
- durable retry-state persistence;
- the retry eligibility wait;
- the subsequent sender invocation;
- the successful acknowledgement commit.

It does not represent pure sender latency, pure journal append latency, network round-trip time, or acknowledgement-only latency. Those require separate benchmarks and separately named metrics.

### 6.3 Throughput interpretation

`throughput_events_s` describes the worker-phase drain rate for this fixed scenario. Its numerator is the number of completed events; its denominator begins when the retry worker is started and ends when the benchmark observes the Outbox drained. Since the append phase is excluded from this interval, this value must not be described as full producer-to-durable-delivery throughput.

## 7. Exit status and failure semantics

The executable must use stable, documented non-zero exit statuses. The exact numeric assignments may evolve only with this section, but they must distinguish at least:

| Failure class | Required behavior |
|---|---|
| Invalid argument or count outside range | Print usage/diagnostic; reject before allocating workload buffers |
| Temporary directory or journal initialization failure | Report setup failure; clean up any created resource |
| Event append failure | Stop population; do not start the worker or claim a completed run |
| Worker construction failure | Report configuration/lifecycle failure; clean up |
| Drain deadline exceeded | Request stop, attempt bounded join, report incomplete pending count |
| Worker stop timeout | Treat the run as failed; do not read mutable worker state as a final result |
| Sender acknowledgement failure | Preserve failure result; do not add a successful latency sample |
| Counter or pending-state mismatch | Report verification failure and return non-zero |
| Unexpected exception | Catch at the executable boundary, report diagnostic, and clean up |

The benchmark must not use `assert` as its only runtime verification mechanism because release builds may disable assertions. It must use explicit checks whose behavior is identical in Debug and Release.

## 8. Build integration

The benchmark is registered by:

`Levels/Level_1_Foundation/EventBus/benchmarks/CMakeLists.txt`

The expected executable target is:

`GPlatformOutboxRetryBenchmarks`

The EventBus benchmark option is opt-in and defaults to OFF:

```cmake
GPLATFORM_EVENTS_BUILD_BENCHMARKS
```

The module's benchmark helper links the executable against `GPlatform::Events`, requests C++20, applies the module's warning flags, and applies the selected EventBus sanitizer profile. On Windows, the benchmark target is also linked with `psapi` for process metrics.

Configure and build from the repository root:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_BENCHMARKS=ON
cmake --build build --config Release --target GPlatformOutboxRetryBenchmarks
```

Run explicitly:

```powershell
.\build\Levels\Level_1_Foundation\EventBus\benchmarks\Release\GPlatformOutboxRetryBenchmarks.exe
.\build\Levels\Level_1_Foundation\EventBus\benchmarks\Release\GPlatformOutboxRetryBenchmarks.exe 5000
```

On single-configuration generators, the executable may be under the corresponding build directory without the `Release` component. Use the actual generator output path.

The benchmark is not a CTest test and must not run during CMake configuration or ordinary compilation. Building the target and executing the target are separate, explicit user actions.

## 9. Reproducibility protocol

For meaningful comparisons:

1. Use a Release build with the same compiler version, optimization settings, and C++ standard.
2. Use the same host, CPU power profile, storage device, filesystem, and free-space conditions.
3. Keep event count, payload size, event metadata, retry policy, worker timing, and benchmark version identical.
4. Record the repository commit SHA, OS version, CPU model, compiler version, generator, build configuration, and exact command line beside each result.
5. Run several independent process invocations. Do not use one run as a performance conclusion.
6. Compare distributions and repeatability, not only the best throughput or a single percentile.
7. Avoid concurrent builds, benchmarks, antivirus scans, indexing, and unrelated storage-intensive workloads during controlled comparisons.
8. Report cold-start and warm-cache measurements separately if both are relevant.
9. Never compare results produced with different percentile conventions or timing boundaries as though they were equivalent.

The benchmark should not add an internal warm-up that silently changes the event count or retry distribution. If warm-up is introduced, it must be a separately reported phase excluded from measured samples.

## 10. Correctness and validation matrix

The benchmark's success criteria must be explicit and testable.

| Area | Required validation |
|---|---|
| Argument parsing | Default, minimum, maximum, zero, above maximum, empty, malformed, trailing characters, overflow, extra arguments |
| Event population | Unique IDs, exact payload size, all appends successful, no duplicate IDs |
| Fault injection | Exactly one intentional first failure per event |
| Retry lifecycle | At least two sender invocations per event; retry state persisted before retry |
| Acknowledgement | ACK failure is not counted as success; all completed events leave the pending set |
| Timing | Monotonic clock only; per-event sample tied to its own enqueue timestamp |
| Percentiles | Stable floor-index convention; no empty successful distribution |
| Concurrency | Atomic attempt tracking; synchronized or thread-local sample collection |
| Lifetime | Outbox and sender dependencies outlive worker execution |
| Shutdown | Bounded stop succeeds before snapshot, destruction, or cleanup |
| Deadline | Timeout produces failure and preserves diagnostic pending count |
| Temporary storage | Unique path and cleanup on every exit path |
| Metrics | Process metric collection failures/unsupported fields are interpreted as unavailable or zero according to the helper contract, not as proof of no resource use |
| Build | Opt-in target builds independently; not registered as CTest |
| Portability | C++20 and supported EventBus platform configurations compile without platform-specific assumptions in the benchmark logic |

The retry worker's unit and integration tests remain the authority for detailed correctness scenarios such as restart recovery, exhausted retry budgets, quarantine, sender exceptions, cancellation, deadline enforcement, shared dependency lifetime, and bounded shutdown. The benchmark verifies one controlled performance path; it must not duplicate the entire test suite.

## 11. Operational interpretation and limitations

- The deliberate first-attempt failure is a controlled fault-injection mechanism, not a statistical model of real transport outages.
- A 1 ms retry delay is a benchmark configuration. Scheduler granularity, operating-system scheduling, journal flush behavior, and worker polling can make observed wall time larger.
- The local sender performs no network I/O. Do not compare this benchmark directly with `EventBusTcpBenchmarks`.
- The worker scans pending Outbox events and processes eligible entries according to its implementation. This benchmark does not establish fairness or throughput under a large backlog with many concurrent producers.
- Process I/O counters may represent physical/process transfer accounting and can be affected by caching and platform-specific semantics.
- RSS delta can be negative in principle when sampled process state shrinks; the shared helper reports a non-negative delta by clamping decreases to zero.
- A successful run establishes only that this configured workload completed and passed its invariants. It does not prove crash consistency for every failure point, distributed consensus, exactly-once external effects, or production service-level objectives.

## 12. Non-goals

This executable must not grow into:

- a general-purpose benchmark framework;
- a TCP, TLS, or WAN benchmark;
- a benchmark of remote consumer business logic;
- a journal-format compatibility test that writes private records;
- a retry-policy implementation separate from EventRetryPolicy;
- a replacement for EventOutbox or DistributedOutboxRetryWorker;
- an automatic CI performance gate with machine-dependent thresholds;
- an automatically executed test or workflow.

Add a separate benchmark executable when a new workload needs materially different transport, payload, concurrency, durability, or failure semantics. Keep each result narrow enough that its metric names explain exactly what was measured.

## 13. Maintenance requirements

When changing this benchmark, review the implementation and this document together whenever any of the following changes:

- CLI defaults or accepted count range;
- event metadata or payload size;
- deliberate failure pattern;
- retry policy, ACK timeout, poll interval, or drain deadline;
- sender callback behavior or acknowledgement boundary;
- worker construction, ownership, or shutdown sequence;
- metric names, sampling boundaries, percentile convention, or units;
- temporary-file handling;
- CMake target name, registration, or platform link dependencies.

A benchmark result is trustworthy only when its workload, timing boundaries, success invariants, and reported units are explicit and stable.
