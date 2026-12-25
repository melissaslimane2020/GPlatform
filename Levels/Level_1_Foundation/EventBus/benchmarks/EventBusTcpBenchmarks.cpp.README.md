# EventBusTcpBenchmarks.cpp — Engineering Specification

## 1. Purpose and authority

This document defines the intended engineering contract for:

`Levels/Level_1_Foundation/EventBus/benchmarks/EventBusTcpBenchmarks.cpp`

It specifies what the benchmark must do, what its measurements mean, which behaviors it must validate, and what evidence is required for trustworthy results. It is a forward-looking engineering specification, not a claim that every requirement described here is already implemented or that a benchmark run has been performed.

The executable is an opt-in, standalone benchmark of the EventBus TCP transport's framed socket-I/O path. It must measure repeatable request/response round trips between the production `Distributed::TcpTransport` client and a small, benchmark-owned TCP echo peer bound exclusively to the loopback interface.

The benchmark is a measurement instrument. It is not:
- a correctness-test replacement for the TCP transport or distributed EventBus tests;
- a production TCP server or inbound EventBus service;
- a benchmark of WAN, Internet, cloud, or multi-host network performance;
- a benchmark of the complete distributed EventBus protocol, durable Outbox, peer authentication, frame encryption, or TLS;
- an alternative implementation of `TcpTransport` or its framing contract.

A result is valid only when the workload completed as specified, the peer and client agree on the number and contents of frames, the measurement boundaries are explicit, and failures are visible in both process status and output.

## 2. Ownership and architectural boundaries

| Concern | Owner |
|---|---|
| Architectural level | Level 1 — Foundation |
| Owning system | EventBus |
| Benchmark source | `benchmarks/EventBusTcpBenchmarks.cpp` |
| This specification | `benchmarks/EventBusTcpBenchmarks.cpp.README.md` |
| Benchmark registration | `benchmarks/CMakeLists.txt` |
| Module build contract | `EventBus/CMakeLists.txt` |
| Production transport API | `GPlatform::Events::Distributed::TcpTransport` |
| Production transport implementation | `src/Distributed/TcpTransport.cpp` |
| Process telemetry helper | `benchmarks/BenchmarkProcessMetrics.hpp` |
| Executable target | `GPlatformEventBusTcpBenchmarks` |

The benchmark must consume the production transport through its public header and the exported `GPlatform::Events` target. It must not compile `TcpTransport.cpp` directly, include private implementation headers, duplicate the production transport, or change production EventBus behavior to make a scenario easier to measure.

The benchmark owns only:
- deterministic workload parameters and payload generation;
- the lifecycle of its loopback-only echo peer;
- client/peer coordination and frame echo behavior;
- timing boundaries and latency sample collection;
- validation of echoed data and completed operations;
- benchmark output, process exit status, and benchmark-local diagnostics.

The EventBus library remains the sole owner of connection establishment, transport framing, socket configuration, send/receive serialization, cancellation, deadlines, connection retirement, and transport shutdown semantics.

The echo peer is deliberately a test fixture. It must not be presented as a production server implementation or as evidence that `TcpTransport` accepts inbound connections. The production transport is an outbound-only TCP client. A production inbound deployment requires a separately owned ingress service and the security boundary described in `DISTRIBUTED_TRANSPORT.md`.

## 3. What is measured

Each scenario measures one client request/response round trip:

1. The benchmark client submits one payload through `TcpTransport::Send`.
2. The transport sends the production wire framing: a four-byte big-endian payload length followed by the payload bytes.
3. The loopback echo peer reads the complete frame, validates its declared size, and reads the complete payload.
4. The peer returns the same four-byte header and the same payload bytes.
5. The client calls `TcpTransport::Receive` and validates that the received payload is byte-for-byte identical to the submitted payload.
6. The operation is counted as completed only after both transport calls and payload comparison succeed.

The primary latency is the elapsed wall-clock duration around the complete client-side Send + Receive + payload-validation operation, measured with `std::chrono::steady_clock`. It is a client-observed loopback round-trip latency. It is not one-way latency, pure kernel latency, server processing latency, or an end-to-end application event-delivery latency.

The primary throughput is completed round trips per second over the explicitly defined scenario interval. It must not use attempted sends, bytes queued by the operating system, or partially completed exchanges as completed operations.

### 3.1 Scenario matrix

The default workload contains three independent payload-size scenarios:

| Scenario | Payload size | Default frame count |
|---|---:|---:|
| Small | 64 bytes | 10,000 |
| Medium | 1,024 bytes (1 KiB) | 10,000 |
| Large | 16,384 bytes (16 KiB) | 10,000 |

Each scenario must be reported separately. A combined average must never conceal a regression in one payload class.

The count argument controls the number of round trips in each payload-size scenario, not the total across all three scenarios. The supported range is 1 through 1,000,000 inclusive. The default is 10,000 when no argument is supplied.

The payload must be deterministic and reproducible. If a constant byte pattern is used, the report must state that fact. Correctness validation must compare the entire response with the entire request, not merely compare lengths or selected bytes.

### 3.2 What the workload intentionally excludes

Unless a separately named scenario is added, this benchmark does not measure:
- remote DNS or multi-address failover behavior;
- WAN latency, routing, packet loss, congestion, or bandwidth limits;
- multiple simultaneous client connections or multi-peer fan-out;
- TLS handshakes, TLS record processing, or mutual TLS;
- OpenSSL EventBus frame protection, proof verification, replay checks, or topic authorization;
- distributed protocol encoding, acknowledgements, sequence tracking, or EventBus Node dispatch;
- Outbox persistence, retries, journal recovery, or durable delivery;
- application subscriber execution or event-handler latency.

Do not infer any of those capabilities from a successful loopback result.

## 4. Connection and peer lifecycle

The benchmark must use an ephemeral loopback port selected by the operating system. The peer must bind to `INADDR_LOOPBACK` / `127.0.0.1`, never to a wildcard or public interface. It must obtain the selected port with `getsockname`, begin listening before the client attempts to connect, and accept the expected client connection.

The peer must implement the framing contract correctly:
- read exactly four header bytes, handling partial reads;
- decode the length as an unsigned big-endian 32-bit integer;
- reject zero-length, unexpected-length, or over-limit frames before allocating payload storage;
- read exactly the declared payload length, handling partial reads;
- echo the original header and payload completely, handling partial writes;
- stop on EOF, socket error, malformed frame, cancellation, or an explicit scenario completion condition;
- close the accepted socket and listener on every exit path.

The configured maximum frame size must be consistent with the transport configuration and peer validation. The benchmark must not allocate based on an unchecked peer-supplied length. The peer's allocation must remain bounded by the configured maximum and the scenario's expected payload size.

All socket resources must have clear ownership. Listener and accepted sockets must be closed exactly once. A failed bind, listen, address query, accept, read, or write must be surfaced as a scenario failure. Return values from socket configuration calls must be checked whenever failure would invalidate the stated benchmark setup; ignored failures must not silently turn a configured scenario into a different one.

The client must close the transport before joining a peer that may be blocked in a read. The peer must have a bounded termination path so a client-side failure cannot leave the benchmark waiting indefinitely. Use bounded waits, cancellation, or shutdown signaling where appropriate. Thread creation and peer execution failures must not escape a worker thread and terminate the process without a useful diagnostic.

The peer must not be allowed to wait forever for frames that the client will never send after an earlier failure. The benchmark must define how the peer learns that the client has stopped, and must join every owned thread before returning from the scenario.

## 5. Cross-platform requirements

The benchmark is expected to build on the platforms supported by the EventBus module.

### Windows
- Initialize Winsock before creating any socket.
- Call `WSACleanup` after all benchmark sockets and peer threads have been shut down.
- Use the correct Winsock socket type and invalid-socket sentinel.
- Respect the integer size limits of `recv` and `send`; split larger transfers into representable chunks.
- Use the platform-correct `setsockopt`, `getsockname`, and address-length types.
- Keep Windows socket headers and include ordering compatible with the module's `NOMINMAX` policy.
- Link the required Winsock and process-telemetry libraries through the owning CMake targets.

### POSIX
- Use the appropriate POSIX socket and address-length types.
- Handle partial reads and writes, interruption, peer closure, and socket errors.
- Prevent process termination from an unexpected broken-pipe signal where the platform provides an appropriate per-send mechanism.
- Close descriptors through a single, well-defined ownership path.

Platform-specific code must remain isolated and must not change the benchmark's measurement semantics. A platform-specific unsupported feature must be reported as unsupported, not silently replaced with a different measurement.

## 6. Timing, samples, and statistical correctness

Use a monotonic clock for elapsed-time measurements. Wall-clock time must not be used for latency or throughput calculations.

For every payload scenario, record one latency sample for every successfully completed round trip. A failed operation must not be inserted as a zero-latency sample or silently omitted while the scenario is still reported as successful.

Sort a copy of the completed latency samples for percentile calculation. The percentile convention must be documented and stable across revisions. Prefer a recognized nearest-rank or explicitly documented interpolation method; do not change the convention without recording the change because percentile values from different methods are not directly comparable.

At minimum, report:
- completed round trips;
- requested round trips;
- elapsed measurement duration;
- completed round trips per second;
- p50, p95, and p99 round-trip latency;
- maximum observed round-trip latency;
- payload size and effective frame limit;
- client/peer completion and validation status.

The report must identify the unit of every measurement. Nanoseconds are appropriate for latency samples; seconds are appropriate for elapsed duration. Throughput must be a numeric rate, not a count mislabeled as a rate.

If no successful latency samples exist, percentile and maximum values are unavailable, not zero. If the elapsed interval is zero or invalid, throughput is unavailable, not a fabricated zero-rate success. Output must distinguish a real measured zero from a metric that could not be measured.

### 6.1 Measurement boundaries

The benchmark must state whether setup and teardown are included in each metric:
- Per-round-trip latency begins immediately before the client Send operation and ends after Receive and response validation.
- Scenario throughput uses one clearly documented interval covering the intended repeated round trips. Listener creation, bind/listen, peer thread startup, client construction, and cleanup should be outside that interval unless the scenario is explicitly named as an end-to-end setup benchmark.
- Process-level telemetry snapshots must be taken at consistent boundaries and interpreted as process-wide measurements, not as isolated transport-thread measurements.

Do not subtract unrelated setup time from per-operation samples after the fact. Do not mix setup-inclusive elapsed time with setup-exclusive operation counts.

### 6.2 Warm-up and repeatability

A production-quality benchmark should support a warm-up phase separate from recorded samples, or explicitly state that it has none. Warm-up operations must be validated but excluded from measured sample counts and throughput.

The executable should permit repeated runs with identical parameters. When comparing revisions, retain the exact command line, commit SHA, build type, compiler and version, operating system, CPU model, power profile, and host load conditions.

One run is not a performance conclusion. Compare repeated-run distributions and report variance or spread where practical. Do not claim a performance improvement from a single noisy observation.

## 7. Process resource telemetry

The benchmark may use `BenchmarkProcessMetrics.hpp` to capture process-level resource snapshots before and after each scenario. The helper currently exposes CPU time, resident-memory information, and process I/O counters through platform-specific APIs.

Resource output must preserve the meaning and limitations of each operating-system counter:

- **Process CPU:** distinguish CPU time from wall-clock time. If a CPU percentage is derived, document the formula and the interval. Values may exceed 100% when multiple cores are used.
- **RSS / working set:** report whether the value is a current sample, peak value, or delta. Do not describe a process-level sample as per-operation allocation or transport-only memory.
- **Read/write I/O:** label the exact counter source and semantics. Process I/O transfer counters are not necessarily physical storage traffic and may remain unchanged when data is served from cache.
- **Unavailable values:** failed or unsupported telemetry queries must be represented as unavailable, with a validity indicator or explicit status. A default-initialized zero must not be presented as a successfully measured zero.
- **Delta semantics:** counter decreases, resets, wraparound, and unsupported sources must be handled explicitly. Do not silently turn every invalid or negative delta into evidence of zero resource use.

Process telemetry includes the benchmark process and its peer thread. It cannot attribute CPU, memory, or I/O to the client transport alone. The output and documentation must say so.

Telemetry collection must not add per-frame logging, filesystem activity, synchronization, or expensive work inside the timed request/response loop. Capture snapshots at scenario boundaries.

## 8. Output contract

Emit one machine-readable, parseable record per payload scenario. A stable key-value format is acceptable if:
- each record starts with a stable scenario identifier;
- keys are unique within a record;
- values do not contain unescaped whitespace or delimiters;
- units are part of the key or are documented unambiguously;
- output is flushed or completed before process exit;
- diagnostics go to standard error and do not corrupt the result record.

The output should include enough configuration to reproduce the scenario: frame count, payload bytes, maximum frame bytes, loopback endpoint type, and benchmark version or schema identifier where one is introduced.

A record must distinguish:
- requested frames from completed frames;
- client transport success from peer success;
- payload validation success from mere socket transfer;
- measured values from unavailable values;
- expected scenario conditions from unexpected failures.

Do not print a success-shaped record for an incomplete scenario. A failed scenario must produce a clear diagnostic and a non-zero process exit status.

## 9. Argument validation and process exit behavior

The command-line parser must reject:
- zero frames;
- values above 1,000,000;
- negative values;
- empty strings or non-numeric suffixes;
- overflow and values that cannot be represented by `std::size_t`;
- extra arguments unless the CLI contract explicitly accepts them.

Parsing must verify the entire input token rather than relying only on a conversion routine's numeric prefix. Invalid input must be rejected before starting Winsock, creating sockets, or launching threads.

The executable's exit contract must remain deterministic:
- `0`: every requested payload scenario completed and validated successfully;
- `2`: invalid command-line input;
- `3`: platform socket runtime initialization failed, where applicable;
- `4`: a benchmark scenario failed after valid initialization.

If additional error codes are introduced, document them and preserve the distinction between invalid input, environment/setup failure, and measured workload failure. Every error path must release initialized platform and socket resources.

## 10. Failure handling and diagnostics

Failures are benchmark results, not events to hide. The executable must fail visibly on:
- listener creation, bind, listen, or address-query failure;
- peer accept failure;
- client connection failure;
- partial or failed send/receive that cannot be completed;
- malformed or unexpected frame length;
- echoed payload mismatch;
- peer-side failure or premature disconnect;
- timeout or deadline expiry;
- incomplete requested frame count;
- invalid measurement state or missing required samples;
- worker-thread or resource-cleanup failure.

Diagnostics should identify the scenario, operation, and relevant socket error category without dumping payload contents, secrets, or unrelated process data. The benchmark must preserve the first meaningful failure while still performing cleanup. A later cleanup error may be reported additionally but must not overwrite the original cause.

No failure may be converted into a latency of zero, a successful frame count, or a successful process exit.

## 11. Safety, resource bounds, and concurrency

The benchmark must be safe under its maximum accepted input:
- bound frame sizes before allocation;
- bound the number of latency samples by the validated frame count;
- avoid unbounded queues and unbounded peer state;
- use checked arithmetic for byte counts and rate calculations;
- avoid data races on shared status, counters, and result buffers;
- ensure each shared value has a clear synchronization strategy;
- avoid reading or writing a socket after its lifetime has ended;
- join all threads before destroying objects they access;
- close the transport and sockets on every exit path.

The benchmark's current workload is intentionally single-client and sequential. It must not claim concurrent-client scalability. If concurrency is added later, it must be a separately named scenario with explicit connection counts, worker ownership, synchronization rules, per-client accounting, and aggregate versus per-client latency definitions. Existing single-client results must remain comparable and clearly labeled.

## 12. Build integration and invocation

The benchmark is registered by `benchmarks/CMakeLists.txt` as:

`GPlatformEventBusTcpBenchmarks`

It is opt-in through the owning module option `GPLATFORM_EVENTS_BUILD_BENCHMARKS`, which defaults to `OFF`. The benchmark is not a production library component and must not become an unconditional build dependency.

From the repository root, configure and build it with:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_BENCHMARKS=ON
cmake --build build --config Release --target GPlatformEventBusTcpBenchmarks
```

Run the executable explicitly:

```powershell
.\build\Levels\Level_1_Foundation\EventBus\benchmarks\Release\GPlatformEventBusTcpBenchmarks.exe
.\build\Levels\Level_1_Foundation\EventBus\benchmarks\Release\GPlatformEventBusTcpBenchmarks.exe 10000
```

On single-configuration generators or POSIX systems, the executable path may omit the configuration directory and use the platform's normal executable suffix. The actual generated path is determined by the selected CMake generator and build configuration.

The executable is not a CTest test and must not run automatically during configure, build, ordinary test execution, or CI workflow execution. It is an explicitly invoked performance tool. Benchmark runs should use a Release configuration for comparisons unless a different configuration is deliberately being studied and labeled.

The target links `GPlatform::Events`, requires C++20, and inherits the EventBus module's platform dependencies. On Windows, the benchmark build also requires the process telemetry library used by the shared benchmark helper. Keep all such linkage in CMake; do not add ad hoc linker assumptions to source documentation.

## 13. Relationship to correctness tests and neighboring benchmarks

The benchmark complements, but does not replace:
- `tests/DistributedTcpTransportTests.cpp`, which exercises transport correctness, cancellation/deadline behavior, and lifecycle behavior;
- distributed process integration and reliability tests, which validate higher-level distributed behavior;
- security-provider tests, which validate authentication, authorization, encryption, and replay-related contracts;
- the other benchmark executables, which measure in-process dispatch, EventHistory, EventJournal, Outbox acknowledgement, and Outbox retry paths.

Keep workload ownership separate. A TCP loopback result must not be merged with in-process EventBus dispatch throughput, durable journal throughput, or Outbox delivery throughput. Those workloads have different operations, durability boundaries, and cost centers.

When the production transport contract changes, review this benchmark and its documentation together. A change to framing, timeout behavior, connection reuse, cancellation, or socket lifecycle may change what the benchmark measures even if its source still compiles.

## 14. Acceptance criteria

The benchmark is acceptable only when all of the following are true:

1. It uses the production public `TcpTransport` API through the owning EventBus target.
2. The peer binds only to loopback and uses an ephemeral port.
3. The peer reads and writes complete length-prefixed frames, including partial socket operations.
4. The peer rejects malformed, zero-length, unexpected, and oversized frames before unsafe allocation.
5. Every completed round trip validates the full echoed payload.
6. Requested, attempted, completed, and failed operations are not conflated.
7. Latency uses a monotonic clock and a documented percentile convention.
8. Throughput uses completed round trips and a documented measurement interval.
9. Setup and teardown are excluded from operation timing unless explicitly identified otherwise.
10. Failure, timeout, peer disconnect, and payload mismatch produce a non-zero exit status.
11. No peer thread, socket, or platform runtime is leaked on success or failure.
12. The maximum accepted frame count and all allocations remain bounded.
13. Process telemetry states its source, scope, units, and availability.
14. Missing telemetry is not presented as a measured zero.
15. Output is stable, parseable, and contains enough context to interpret each scenario.
16. The executable remains opt-in and is not registered as an automatic CTest test.
17. Documentation does not claim WAN, multi-host, TLS, encryption, authentication, or complete distributed EventBus coverage.
18. Results are reproducible from a recorded command line, build configuration, host environment, and commit SHA.

## 15. Change-control rules

Any change to the benchmark must preserve the separation between measurement and production behavior. Review the source, this specification, and benchmark CMake registration together whenever changing:
- payload sizes, frame counts, or command-line limits;
- framing, echo behavior, or socket setup;
- latency boundaries, percentile calculation, or throughput formula;
- warm-up, repetition, or sample collection;
- process telemetry fields or platform-specific metric sources;
- output keys, units, or exit codes;
- thread lifecycle, timeout, cancellation, or cleanup behavior;
- target linkage or opt-in build behavior.

If a new metric or scenario is added, document its exact operation, measurement boundary, unit, validity conditions, resource bounds, and limitations before treating its output as comparable with existing results.

This document is the intended contract for the benchmark. It must be updated when that contract changes, and it must never be used as evidence that a benchmark was built, executed, or passed unless a corresponding run was actually performed and its environment and output were retained.
