# EventOutboxAckBenchmarks.cpp — Benchmark Contract and Engineering Guide

## 1. Purpose and ownership

`EventOutboxAckBenchmarks.cpp` is the opt-in, standalone benchmark for the durable acknowledgement lifecycle of `GPlatform::Events::EventOutbox`.

It belongs to **Level 1 Foundation / EventBus** because it measures a foundational persistence primitive used by higher-level event delivery workflows. Its responsibility is measurement and verification only. It must not become a second Outbox implementation, a production sender, a test substitute, or a source of runtime policy.

The benchmark must answer a narrow, reproducible question:

> What latency, throughput, storage growth, maintenance cost, and restart-recovery behavior does the EventOutbox provide when a controlled workload durably appends events, acknowledges them, compacts retained history, and reopens the journal?

The executable measures the local durable Outbox API. It does **not** measure remote peer acknowledgement, TCP latency, end-to-end distributed delivery, consumer processing, or exactly-once external side effects.

## 2. Architectural boundary

The benchmark uses the public EventBus surface:

- `GPlatform/Events/EventOutbox.hpp` for `EventOutbox`, `OutboxEvent`, and maintenance metrics.
- `GPlatform::Events::EventOutbox` as the system under measurement.
- `EventJournal` indirectly, through the Outbox-owned durable journal.
- `BenchmarkProcessMetrics.hpp` for process CPU, resident-memory, and process-I/O observations.

It must not include or call private implementation details from `src/`, access Outbox internal maps, mutate journal bytes directly, bypass the public API, or duplicate journal encoding.

The Outbox journal is the idempotency scope. Acknowledgement removes an event from the pending set while retaining its identity as a durable tombstone for the configured retention window. The benchmark must preserve this distinction: **pending count**, **retained identity count**, and **journal file size** are different quantities.

### Related production contracts

The benchmark's interpretation must remain aligned with these contracts:

1. **Append-before-ACK lifecycle:** an event must be durably appended before its ID can be acknowledged.
2. **Durable ACK:** a successful acknowledgement means the ACK record was committed to the journal and the event is no longer pending.
3. **Idempotent ACK behavior:** acknowledging an already acknowledged identity is an idempotent success while that identity remains retained; an unknown identity must not be reported as newly acknowledged.
4. **Retention protection:** acknowledged identities remain protected for `EventOutbox::IdempotencyRetentionMs` (currently seven days). They must not be silently evicted to admit new IDs.
5. **Bounded admission:** `EventOutbox::MaxRetainedEventIdentities` bounds retained identities. Reaching the limit must produce backpressure rather than loss of still-protected deduplication state.
6. **Amortized maintenance:** automatic retention compaction is considered after at least `CompactionAckThreshold` (currently 128) ACK/expiry operations and when the journal reaches `CompactionMinJournalBytes` (currently 4 MiB), subject to the retention-expiry maintenance path.
7. **Maintenance failure separation:** once an ACK record is committed, a later opportunistic compaction failure must not retroactively turn that ACK into a failed acknowledgement. The maintenance-health signal reports the compaction problem separately.
8. **Recovery:** reopening the journal must replay committed puts, ACKs, tombstones, and supported legacy records into the correct pending/identity state.
9. **Payload retention:** compaction removes acknowledged/expired payload records from the active journal while preserving the required identity tombstones. This is logical active-file removal, not a guarantee of physical overwrite on SSDs or removal from backups and snapshots.
10. **Concurrency and ownership:** the benchmark owns its Outbox instance and its temporary storage for the entire measurement and recovery sequence. It must not race another benchmark process against the same journal path.

The authoritative behavior is defined by the public headers and implementation, not by benchmark output labels.

## 3. Workload definition

### 3.1 Default and accepted event count

The command-line argument is the number of distinct events in one run.

| Property | Contract |
|---|---:|
| Default count | 20,000 events |
| Minimum | 1 event |
| Maximum | 250,000 events |
| Payload size | 512 bytes per event |
| Payload pattern | Repeated deterministic byte value |
| Event type | `benchmark.durable` |
| Event source | `outbox-ack-benchmark` |
| Schema version | 1 |
| Event identity | Monotonically assigned non-zero IDs within the run |

The count is a workload-size control, not a concurrency setting. The benchmark is intentionally a single-process, sequential append/ack workload. It must not be described as a multi-producer or parallel ACK benchmark.

The argument must be parsed and range-checked before allocating count-sized sample buffers or creating the journal. Invalid input must produce a concise diagnostic and a non-zero exit status. Parsing failures, including non-numeric input and integer overflow, must fail cleanly rather than terminate through an uncaught exception.

### 3.2 Per-event lifecycle

For each event, the benchmark must:

1. Construct a valid `OutboxEvent` with a unique non-zero `EventId`, stable type/source metadata, schema version 1, and a deterministic 512-byte payload.
2. Start a monotonic-clock sample immediately before `EventOutbox::Append`.
3. Append the event through the public API. A failed append is a workload failure; the run must stop and return non-zero.
4. Record append-call latency in nanoseconds only after the operation returns successfully.
5. Start a separate monotonic-clock sample immediately before `EventOutbox::Acknowledge`.
6. Acknowledge the same event ID. A failed ACK is a workload failure; it must not be counted as acknowledged.
7. Record ACK-call latency only after the operation returns successfully.
8. Increment the completed/acknowledged count only after both operations succeed.

The benchmark must never count an attempted operation as a successful operation. It must not continue after an append or ACK failure and then print a normal-looking success result.

### 3.3 Payload and workload stability

The payload size and contents must remain constant across comparable runs. Event metadata must be deterministic except for values that are intentionally time-dependent in the production API. The same build, payload, count, storage device, and host configuration should be used when comparing revisions.

A 512-byte payload is a representative fixed workload, not a universal production event size. Results must not be extrapolated to large payloads, high concurrency, network delivery, or different storage durability settings without separate workloads.

## 4. Timing model and metric semantics

All elapsed-time measurements must use `std::chrono::steady_clock`. Wall-clock timestamps are unsuitable for latency measurement because system-clock adjustments can move backwards or forwards.

### 4.1 Operation latency

- `append_p50_ns`, `append_p95_ns`, and `append_p99_ns` describe the distribution of successful `Append` call durations.
- `ack_p50_ns`, `ack_p95_ns`, and `ack_p99_ns` describe the distribution of successful `Acknowledge` call durations.
- Percentiles are calculated from the complete sample set after sorting it in ascending order.
- The percentile convention must be stable across revisions. If the implementation changes from the current zero-based floor-index convention, the README and output contract must be updated together.
- Empty sample sets must never be indexed. A successful run with a positive count should have exactly `count` append samples and `count` ACK samples.

**Important interpretation:** an ACK-call sample measures the complete public API call. If the ACK call crosses an automatic-maintenance threshold and performs compaction synchronously, that sample can include compaction work. It is therefore not automatically a pure journal-append latency sample. Results must identify this limitation. A future benchmark enhancement may classify ordinary ACK calls separately from maintenance-triggering ACK calls, but must not relabel the existing aggregate as a pure ACK-write measurement.

The benchmark should report p50, p95, p99, and preferably maximum latency for both operations. Tail latency is essential: a good median must not hide a small number of expensive maintenance operations.

### 4.2 Throughput and elapsed time

`throughput_events_s` is the number of successfully acknowledged events divided by the elapsed duration of the complete measured lifecycle.

The reported elapsed interval must state which phases it includes. The aggregate lifecycle should include the append/ACK workload and the explicit final compaction if the benchmark's scenario name says `append_ack_compact`. It must not divide by a phase duration that excludes work while claiming end-to-end scenario throughput.

Recovery is a separately timed phase and must remain separately visible as `recovery_ms`. Do not silently fold recovery into the append/ACK throughput denominator.

### 4.3 Compaction and journal metrics

The benchmark must explicitly request `EventOutbox::CompactRetention(error)` after the per-event workload so that the final journal represents the retention-compacted state.

A failed explicit compaction is a benchmark failure. Print the diagnostic to standard error and return non-zero.

After successful compaction, report at least:

- `journal_bytes`: active journal size after compaction.
- `compactions`: successful compaction count from `MaintenanceMetrics()`, when exposed by the public metrics structure.
- `acknowledgements_since_compaction`: outstanding ACK/expiry maintenance count after compaction.
- `retained_event_identities`: number of retained identities after compaction.
- `pending_events`: pending event count after the workload (expected to be zero).

The explicit final compaction is not the same as automatic compaction. Both must be accounted for when interpreting maintenance counters. A benchmark must not claim that compaction never occurred during the workload merely because it also performs a final explicit compaction.

### 4.4 Recovery metrics and correctness

After the Outbox instance that performed the workload is destroyed, open a new `EventOutbox` over the same journal path. This is a same-process close/reopen recovery check, not a machine reboot or power-loss simulation.

The recovery phase must verify:

- the recovered Outbox opens successfully;
- `Size()` is zero after every event was acknowledged and retention compaction completed;
- no acknowledged event becomes pending again;
- retained identity information remains available according to the Outbox retention contract;
- recovery does not silently lose or duplicate journal state.

Report `recovered_empty=1` only when the recovered pending set is actually empty. A boolean output field is not a substitute for validating the recovered state.

The benchmark does not simulate torn writes, power loss, filesystem corruption, process termination between append and ACK, or a remote peer ACK. Those belong to fault-injection, journal-recovery, distributed-transport, and process-integration tests.

## 5. Process metrics

Use `BenchmarkProcessMetrics.hpp` as the shared source for process-level observations:

| Output | Meaning | Limitation |
|---|---|---|
| `process_cpu_percent` | Process CPU-time delta divided by elapsed wall time, expressed as a percentage | It is process-wide, not Outbox-function CPU attribution |
| `rss_delta_mib` | Non-negative delta between sampled resident-memory values | It is a process sample, not allocation profiling; platform counters may represent peak RSS or current RSS |
| `io_read_delta_mib` | Non-negative process read-transfer delta | OS counters may not reflect cached reads as physical device reads |
| `io_write_delta_mib` | Non-negative process write-transfer delta | OS counters may remain zero or differ by platform and cache behavior |

These are diagnostic context, not substitutes for journal byte counts or storage-device telemetry. The benchmark must not claim that process I/O counters equal physical NAND writes, filesystem flushes, or durable bytes.

All process metrics must be labelled with their units. Negative counter deltas must not underflow unsigned values; clamp or explicitly report unavailable/reset counters according to the shared helper's contract.

## 6. Temporary journal lifecycle and isolation

The benchmark must use a dedicated temporary journal, never a repository file, production journal, user data path, or shared test fixture.

Required lifecycle:

1. Resolve the operating-system temporary directory.
2. Create a benchmark-specific, collision-resistant file name for this invocation.
3. Ensure the benchmark owns the path and does not delete a pre-existing unrelated file.
4. Keep the journal path unchanged between the workload and reopen/recovery phases.
5. Destroy all Outbox instances before attempting final cleanup.
6. Remove the journal and any journal lock/sidecar artifacts created by the storage layer.
7. Treat cleanup failure as a visible diagnostic; do not hide it as proof of successful cleanup.

Concurrent invocations must not share a journal path. A fixed global filename makes parallel runs interfere with one another and must be avoided. Cleanup must use `std::error_code` or an equivalent non-throwing path where appropriate, while preserving the primary benchmark failure.

The benchmark must not place generated journals under the source tree or commit benchmark artifacts.

## 7. Output contract

Output is intended for capture by a human or a benchmark-results collector. Keep it machine-readable and stable:

- one completed result record per run;
- `key=value` fields separated by spaces;
- a stable `scenario` identifier;
- explicit units in field names (`_ns`, `_ms`, `_bytes`, `_mib`, `_s`);
- integer counts for events and operations;
- no localized decimal separators;
- no progress messages mixed into the result line;
- diagnostics and failures on standard error.

The scenario identifier should describe the measured phases, for example:

`scenario=durable_outbox_append_ack_compact_reopen`

Expected result fields include:

```text
scenario=durable_outbox_append_ack_compact_reopen
events=<successfully_acknowledged_events>
throughput_events_s=<events_per_second>
append_p50_ns=<value> append_p95_ns=<value> append_p99_ns=<value>
ack_p50_ns=<value> ack_p95_ns=<value> ack_p99_ns=<value>
recovery_ms=<value>
journal_bytes=<value>
compactions=<value>
acknowledgements_since_compaction=<value>
retained_event_identities=<value>
pending_events=<value>
recovered_empty=<0_or_1>
process_cpu_percent=<value>
rss_delta_mib=<value>
io_read_delta_mib=<value>
io_write_delta_mib=<value>
```

The exact field set must match what the executable actually measures. Never print placeholder values, infer unavailable metrics, or label an unmeasured quantity as measured. If a metric is unavailable on a platform, report that limitation explicitly or omit the field consistently.

## 8. Exit status and failure handling

The process exit code is part of the benchmark contract.

| Exit code | Meaning |
|---:|---|
| 0 | All requested events were appended and acknowledged, explicit compaction succeeded, reopen/recovery succeeded, and the recovered pending set is empty |
| 2 | Invalid event count or invalid command-line input |
| 3 | Event append failed |
| 4 | Event acknowledgement failed |
| 5 | Explicit retention compaction failed |
| 6 | Final workload/recovery invariant failed |
| Other non-zero | Unexpected runtime, filesystem, or initialization failure |

If the implementation uses a different mapping, update this table to match the executable exactly. Do not reuse a success exit code after a partial workload. Error messages should identify the failed phase and, where safe, the event index or ID.

## 9. Build integration

The benchmark is an opt-in CMake executable, not a CTest test and not a production library component.

The EventBus CMake project requires CMake 3.20 or newer and C++20. The benchmark target is registered by:

- Option: `GPLATFORM_EVENTS_BUILD_BENCHMARKS`
- Target: `GPlatformOutboxAckBenchmarks`
- Source: `benchmarks/EventOutboxAckBenchmarks.cpp`
- Shared helper: `benchmarks/BenchmarkProcessMetrics.hpp`
- Link dependency: `GPlatform::Events`

Configure from the repository root:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_BENCHMARKS=ON
```

Build the benchmark target:

```powershell
cmake --build build --config Release --target GPlatformOutboxAckBenchmarks
```

Run with the default count:

```powershell
.\build\Levels\Level_1_Foundation\EventBus\benchmarks\Release\GPlatformOutboxAckBenchmarks.exe
```

Run with an explicit count:

```powershell
.\build\Levels\Level_1_Foundation\EventBus\benchmarks\Release\GPlatformOutboxAckBenchmarks.exe 50000
```

The exact executable output directory is generator- and configuration-dependent. For single-configuration generators, the executable may be emitted without the `Release` directory. Use the path reported by the local build system rather than assuming one layout.

The benchmark is not registered with CTest and must be invoked explicitly. Building it must not execute it. It must not be wired into configure-time actions, normal application startup, or automatic CI execution.

## 10. Validation strategy

The benchmark itself is a measurement program, not the correctness authority for EventOutbox. Validate its surrounding production contracts with the dedicated EventBus tests.

Relevant validation areas include:

- `EventOutboxTests.cpp`: append/duplicate semantics, durable ACK, recovery, expiry, tombstones, compaction, retention windows, legacy journal compatibility, and corrupt persisted-state rejection.
- `EventJournalTests.cpp` and `EventDurabilityTests.cpp`: journal append/replay and durability behavior.
- `EventJournalBenchmarks.cpp`: isolated journal append/recovery behavior, which must not be conflated with Outbox ACK behavior.
- `EventOutboxRetryBenchmarks.cpp`: retry/send/ACK lifecycle, which measures a different workload and must remain a separate result.
- `benchmarks/CMakeLists.txt`: standalone target registration, C++20 requirement, warning policy, sanitizer integration, and platform process-library linkage.
- `BenchmarkProcessMetrics.hpp`: consistent process metric collection and unit conversion.

When validating changes to this benchmark:

1. Configure with benchmarks enabled.
2. Build only `GPlatformOutboxAckBenchmarks`.
3. Run a small count first, then a representative count.
4. Confirm output fields and units are stable and complete.
5. Confirm exit status is zero only for a fully successful run.
6. Confirm the temporary journal and lock artifacts are cleaned up.
7. Run the relevant EventBus correctness tests separately when implementation behavior has changed.
8. Compare multiple Release runs on the same machine and storage device.
9. Preserve the commit SHA and complete environment metadata with collected results.

Do not use a benchmark pass as proof of crash consistency, network reliability, or correctness under concurrent producers. Those require dedicated tests.

## 11. Benchmark protocol and reproducibility

Every published comparison should retain:

- repository commit SHA;
- operating system and version;
- CPU model and core configuration;
- memory capacity;
- storage device/model, filesystem, and mount configuration;
- compiler vendor/version and C++ standard-library implementation;
- CMake version and generator;
- build configuration (Release, Debug, sanitizer configuration);
- exact executable arguments;
- event count and payload size;
- raw output from every repetition;
- whether the run was cold or warm with respect to filesystem cache, where known.

Use the same host, power profile, storage device, filesystem, compiler, build type, and count for before/after comparisons. Run several repetitions and compare distributions. Do not select only the best run.

Never establish production SLOs, compaction thresholds, or capacity guarantees from one developer workstation run. Use target deployment hardware and representative payloads before making operational decisions.

## 12. Security, privacy, and data handling

The workload must use synthetic data only. Do not place credentials, customer payloads, personal data, production event identifiers, or secrets in benchmark records.

The benchmark writes payload bytes to a local journal. It must keep the journal in a controlled temporary directory and remove the active file after the Outbox has been closed. File removal is not a secure-erasure guarantee: storage devices, snapshots, backups, journaling filesystems, and copy-on-write layers may retain prior blocks.

Do not weaken EventJournal locking, checksums, durability, or recovery behavior to improve benchmark numbers. A faster result obtained by changing correctness or durability semantics is not a valid comparison.

## 13. Interpretation boundaries

This benchmark is specifically an **Outbox append + local durable ACK + retention compaction + reopen/recovery** workload.

It does not establish:

- remote delivery latency or remote ACK latency;
- TCP framing, socket, TLS, or mTLS throughput;
- multi-host or WAN behavior;
- retry scheduling throughput or backoff quality;
- consumer transaction atomicity;
- exactly-once external side effects;
- power-loss durability beyond the guarantees tested by EventJournal;
- SSD physical erase or secure deletion;
- concurrent producer/consumer scalability;
- performance for payloads other than the fixed 512-byte workload.

Use the TCP, retry, journal, concurrency, durability, and process-integration tests/benchmarks for those separate questions. Never merge their measurements into one generic EventBus throughput number.

## 14. Change-control requirements

Any change to this benchmark must preserve these invariants:

- measure the public production API rather than a benchmark-only implementation;
- use monotonic time for durations;
- count only successful operations;
- retain append and ACK samples independently;
- keep compaction and recovery phases explicit;
- verify recovered state rather than trusting elapsed time;
- use isolated temporary storage and deterministic cleanup;
- keep output machine-readable and unit-labelled;
- keep benchmark execution opt-in and manually invoked;
- document any changed default, limit, output field, percentile convention, scenario boundary, or exit code in this file and the benchmark matrix.

If the benchmark's implementation and this contract disagree, do not silently reinterpret old results. Correct the implementation or update this document and record the methodology change so results from different contracts are not compared as though they were equivalent.
