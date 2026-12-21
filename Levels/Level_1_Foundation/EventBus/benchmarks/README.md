# EventBus product workload benchmarks

These are opt-in, standalone performance executables. They exercise separate product paths; do not combine their numbers into one EventBus throughput figure.

## Build

Configure the EventBus with:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_BENCHMARKS=ON
cmake --build build --config Release --target GPlatformEventBusBenchmarks GPlatformEventBusTcpBenchmarks GPlatformEventJournalBenchmarks GPlatformOutboxAckBenchmarks GPlatformOutboxRetryBenchmarks
```

The benchmarks are not registered as CTest tests and do not run as part of configuration or build. Run each executable explicitly.

## Workload matrix

| Executable | Path represented | Scenarios and output |
|---|---|---|
| `GPlatformEventBusBenchmarks [count]` | In-process dispatch | Sync/Async, 1/4 producers, 1/4 consumers, 64 B/1 KiB/16 KiB payloads, steady/burst traffic, first-attempt retry, bounded queue with a slow consumer; p50/p95/p99/max, throughput, rejected admissions, process CPU, RSS delta and process I/O deltas. Count is 1..65,536. |
| `GPlatformEventBusTcpBenchmarks [count]` | Distributed transport framing and socket I/O | Real `TcpTransport` client against a local framed echo peer; 64 B/1 KiB/16 KiB payloads; round-trip throughput, p50/p95/p99/max, process CPU, RSS and I/O deltas. Count is 1..1,000,000. This isolates the transport implementation on loopback; it is not a WAN or multi-host benchmark. |
| `GPlatformEventJournalBenchmarks [count]` | Durable journal | 512-byte durable appends, process reopen/recovery, full replay and journal bytes; append p50/p95/p99, separate recovery/replay durations and process CPU/RSS/I/O deltas. Count is 1..250,000. |
| `GPlatformOutboxAckBenchmarks [count]` | Durable Outbox | 512-byte append and ACK operations, explicit retention compaction, append and ACK p50/p95/p99, throughput, compaction count, journal bytes, restart recovery and process CPU/RSS/I/O deltas. Count is 1..250,000. |
| `GPlatformOutboxRetryBenchmarks [count]` | Durable retry lifecycle | Persisted events whose first send fails, followed by a retry and durable ACK; reports attempts, send failures, delivery p50/p95/p99, throughput, storage/transport health and process CPU/RSS/I/O deltas. Count is 1..10,000. |

`GPlatformEventHistoryBenchmarks` remains a separate bounded in-memory history append/query benchmark.

## Interpretation

- Run Release builds on the same host, power profile, storage device and compiler when comparing revisions.
- Keep the exact command line, build type, compiler, OS, CPU model, storage medium and commit SHA with every result.
- Repeat each scenario several times and compare distributions, not a single run.
- Loopback TCP measures framing, socket calls and local scheduling. Production network latency, loss, congestion, TLS/mTLS and remote peer load require a separately provisioned multi-host run.
- Process I/O counters are OS-reported physical/process transfer counters and can remain zero when writes are satisfied by cache. RSS is a process-level sample, not an allocation attribution.
- Benchmarks intentionally do not run automatically and are not GitHub Actions workflows.
