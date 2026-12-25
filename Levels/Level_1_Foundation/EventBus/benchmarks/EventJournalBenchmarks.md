# Event Journal Benchmark

## 1. Purpose

`EventJournalBenchmarks.cpp` defines the performance benchmark for the durable Event Journal owned by Level 1 Foundation's EventBus subsystem.

Its purpose is to measure the cost and resource footprint of the journal's complete durable-record lifecycle under a controlled, reproducible workload. It must provide evidence about:

- durable append throughput and per-append latency;
- journal reopen and recovery cost;
- full sequential replay cost;
- on-disk journal growth;
- process CPU, resident-memory, and I/O deltas where the host exposes those metrics;
- correctness of the records observed after reopening the journal.

The benchmark is an engineering measurement tool. It is not a unit test, a durability proof, a crash-consistency test, a storage-device certification, or a substitute for multi-process and fault-injection tests.

## 2. Ownership and architectural boundary

The benchmark belongs to:

`Levels/Level_1_Foundation/EventBus/benchmarks/EventJournalBenchmarks.cpp`

It measures the public `GPlatform::Events::EventJournal` contract. It must not reimplement the journal's record format, checksum algorithm, recovery procedure, locking protocol, or durability policy inside the benchmark.

The production implementation remains owned by EventBus. The benchmark may create temporary input data, call public journal APIs, time those calls, inspect public metrics, and validate observable results.

The benchmark must remain an opt-in executable. It must not run during ordinary configuration, compilation, installation, CTest discovery, or GitHub Actions execution.

## 3. Workload definition

### 3.1 Configurable record count

The executable accepts one optional positional argument:

`GPlatformEventJournalBenchmarks [record_count]`

The default workload is 20,000 records. A supplied count must be parsed strictly, without accepting trailing characters, sign ambiguity, overflow, or silent conversion errors. The accepted range is 1 through 250,000 records inclusive.

Invalid arguments must produce a concise diagnostic on standard error and a non-zero exit status. The benchmark must not begin creating or modifying its journal until argument validation has completed.

### 3.2 Record shape

The standard workload uses a stable event type, `benchmark.event`, and a deterministic 512-byte payload. The payload contents must be initialized explicitly and must remain identical across records in a run.

The benchmark must report the record count, payload size, and total logical payload bytes. It must not imply that logical payload bytes equal physical storage writes: journal headers, checksums, filesystem behavior, buffering, metadata, and device caches affect physical I/O.

The standard workload is a baseline, not a complete workload matrix. If payload-size or record-type variants are added later, each variant must be named and reported independently.

### 3.3 Isolation and temporary files

Each invocation must use a unique journal path in the host's temporary directory. The path must be unique across concurrent benchmark processes and must not collide with a developer's existing journal or another benchmark's files.

The benchmark must own and clean up every file it creates, including the journal, lock sidecar, recovery backups, and any staging artifacts that remain after an interrupted or failed run. Cleanup must be attempted on every exit path, including exceptions and failed assertions. Cleanup errors must be reported without hiding the original benchmark failure.

The benchmark must never target a repository file, a user project, or a production journal.

## 4. Required measurement phases

The benchmark must expose the phases as separate measurements. A duration must not silently combine unrelated work.

### 4.1 Durable append

1. Capture process metrics immediately before the measured workload.
2. Start the overall append-workload timer.
3. Construct the journal outside the per-record latency interval.
4. Append exactly the configured number of records using the public detailed append API.
5. Measure each append independently with a monotonic clock.
6. Require every append to report `Committed`.
7. Record the sequence returned by each successful append, and verify that the sequence is strictly contiguous and ends at the expected final sequence.
8. Stop the append-workload timer after all append operations have completed and the journal has left scope.

A result other than `Committed`, including `NotCommitted` or `DurabilityUncertain`, is a benchmark failure. The benchmark must stop rather than continue with a misleading throughput result. It must not retry an uncertain append or silently count it as successful.

The append latency distribution must include at least p50, p95, and p99. The percentile convention must be documented and applied consistently across runs. Throughput must be calculated from the complete append-workload interval and the exact number of committed records.

### 4.2 Reopen and recovery

Reopen the same journal in a new `EventJournal` instance after the append instance has been destroyed. Measure construction/reopen time separately from replay time.

This phase measures the cost of reacquiring the journal's process lock, inspecting the existing journal, and performing the implementation's normal open/recovery validation. It must not be described as a simulated crash or as proof that every power-loss scenario is safe.

The reopened instance must expose the expected final sequence. If a recovery report is available, report whether repair occurred and the recovered sequence/byte information without presenting an ordinary clean reopen as a repair.

### 4.3 Full replay

Measure a complete sequential replay using the public `Replay` API and a visitor that performs only bounded, predictable work.

The visitor must:

- count every record;
- observe the sequence of every record or otherwise verify the complete contiguous sequence;
- verify the expected event type and payload size;
- retain only aggregate validation state, not a second copy of the journal;
- return success for every valid record.

Replay must be considered successful only when the API succeeds, the replayed count equals the configured record count, the final replayed sequence equals the final committed sequence, and all record-level invariants hold.

The replay timer must exclude journal construction and must include the complete replay call. The benchmark must report replay duration and replay throughput separately from append throughput.

### 4.4 Storage and process metrics

Capture the journal's reported storage size after replay, while the reopened journal is still valid. Report the value in bytes.

Capture process metrics at clearly defined boundaries and report their deltas for the complete measured workload. The shared `BenchmarkProcessMetrics.hpp` helper is the common source for process CPU time, RSS, and process I/O counters.

Metric names and units must be explicit:

| Metric | Unit | Meaning |
|---|---:|---|
| Append throughput | records/s | Committed records divided by the append-workload duration |
| Append p50/p95/p99 | ns | Per-record append latency percentiles |
| Reopen/recovery duration | ms | Time to construct a new journal instance over the existing file |
| Replay duration | ms | Time spent in the complete replay operation |
| Replay throughput | records/s | Successfully replayed records divided by replay duration |
| Journal size | bytes | File size reported by the journal storage metrics |
| Process CPU | percent | Process CPU-time delta divided by elapsed wall time, multiplied by 100 |
| RSS delta | MiB | End RSS minus start RSS, clamped at zero by the shared helper |
| Process read/write deltas | MiB | OS-reported process I/O counter deltas |

Process metrics are host-dependent observations, not exact per-operation attribution. In particular, process I/O counters may be zero when the operating system satisfies operations from cache. RSS is not a count of allocations made by EventJournal. The benchmark must preserve these caveats in its documentation and output interpretation.

## 5. Output contract

The executable must emit one machine-readable summary line using stable `key=value` fields. The line must identify the scenario and include, at minimum:

- scenario name;
- configured record count;
- payload bytes per record;
- committed append count;
- append throughput;
- append p50, p95, and p99 latency;
- reopen/recovery duration;
- replay duration and replayed count;
- replay throughput;
- journal bytes;
- final committed and replayed sequence values;
- process CPU percentage;
- RSS delta in MiB;
- process read and write deltas in MiB.

The output must use invariant decimal formatting, avoid locale-dependent thousands separators, and keep units in field names or explicit suffixes. Diagnostics and errors belong on standard error so that the summary line can be consumed by scripts.

A summary line must not be emitted as a successful result when any required phase or invariant has failed. Do not print fabricated zero values for measurements that were not actually performed.

## 6. Exit behavior

The process exit status is part of the benchmark contract:

| Exit status | Meaning |
|---:|---|
| 0 | All configured records were durably committed, reopened, replayed, and validated; cleanup was attempted |
| 2 | Invalid command-line argument or unsupported record count |
| 3 | Append failed or did not report a committed result |
| 4 | Reopen, recovery, replay, sequence, count, type, payload, or other post-append validation failed |
| 5 | Benchmark setup, measurement, or resource-management failure not covered by the preceding categories |

An uncaught exception must not terminate the executable without a useful diagnostic and cleanup attempt. The exact internal error code mapping may be refined, but the meanings must remain documented and deterministic.

## 7. Timing and statistical rules

- Use `std::chrono::steady_clock` for elapsed-time measurements. Wall-clock time must not be used for latency or throughput.
- Keep setup, journal construction, payload initialization, and output formatting outside a phase's timer unless that work is explicitly part of the named phase.
- Do not sort or otherwise process the latency sample vector until all append timing has completed.
- Use one documented percentile-index convention for all reported percentiles.
- Guard every division against a zero-duration interval.
- Report the actual completed operation count, not the requested count, when a phase fails.
- Do not discard slow samples, warm-up samples, or outliers without explicitly defining and reporting that policy.
- Avoid background work, unrelated file activity, and concurrent runs when collecting comparative measurements.
- Run repeated independent processes and compare distributions. A single run is not a performance conclusion.

## 8. Reproducibility and comparison protocol

For every published or retained result, record:

- repository commit SHA;
- build configuration, preferably Release for performance comparisons;
- compiler name and version;
- C++ standard library and relevant runtime version;
- operating system and version;
- CPU model and logical processor count;
- storage device and filesystem;
- power/performance mode;
- exact command line and record count;
- whether the run was isolated or concurrent;
- the complete benchmark output.

Compare revisions on the same host, storage device, build configuration, and workload. Do not compare numbers collected under materially different environments as if they were directly equivalent.

The benchmark is a local storage microbenchmark. It does not measure network transport, distributed delivery, end-to-end EventBus dispatch, multi-host behavior, or application-level event processing.

## 9. Build and explicit execution

Enable the benchmark explicitly when configuring the repository:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_BENCHMARKS=ON
cmake --build build --config Release --target GPlatformEventJournalBenchmarks
```

Run it explicitly:

```powershell
.`build\Levels\Level_1_Foundation\EventBus\benchmarks\Release\GPlatformEventJournalBenchmarks.exe`
.`build\Levels\Level_1_Foundation\EventBus\benchmarks\Release\GPlatformEventJournalBenchmarks.exe` 50000
```

On single-configuration generators, the executable may be emitted at a different build-directory location. Use the actual generator output path.

The benchmark is not a CTest test and must not be invoked implicitly by CMake configuration or build. It must remain manually executed by the developer.

## 10. Relationship to correctness tests

Performance measurements and correctness tests have different responsibilities.

The EventJournal test suite must independently cover such behaviors as:

- append status and sequence semantics;
- reopen and replay correctness;
- incomplete-tail recovery and backup preservation;
- rejection of complete-record corruption and oversized inputs;
- process-lock ownership and contention;
- uncertain durability outcomes and fault injection;
- bounded replay buffering;
- backup, restore, and rewrite behavior where those APIs are under test.

The benchmark may validate its own workload's basic append/reopen/replay invariants, but it must not replace these targeted tests or introduce timing thresholds into correctness tests.

## 11. Acceptance criteria

The benchmark is fit for use when all of the following hold:

1. It builds only when the EventBus benchmark option is enabled.
2. It accepts the documented default and valid count range and rejects invalid input before file creation.
3. It uses a unique temporary journal and cleans up all owned artifacts on success and failure.
4. It reports append, reopen/recovery, and replay as distinct phases.
5. Every append must be explicitly committed; uncertain durability is a failure, not a success.
6. It validates replay count, contiguous sequence, event type, and payload shape.
7. It emits stable, unit-labelled, machine-readable measurements and sends diagnostics to standard error.
8. It reports process metrics with their platform limitations clearly understood.
9. It returns a deterministic non-zero status for every failed phase and never presents a partial run as a successful benchmark.
10. It remains manually invoked and does not run automatically as part of CTest or CI.

## 12. Related files

- `EventJournalBenchmarks.cpp`: benchmark executable and workload driver.
- `CMakeLists.txt`: opt-in benchmark target registration.
- `BenchmarkProcessMetrics.hpp`: shared process CPU, RSS, and I/O measurement helper.
- `../include/GPlatform/Events/EventJournal.hpp`: public journal API and observable metrics.
- `../src/EventJournal.cpp`: journal implementation and durability/recovery behavior.
- `../tests/EventJournalTests.cpp`: focused correctness, recovery, locking, and fault-injection coverage.
- `README.md`: EventBus benchmark inventory, build instructions, and cross-benchmark interpretation guidance.

This document defines the intended benchmark contract. Performance numbers are meaningful only when the executable, build, workload, host, and measurement boundaries conform to this contract.
