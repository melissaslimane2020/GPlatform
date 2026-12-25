# Benchmark CMake Contract and Engineering Guide

## 1. Purpose

This document defines the intended engineering contract for:

`Levels/Level_1_Foundation/EventBus/benchmarks/CMakeLists.txt`

The file is the CMake registration boundary for EventBus performance executables. Its job is deliberately narrow: declare one executable for each benchmark workload, connect each executable to the real EventBus product target, apply the repository's local compiler and sanitizer policy, and add only the platform-specific system library required by the benchmark implementations.

It is not an application entry point, a benchmark runner, a test suite, a performance-results database, or a second implementation of EventBus. It must remain a small, declarative build file. Workload behavior belongs in the corresponding C++ source files; the workload matrix and operating guidance belong in `benchmarks/README.md`.

This document describes the contract the file must preserve. It does not claim that a CMake declaration alone proves a benchmark is correct or that a benchmark result is representative of production.

## 2. Ownership and architectural placement

- **Architecture level:** Level 1, Foundation.
- **Owning system:** EventBus.
- **Owning build module:** `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`.
- **Benchmark registration file:** this directory's `CMakeLists.txt`.
- **Workload implementations:** the six benchmark translation units in this directory.
- **Shared process-metric support:** `BenchmarkProcessMetrics.hpp`.
- **Workload usage guide:** `benchmarks/README.md`.

The EventBus module owns the option `GPLATFORM_EVENTS_BUILD_BENCHMARKS` and adds this directory only when that option is enabled. The option is an opt-in analysis profile and defaults to `OFF`. The benchmark directory must not create a competing top-level option or silently turn benchmarks on.

The benchmark executables consume the public EventBus target through `GPlatform::Events`. They must not compile private EventBus implementation sources directly, reach into unrelated level internals, or create a duplicate EventBus library. This keeps measurements attached to the same product library consumed by real clients.

Level 1 owns the EventBus implementation and its benchmark build integration. Higher-level editors, runtimes, tools, and applications may use the product target, but they do not own or redefine these benchmark targets.

## 3. Responsibilities of this CMake file

The file is responsible for:

1. Defining a small local helper for consistent benchmark executable setup.
2. Creating exactly one executable per registered benchmark workload.
3. Linking every benchmark privately to `GPlatform::Events`.
4. Requiring C++20 for the benchmark translation units.
5. Applying the repository's warning policy to each benchmark target.
6. Applying the EventBus sanitizer profile through the helper defined by the owning EventBus CMake module.
7. Linking the Windows Process Status API library to the benchmark executables that call its APIs.
8. Keeping all benchmark targets out of the normal product library and out of the default build unless the opt-in option is enabled by the parent module.

The file must not:

- add benchmark source files to `GPlatformLevel1EventBus`;
- change the public EventBus API or product dependencies;
- discover benchmark-only packages during ordinary EventBus configuration;
- create test registrations or call `add_test()`;
- run benchmark executables during configure or build;
- download tools, fetch source code, or perform network operations;
- write generated results into the source tree;
- introduce machine-specific absolute paths;
- change global compiler flags or global sanitizer settings;
- infer performance claims from successful compilation.

## 4. Target inventory and source ownership

The registration contract consists of these six executable targets:

| CMake target | Source file | Workload boundary |
|---|---|---|
| `GPlatformEventBusBenchmarks` | `EventBusBenchmarks.cpp` | In-process EventBus publication and delivery paths, including synchronous/asynchronous behavior, producer/consumer variation, payload sizes, steady/burst traffic, retry behavior, and bounded-queue backpressure. |
| `GPlatformOutboxAckBenchmarks` | `EventOutboxAckBenchmarks.cpp` | Durable Outbox append, acknowledgement, retention compaction, and reopen/recovery behavior. |
| `GPlatformEventHistoryBenchmarks` | `EventHistoryBenchmarks.cpp` | Bounded in-memory EventHistory append and filtered-query behavior. |
| `GPlatformEventBusTcpBenchmarks` | `EventBusTcpBenchmarks.cpp` | Distributed TCP transport framing and socket round trips against a local loopback echo peer. |
| `GPlatformEventJournalBenchmarks` | `EventJournalBenchmarks.cpp` | Durable journal append, close/reopen recovery, and record replay. |
| `GPlatformOutboxRetryBenchmarks` | `EventOutboxRetryBenchmarks.cpp` | Persisted Outbox events, an intentional first-send failure, retry, and durable acknowledgement. |

Each target must have one clear source owner. A source file must not be compiled into multiple benchmark targets unless a deliberate, documented shared implementation is introduced. Shared helpers should remain narrowly scoped and must not become an alternate production implementation.

Target names are stable build interfaces. Scripts, local engineering instructions, and benchmark users may address them by name. Renaming or removing a target therefore requires updating the workload documentation and every in-repository consumer in the same change.

The six targets measure distinct paths. Their results must not be merged into one undifferentiated “EventBus throughput” number. In particular, in-process dispatch, bounded in-memory history, durable file I/O, retry lifecycle, and loopback TCP have different bottlenecks and different external validity.

## 5. Shared target configuration

The local helper must apply the same baseline to every benchmark executable:

### 5.1 Executable creation

Use `add_executable()` with the target's dedicated source file. The benchmark must be a standalone executable with a normal process exit code. A failed workload or failed correctness assertion must produce a non-zero exit status from its own `main()`.

The CMake layer registers the executable; it does not execute it.

### 5.2 Product linkage

Every benchmark links privately to `GPlatform::Events`.

Private linkage is intentional: EventBus is an implementation dependency of the benchmark executable, not a dependency that should leak through a benchmark target's public interface. The public alias also ensures the benchmark exercises the exported product-facing target contract rather than relying on a private concrete target name.

Do not link the benchmark directly to the EventBus source directory, duplicate the static library, or manually reproduce the production library's transitive dependencies. The owning EventBus target is responsible for its own public link requirements.

### 5.3 Language level

Every benchmark requires `cxx_std_20`. The requirement belongs on each benchmark target and must not be implemented by changing the repository-wide C++ standard from this subdirectory.

### 5.4 Warnings

Use the same warning baseline as the EventBus module:

- MSVC: `/W4 /permissive- /Zc:__cplusplus`
- Other supported compilers: `-Wall -Wextra -Wpedantic`

Warning options are target-local. Do not use directory-wide or global flags that unexpectedly alter unrelated Level 1 or repository targets.

### 5.5 Sanitizer integration

Call `gplatform_events_apply_sanitizer(<target>)` for each executable. This helper is defined by the parent EventBus CMake module and is the single owner of the EventBus sanitizer policy.

Do not add a second sanitizer option or independently guess compiler flags in this directory. The parent module validates the selected profile and handles compiler/platform compatibility. A sanitizer-enabled executable must receive the compile and link instrumentation required by that profile.

Sanitizer availability is compiler- and platform-dependent. A configured sanitizer profile is not evidence that the benchmark was executed successfully under that sanitizer.

## 6. Windows system-library boundary

The Windows benchmark implementations that sample process metrics use Process Status API functions, including process memory and I/O counters. Their targets must link to `psapi` when `WIN32` is true.

The Windows-only linkage must be guarded by a platform condition and applied only to the targets that actually require those APIs:

- `GPlatformEventBusBenchmarks`
- `GPlatformEventBusTcpBenchmarks`
- `GPlatformEventJournalBenchmarks`
- `GPlatformOutboxAckBenchmarks`
- `GPlatformOutboxRetryBenchmarks`

`GPlatformEventHistoryBenchmarks` does not use the Windows process-metric API and must not acquire an unnecessary `psapi` dependency.

Do not add `psapi` to the EventBus production library merely because benchmark programs need it. Do not add Windows system libraries to non-Windows builds. If a future benchmark begins using a platform API, update only that target's platform dependency and document the reason.

The TCP benchmark also uses the platform socket layer. The production EventBus target owns the relevant public platform link dependency for its transport implementation; benchmark CMake must not duplicate or replace that ownership without evidence that the benchmark itself introduces an additional direct dependency.

## 7. Opt-in configuration and build isolation

The parent EventBus module controls whether this directory is added:

```cmake
option(GPLATFORM_EVENTS_BUILD_BENCHMARKS
    "Build EventBus performance benchmarks"
    OFF)

if(GPLATFORM_EVENTS_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
```

The required behavior is:

- With `GPLATFORM_EVENTS_BUILD_BENCHMARKS=OFF`, none of the six benchmark targets is created.
- With the option enabled, all six declared targets are available for explicit building.
- Enabling benchmarks does not implicitly enable EventBus unit tests, stress tests, fuzzers, or examples.
- Disabling benchmarks does not remove or alter the production EventBus library.
- Benchmark-only platform libraries remain attached to benchmark executables, not the production library.
- A normal configure must not execute benchmark workloads or create benchmark result files.

A suitable isolated configuration is:

```powershell
cmake -S . -B build/events-benchmarks -DGPLATFORM_EVENTS_BUILD_BENCHMARKS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=OFF
```

Build all benchmark targets explicitly:

```powershell
cmake --build build/events-benchmarks --config Release --target GPlatformEventBusBenchmarks GPlatformOutboxAckBenchmarks GPlatformEventHistoryBenchmarks GPlatformEventBusTcpBenchmarks GPlatformEventJournalBenchmarks GPlatformOutboxRetryBenchmarks
```

For a single-configuration generator, select the build type at configure time, for example with `-DCMAKE_BUILD_TYPE=Release`. For a multi-configuration generator, select it at build time with `--config Release`.

The option's default and the test-option default are owned by the parent EventBus module. Explicitly disabling tests in a benchmark-only build avoids accidentally inheriting a repository-wide test setting.

## 8. Execution and workload arguments

CMake configuration and compilation only produce the executables. Each executable is run explicitly by the engineer after the build.

The optional positional `count` argument is workload-specific. The current documented input bounds are:

| Executable | Accepted count range | Default when omitted |
|---|---:|---:|
| `GPlatformEventBusBenchmarks` | 1–65,536 | 10,000 |
| `GPlatformEventBusTcpBenchmarks` | 1–1,000,000 | 10,000 |
| `GPlatformEventJournalBenchmarks` | 1–250,000 | 20,000 |
| `GPlatformOutboxAckBenchmarks` | 1–250,000 | 20,000 |
| `GPlatformOutboxRetryBenchmarks` | 1–10,000 | 1,000 |
| `GPlatformEventHistoryBenchmarks` | 1–5,000,000 | 100,000 |

These are workload contracts, not CMake cache variables. CMake must not attempt to validate runtime command-line arguments.

A benchmark should distinguish invalid input, workload failure, and successful completion through stable non-zero/zero exit statuses. Any change to argument bounds or defaults must be reflected in `benchmarks/README.md` and this document.

## 9. Measurement semantics and interpretation

The CMake file must not imply that all executables measure the same metric. Their outputs are workload-specific:

- **EventBus dispatch:** latency distributions, throughput, accepted/rejected publication, and process-level resource deltas across the selected scenarios.
- **TCP transport:** loopback round-trip throughput and latency for selected payload sizes. It measures local framing/socket behavior and scheduling, not WAN performance, multi-host congestion, or production network security.
- **EventHistory:** bounded in-memory append and query behavior, including retained-record and query-match checks.
- **EventJournal:** durable append latency, reopen/recovery, replay duration, and journal size.
- **Outbox ACK:** append and acknowledgement latency, explicit compaction, journal size, and reopen state.
- **Outbox retry:** retry attempts, intentional send failures, successful sends/ACKs, remaining records, and delivery latency.

Where process metrics are reported, they must be interpreted as operating-system process counters, not precise allocation attribution or a complete profile of the machine. RSS is a process-level memory sample. I/O transfer counters can remain zero when the operating system satisfies operations from cache or when a platform does not expose equivalent counters. CPU percentages and elapsed times are affected by scheduling, power state, background load, compiler, and build configuration.

For comparisons between revisions:

1. Use Release builds for performance comparisons unless the experiment explicitly studies another build type.
2. Keep host hardware, OS, compiler, build flags, storage device, and power profile as consistent as possible.
3. Record the exact executable, arguments, commit SHA, environment, and raw output.
4. Repeat runs and compare distributions; do not draw conclusions from a single sample.
5. Separate warm-up effects from measured iterations when the workload requires it.
6. Do not compare numbers from different workload categories as if they were interchangeable.
7. Do not present loopback TCP measurements as production network capacity.
8. Preserve correctness checks: a fast result is invalid if delivery, replay, acknowledgement, or retained-state invariants fail.

Benchmarks are diagnostic instruments. They are not service-level objectives, production guarantees, or substitutes for representative end-to-end load tests.

## 10. CTest and test-suite separation

These executables are performance tools, not unit or integration tests. They must not be registered with `add_test()` by this file and must not become part of ordinary CTest execution.

The EventBus parent module enables the tests subdirectory under its own test/stress/fuzzer options. The benchmark option is separate. Keep that separation:

- correctness tests prove behavioral contracts under controlled assertions;
- stress and concurrency tests explore scheduling and race-sensitive behavior;
- fuzzers explore parser robustness;
- benchmarks measure selected performance characteristics.

A benchmark may return failure when its own workload invariants fail, but that does not turn it into a CTest test. If automated performance regression infrastructure is introduced in the future, it must be an explicit, separately designed integration with controlled machines, baselines, noise handling, and opt-in execution. Do not silently add performance runs to configure, build, or the default test suite.

## 11. Source-tree hygiene and reproducibility

The benchmark build must be out-of-source. Generated executables, object files, CMake metadata, temporary journals, and result captures belong under the build tree or the operating system's temporary directory.

Benchmark implementations that create temporary durable stores must use collision-resistant paths when concurrent invocations are possible, close resources before cleanup, and report cleanup failures when they affect correctness. A fixed shared temporary filename can cause concurrent runs to interfere; avoid introducing such a path in new workloads.

Do not commit machine-specific benchmark output as if it were a portable baseline. If a benchmark result is retained for historical comparison, include the commit, compiler, platform, hardware, build configuration, arguments, and repeat count, and store it in an explicitly designated results location rather than beside the CMake registration file.

## 12. Change procedure

When changing this file:

1. Confirm that the new workload belongs to EventBus and has a clearly bounded measurement purpose.
2. Identify the owning source file and any shared helper required.
3. Add one executable target with a stable name.
4. Link it to `GPlatform::Events` privately.
5. Apply the C++20 requirement, warning policy, and parent sanitizer helper.
6. Add only proven platform-specific dependencies, guarded by platform checks.
7. Keep the benchmark opt-in through the parent module.
8. Do not add automatic execution or CTest registration.
9. Update `benchmarks/README.md` with workload, arguments, output fields, limitations, and reproducible invocation.
10. Update this document's target inventory and any affected platform/build requirements.
11. Configure with benchmarks disabled and enabled to verify isolation and target availability.
12. Build the affected target(s) in the available supported configurations and inspect the generated build/link commands.
13. Run the executable explicitly when the environment supports it; record the exact command and result.
14. Review the final diff for unintended production-library, test, global-flag, or workflow changes.

A new target is not complete merely because CMake accepts its declaration. Its source must compile, its runtime workload must validate its own results, its documentation must explain what it measures, and its platform dependencies must be justified.

## 13. Acceptance criteria

The benchmark CMake registration is acceptable only when all applicable conditions hold:

- [ ] The benchmark directory is added only when `GPLATFORM_EVENTS_BUILD_BENCHMARKS` is enabled.
- [ ] The default EventBus configuration does not create benchmark targets.
- [ ] All six intended targets are created when the option is enabled.
- [ ] Every target has exactly its intended benchmark source file.
- [ ] Every target links privately to `GPlatform::Events`.
- [ ] Every target requires C++20.
- [ ] Every target receives the EventBus warning policy.
- [ ] Every target receives the parent-owned sanitizer configuration.
- [ ] Windows `psapi` linkage is limited to the five process-metric targets that require it.
- [ ] Non-Windows configurations do not acquire Windows-only libraries.
- [ ] Benchmark-only dependencies do not leak into the production EventBus library.
- [ ] Benchmarks are not registered in CTest and are not run by configuration or compilation.
- [ ] All benchmark executables can be built explicitly by stable target name.
- [ ] The documented command-line ranges and defaults match the source implementations.
- [ ] Workload documentation distinguishes in-process, history, TCP, journal, ACK, and retry measurements.
- [ ] Build and runtime artifacts remain outside the source tree.
- [ ] The benchmark-only configuration can be built without enabling unrelated optional EventBus profiles.
- [ ] Documentation, source ownership, target names, and platform guards remain synchronized.

## 14. Related authoritative files

| Path | Contract owned by that file |
|---|---|
| `Levels/Level_1_Foundation/EventBus/CMakeLists.txt` | EventBus options, production target, public aliases, dependencies, sanitizer policy, and conditional subdirectory inclusion. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/CMakeLists.txt` | Benchmark executable declarations and benchmark-local build requirements. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/README.md` | Workload matrix, commands, input bounds, output interpretation, and benchmark limitations. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/EventBusBenchmarks.cpp` | In-process dispatch, asynchronous admission/backpressure, retry, and process measurements. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/EventBusTcpBenchmarks.cpp` | Loopback TCP framing and round-trip workload. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/EventHistoryBenchmarks.cpp` | Bounded in-memory history append/query workload. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/EventJournalBenchmarks.cpp` | Durable journal append, reopen, recovery, and replay workload. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/EventOutboxAckBenchmarks.cpp` | Durable Outbox append, ACK, compaction, and reopen workload. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/EventOutboxRetryBenchmarks.cpp` | Durable retry and acknowledgement lifecycle workload. |
| `Levels/Level_1_Foundation/EventBus/benchmarks/BenchmarkProcessMetrics.hpp` | Shared process-level CPU, memory, and I/O metric capture for applicable benchmarks. |
| `Levels/Level_1_Foundation/EventBus/README.md` | EventBus product responsibility, public behavior, and architectural boundaries. |
| `Levels/Level_1_Foundation/CMakeLists.txt` | Level 1 subsystem composition and ownership placement. |
| `CMakeLists.txt` | Repository-wide build orchestration and configuration. |

## 15. Documentation maintenance rule

Update this document in the same change whenever benchmark target names, source ownership, compile requirements, link dependencies, platform guards, sanitizer integration, option boundaries, CTest separation, or runtime argument contracts change.

Keep the document focused on the intended build contract and its verification. Do not turn it into a line-by-line copy of CMake or a claim that unexecuted benchmarks have passed. The source files define the workload implementation; the parent EventBus CMake module defines the product and option policy; this file defines the benchmark-target registration contract; and `benchmarks/README.md` explains how engineers use and interpret the resulting executables.
