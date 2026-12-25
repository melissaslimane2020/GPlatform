# BenchmarkProcessMetrics.hpp — Design and Contract

## 1. Purpose

`BenchmarkProcessMetrics.hpp` defines the benchmark-only process-resource sampling contract for the EventBus benchmark executables. It provides a small, consistent way to take process-level snapshots around a measured workload and to report the difference between two snapshots.

The header is infrastructure for performance experiments. It is not part of the EventBus runtime, is not a production telemetry API, and must not be used to make runtime scheduling, admission, retry, or health decisions.

Its purpose is to add resource context to benchmark results:

- process CPU time consumed during the measurement interval;
- resident memory information observed at the sampling points;
- process I/O counters exposed by the host operating system;
- explicit information about which measurements were available and valid.

A benchmark result is meaningful only when its workload, measurement interval, platform, and metric semantics are recorded together.

## 2. Ownership and architectural placement

**Canonical owner:** Level 1 — Foundation / EventBus benchmark support.

**Canonical source path:**

`Levels/Level_1_Foundation/EventBus/benchmarks/BenchmarkProcessMetrics.hpp`

The header belongs in `benchmarks/` because its behavior is specific to benchmark instrumentation. It must remain independent of the public EventBus runtime API and must not be installed as part of the EventBus consumer SDK.

The owning benchmark CMake directory is responsible for providing the platform libraries required by the selected implementation. The header must not make production `GPlatform::Events` acquire benchmark-only dependencies.

## 3. Responsibility boundary

The component is responsible for:

1. capturing a best-effort snapshot of process-level resource counters;
2. representing each metric in a documented, stable unit;
3. distinguishing a valid zero measurement from an unavailable or failed measurement;
4. calculating safe interval deltas between compatible snapshots;
5. formatting benchmark diagnostics in a deterministic, machine-readable form when requested by the caller;
6. documenting platform-specific semantics and limitations.

It is not responsible for:

- measuring individual EventBus callbacks, allocations, threads, queues, or subscriptions;
- measuring system-wide CPU or memory pressure;
- attributing memory to a particular EventBus object or allocation site;
- measuring network latency or remote-host resource consumption;
- collecting per-thread CPU or I/O counters;
- providing continuous telemetry, sampling threads, or background workers;
- changing the benchmark workload or synchronizing its producers and consumers;
- deciding whether a benchmark result passes a performance threshold.

EventBus domain metrics are owned separately by `EventMetrics.hpp`. That API measures event counts, latency distributions, queue state, and delivery health. Process metrics describe the operating-system process containing the benchmark. The two data sets may be reported together, but their meanings must never be conflated.

## 4. Public namespace and API contract

The API belongs to:

```cpp
GPlatform::Events::Benchmarks
```

The public surface should remain small and value-oriented. Its conceptual model consists of:

- **ProcessMetrics:** one immutable-by-convention snapshot of process resource counters and their validity metadata;
- **CaptureProcessMetrics():** obtains one snapshot without changing the benchmark workload;
- **metric-delta calculation:** compares two compatible snapshots and an elapsed wall-clock duration;
- **formatting/reporting:** emits already-calculated values through a caller-selected output sink.

The snapshot should represent at least the following quantities:

| Metric | Canonical unit | Meaning |
|---|---|---|
| Process CPU time | seconds | Cumulative user plus kernel CPU time consumed by the process |
| Resident memory | bytes | Resident physical memory observed at the sampling point, with the platform's exact counter semantics documented |
| Read I/O | bytes | Read-transfer counter exposed by the operating system |
| Write I/O | bytes | Write-transfer counter exposed by the operating system |

Every metric must carry enough validity information to distinguish:

- a successfully sampled value of zero;
- a metric unsupported on the current platform;
- a sampling operation that failed;
- a value that is present but has different semantics from the preferred metric.

A missing metric must not silently become a valid zero. A failed read must not erase a previously captured value or be reported as successful measurement.

The API should use fixed-width unsigned integer types for byte counters and a duration/strongly documented floating-point representation for CPU time. Unit conversions belong at the reporting boundary, not in the platform sampling layer.

### Snapshot compatibility

A delta is valid only when both snapshots refer to the same process, use compatible counter definitions, and were obtained in the same benchmark execution. The API should make invalid comparisons detectable. It must not subtract counters from different processes, different runs, or incompatible fallback sources.

### Error behavior

Sampling is best-effort because operating-system APIs and pseudo-files may be unavailable. Failure should be represented explicitly and should not terminate a benchmark solely because an optional process metric could not be read. Resource exhaustion, allocation failure, and programming errors must not be silently converted into valid measurements.

## 5. Sampling lifecycle

The intended measurement lifecycle is:

1. Validate benchmark arguments and prepare the workload.
2. Capture the initial process snapshot immediately before the measured interval.
3. Start the workload's monotonic wall-clock timer.
4. Execute the workload without adding metric-specific synchronization to its hot path.
5. Stop the wall-clock timer at the benchmark's defined completion boundary.
6. Capture the final process snapshot as close as practical to that boundary.
7. Calculate deltas only for metrics valid in both snapshots.
8. Emit the workload result and process-resource result with their units and validity states.
9. Clean up temporary resources outside the measured interval unless cleanup is explicitly part of the scenario.

Use `std::chrono::steady_clock` (or an equivalent monotonic clock) for elapsed wall time. Wall-clock/calendar time is not suitable for throughput or CPU-utilization denominators because it can jump.

The benchmark must define whether the measured interval includes asynchronous draining, retry completion, journal replay, compaction, or shutdown. The process snapshot must bracket exactly the interval described by the scenario output.

## 6. Platform implementation contract

Platform-specific sampling must be isolated behind the same snapshot contract. Platform APIs must be checked for success, and native structures must be initialized and sized according to their documented contracts.

### Windows

The Windows implementation may use:

- `GetProcessTimes` for cumulative user and kernel process CPU time;
- `GetProcessMemoryInfo` with `PROCESS_MEMORY_COUNTERS_EX` for process memory information;
- `GetProcessIoCounters` for process I/O transfer counters.

CPU time is derived from the combined user and kernel `FILETIME` values, converted from 100-nanosecond units to seconds.

The memory counter must identify whether it represents the working set, peak working set, or another field. The selected field must be consistent between samples. Do not label a peak counter as current RSS.

I/O values must retain the operating system's documented process-I/O meaning. They must not be described as disk-device bytes or network bytes unless the source counter guarantees that interpretation.

When required by the Windows SDK/API selection, the benchmark executable must link the appropriate system library (including `psapi` for Process Status API usage). Such linkage belongs to benchmark targets, not the production EventBus library.

### Linux and other POSIX systems

The implementation may use:

- `getrusage(RUSAGE_SELF, ...)` for user and system CPU time and a documented memory fallback;
- `/proc/self/status` for current `VmRSS` when procfs is available;
- `/proc/self/io` for the kernel-reported `read_bytes` and `write_bytes` counters when available.

Linux `VmRSS` is reported in KiB and must be converted to bytes with checked arithmetic. Linux `/proc/self/io` counters have kernel/filesystem semantics and are not equivalent to the number of bytes requested by application-level read/write calls.

The `ru_maxrss` unit is platform-dependent. It must not be multiplied by a fixed factor on every POSIX platform. In particular, Linux and macOS expose different unit conventions. A fallback based on maximum resident set size is a peak measurement, not a current-RSS sample, and must be identified as such.

The presence of `/proc` must never be assumed for all POSIX platforms. If procfs is unavailable, report the preferred metric as unavailable or use a clearly identified, semantically compatible fallback. Do not silently substitute a peak value for current RSS.

### Cross-platform comparison

CPU time and I/O counters can differ in scope and accounting rules between operating systems. RSS may represent current working set, current resident set, or a peak fallback. Cross-platform reports must preserve the source and semantic label. A common unit does not make two different operating-system counters equivalent.

## 7. Delta and derived-value semantics

For a compatible pair of snapshots:

- CPU time delta is final cumulative CPU time minus initial cumulative CPU time.
- Read/write deltas are final counters minus initial counters.
- RSS change is a point-to-point change, not a cumulative counter delta.
- CPU utilization is derived from CPU time delta divided by elapsed wall-clock time.

A process may consume more than one logical CPU concurrently. Therefore, process CPU percentage calculated as:

```text
100 × process_cpu_seconds_delta / elapsed_wall_seconds
```

may legitimately exceed 100%. The report must state that this is process CPU usage relative to one logical CPU, unless a separately defined normalization is applied.

Counter rollback, process replacement, invalid snapshots, or incompatible metric sources must be surfaced as invalid deltas. Clamping a negative unsigned-counter subtraction to zero may avoid underflow, but it hides resets and must not be the only validity signal.

RSS is a gauge, not a monotonically increasing counter. Its delta should preserve direction (growth or reduction) where the output format supports signed values. It must not be described as total allocated bytes, peak memory, or leak evidence.

If elapsed wall time is zero or invalid, derived rates and percentages must be reported as unavailable, not as meaningful zero-valued measurements.

## 8. Output and reporting contract

Sampling and calculation should be separable from presentation. The capture routine should not print to standard output, change stream formatting flags, or interleave output from multiple benchmark threads.

The reporting layer should:

- use stable metric names;
- include explicit units in field names or accompanying schema;
- emit locale-independent numeric formatting;
- keep one scenario's result on a well-defined record boundary;
- identify unavailable metrics explicitly;
- avoid NaN/Infinity and ambiguous empty values;
- avoid changing the caller's stream formatting state;
- keep diagnostic errors on the benchmark's diagnostic channel, not mixed into machine-readable result records.

The existing benchmark vocabulary includes fields such as `process_cpu_percent`, `rss_delta_mib`, `io_read_delta_mib`, and `io_write_delta_mib`. Their definitions must match the semantics above. MiB conversion is a presentation concern and uses 1,048,576 bytes per MiB.

## 9. Performance and measurement perturbation

The instrumentation must be lightweight relative to the workload and must not run inside each event publish, callback, retry, or I/O operation.

- Capture only at defined measurement boundaries unless a scenario explicitly studies time-series sampling.
- Do not introduce locks shared with EventBus execution.
- Do not allocate or perform file parsing in a hot callback path.
- Do not add sleeps, thread joins, or synchronization solely for process sampling.
- Keep the number of samples and sampling overhead consistent when comparing revisions.
- Record the benchmark build configuration and instrumentation policy.

Process sampling itself has overhead. For very short workloads, the sampling cost may be material; repeat the workload, lengthen the measured interval, or report the limitation rather than presenting false precision.

## 10. Thread-safety and lifecycle

A snapshot is a value object and should be safe to copy, move, and inspect after capture. The sampler should not retain handles, references, file descriptors, or pointers whose lifetime extends beyond the capture call unless ownership is explicit and RAII-managed.

The sampling operation must be safe when called by a benchmark's controlling thread. If concurrent calls are supported, that guarantee must be explicit and no mutable global sampling state may be introduced.

The helper must not start background threads, register process-wide callbacks, mutate environment variables, or change process priority/affinity. It must not interfere with benchmark shutdown or resource cleanup.

## 11. Security and robustness

- Read only process-owned operating-system counters.
- Treat procfs text as untrusted input: parse the expected key, validate numeric conversion, reject overflow, and tolerate missing or malformed lines.
- Do not execute shell commands or invoke external utilities to obtain metrics.
- Do not read arbitrary paths or accept caller-provided paths for process data.
- Do not expose environment variables, command-line arguments, user identifiers, or unrelated process metadata in benchmark output.
- Check every native API return value and every file-open/read result.
- Use checked conversions for unit scaling and avoid integer overflow.
- Keep Windows macro hygiene (`NOMINMAX`) and platform include ordering correct.
- Ensure platform-specific headers are included only in the corresponding compilation branch.

## 12. Build integration and dependency rules

The benchmark CMake layer is the owner of this header's platform dependencies.

The expected integration is:

- EventBus benchmarks remain opt-in through `GPLATFORM_EVENTS_BUILD_BENCHMARKS`.
- The benchmark helper is included only by benchmark translation units that need process metrics.
- The helper does not add sources to, or link platform metric libraries into, `GPlatformLevel1EventBus`.
- Windows system-library linkage is applied only to executables that compile/use the corresponding API.
- POSIX sampling uses platform-provided interfaces and must not introduce a new third-party package.
- C++20 and the owning benchmark warning/sanitizer policy remain in effect.
- Benchmark executables remain standalone and are not registered as ordinary CTest correctness tests merely because they are built.

Any future extraction into a compiled implementation file must update the benchmark target source list and preserve the same benchmark-only dependency boundary.

## 13. Consumers and relationship to benchmark scenarios

The shared helper is intended for process-resource context in benchmark scenarios such as:

- TCP loopback framing and socket-I/O measurements;
- durable EventJournal append/recovery/replay measurements;
- Outbox append/acknowledgement/compaction measurements;
- Outbox retry and durable delivery measurements;
- in-process EventBus workload measurements, provided that the scenario uses the shared contract rather than maintaining a divergent sampler.

A scenario may omit a metric when it is irrelevant or unavailable, but it must not invent a value. The benchmark's primary workload measurements (throughput, latency distribution, accepted/rejected operations, replay counts, and correctness checks) remain authoritative for that scenario. Process metrics are supporting context, not substitutes for workload correctness.

## 14. Testing and verification expectations

The helper should have focused tests or a small benchmark-support validation executable covering:

1. successful snapshot capture on every supported platform;
2. explicit unavailable/failed metric states;
3. valid zero values versus failed sampling;
4. CPU-time unit conversion;
5. byte-unit conversion and overflow boundaries;
6. counter monotonicity and reset/rollback detection;
7. signed RSS growth and reduction;
8. zero/invalid elapsed duration handling;
9. malformed, missing, and overflowing procfs values;
10. Linux current-RSS versus peak-RSS fallback labeling;
11. output stability, units, locale independence, and stream-state preservation;
12. repeated capture and concurrent capture behavior where supported.

Platform-specific tests must be executed on their native environments. A successful Linux test does not validate Windows API linkage or Windows counter semantics. Sanitizer runs may help validate memory and concurrency safety but do not establish metric correctness.

Benchmark verification must distinguish source inspection, compilation, execution, and result interpretation. Never claim a platform was tested if only its conditional source branch was inspected.

## 15. Benchmark interpretation and limitations

Process-level measurements are influenced by unrelated work in the same process, runtime/library initialization, operating-system scheduling, filesystem cache, background maintenance, and the host's load.

For reproducible comparisons, record at least:

- repository commit SHA;
- benchmark executable and scenario;
- exact command line and workload parameters;
- build type, compiler, and relevant compiler flags;
- operating system and version;
- CPU model and logical processor count;
- storage device/filesystem when I/O is relevant;
- metric source and availability state;
- number of repetitions and summary method.

Compare repeated distributions under equivalent conditions. Do not infer a memory leak from RSS growth, disk throughput from process I/O counters, or total machine utilization from process CPU percentage.

## 16. Non-goals and prohibited interpretations

This header is not:

- a production profiler;
- a replacement for a dedicated profiler or OS performance analyzer;
- an allocation tracker;
- a leak detector;
- a per-thread or per-core sampler;
- a disk or network device monitor;
- a stable public SDK/ABI surface;
- a correctness oracle for EventBus delivery.

No benchmark report should use these counters alone to claim production readiness, scalability, durability, absence of leaks, or cross-platform performance equivalence.

## 17. Acceptance criteria

The file and its consumers satisfy the intended contract when:

- the API is isolated in `GPlatform::Events::Benchmarks`;
- snapshots expose CPU, resident-memory, and I/O values with explicit units and validity;
- platform sampling is checked and does not fabricate zero-valued success;
- Linux, Windows, and any additionally supported POSIX implementation document their exact counter semantics;
- CPU and I/O deltas reject invalid comparisons and RSS change preserves direction;
- capture is separate from formatting and does not perturb the measured hot path;
- platform dependencies remain confined to benchmark executables;
- benchmark output is stable, interpretable, and explicit about unavailable values;
- supported platforms have native validation evidence;
- the documentation, implementation, CMake wiring, and benchmark consumers agree.

A source-level implementation, a successful build, and a successful benchmark run are separate evidence levels. Each must be reported independently.
