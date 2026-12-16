# Build and test matrix
Configure the standalone project from the Engine directory:
```sh
cmake -S . -B build -DENGINE_BUILD_TESTS=ON -DENGINE_BUILD_EXAMPLES=ON
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```
CTest contains separate unit, integration, concurrency, stress, failure-recovery, and dynamic-plugin tests. Test targets explicitly undefine NDEBUG so assert-based checks remain active in Release configurations.
## Sanitizers (GCC/Clang)
Address + undefined behavior:
```sh
cmake -S . -B build-asan -DENGINE_ENABLE_ASAN=ON -DENGINE_ENABLE_UBSAN=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```
Thread sanitizer (separate build):
```sh
cmake -S . -B build-tsan -DENGINE_ENABLE_TSAN=ON
cmake --build build-tsan
ctest --test-dir build-tsan --output-on-failure
```
ASan and TSan cannot be enabled together. UBSan and TSan support depends on GCC/Clang; MSVC currently supports the ASan option only. Sanitizer availability and runtime restrictions depend on the host toolchain.
## Distribution
```sh
cmake --install build --prefix install
```
Consumers use find_package(Engine CONFIG REQUIRED) and link Engine::Engine. A test or build is only considered passed after it has actually been run on the intended target platform.

## Memory benchmark
Build `engine_memory_benchmark` and run `./engine_memory_benchmark 1000000`. It emits CSV with completed operations, elapsed wall time, operations/second, and peak requested bytes. Compare runs on the same machine, compiler, build type, and iteration count; the harness is a measurement tool, not a portable performance guarantee.

## Guarded allocator tests
The dedicated memory-safety test exercises prefix/suffix red-zones, freed-payload mutation during quarantine, double/foreign frees, alignment, and quarantine eviction. Run under ASan/UBSan/TSan in separate instrumented builds. Sanitizers are defect detectors, not proof of absence of defects or production mitigations. Reference: https://clang.llvm.org/docs/AddressSanitizer.html

## Lock-free queue validation
CTest registers `engine_lockfree_unit`, `engine_lockfree_concurrency`, `engine_lockfree_stress`, and `engine_lockfree_failure_recovery`. The stress executable accepts an item count (default 1,000,000); CTest uses 250,000. Run these in separate ASan/UBSan and TSan builds. Record compiler, standard library, CPU, build type, and sanitizer configuration for reproducible measurements. No benchmark result is claimed by adding these tests.

## Advanced thread scheduling validation
CTest targets: `engine_thread_scheduling_unit`, `engine_thread_scheduling_integration`, `engine_thread_scheduling_concurrency`, `engine_thread_scheduling_stress`, and `engine_thread_scheduling_failure_recovery`. The stress executable accepts a task count and emits CSV containing elapsed nanoseconds, tasks/second, and steal count. Reproduce with the same compiler, standard library, CPU quota, worker count, build type, and task count; run separately under TSan and ASan/UBSan. This harness has not been executed in the implementation session, so it supplies no measured performance claim.

## Work-stealing validation protocol
The unit test includes an owner-local nested-submission LIFO check. The concurrency test runs 20,000 externally submitted tasks plus 300 nested tasks on six workers, checks all futures and completion counters, and requires both successful steals and failed victim probes. The stress executable accepts a task count (CTest default: 100,000) and emits CSV fields `tasks,elapsed_ns,tasks_per_second,stolen,steal_attempts,failed_steals`. This measures end-to-end submission-to-completion throughput, not isolated deque latency. For reproducibility, record compiler/version, standard library, CPU model and quota, worker count, build type, task count, OS, and sanitizer mode; run multiple repetitions and report median and spread. No performance number is asserted here because this session did not execute the harness.

## Real-time scheduler validation
CTest targets: `engine_realtime_unit`, `engine_realtime_integration`, `engine_realtime_concurrency`, `engine_realtime_stress`, `engine_realtime_failure_recovery`, and `engine_realtime_security`. The stress target accepts a task count (CTest default: 100,000) and emits CSV for elapsed time, throughput, deadline misses, and budget overruns. Record compiler/version, standard library, OS, CPU model/quota, worker count, build type, task count, and sanitizer mode; repeat runs and report median and spread. Run ASan/UBSan and TSan separately. The harness has not been executed in this session; no measured performance or passing test result is claimed.

## Advanced event architecture validation
CTest targets: `engine_advanced_events_unit`, `engine_advanced_events_integration`, `engine_advanced_events_concurrency`, `engine_advanced_events_stress`, `engine_advanced_events_failure_recovery`, and `engine_advanced_events_security`. Stress output is CSV with event count, elapsed nanoseconds, throughput, delivered count, and dropped count. Reproduce using identical compiler/version, standard library, OS, CPU/quota, worker count, queue capacity, policy, build type, and event count; repeat at least 10 times and report median and range. Run ASan/UBSan and TSan in separate builds. This session did not execute the tests or collect performance numbers.

## Distributed event processing validation
CTest targets: `engine_distributed_events_unit`, `engine_distributed_events_integration`, `engine_distributed_events_concurrency`, `engine_distributed_events_stress`, `engine_distributed_events_failure_recovery`, and `engine_distributed_events_security`. All network tests use loopback TCP and ephemeral receiver ports. The stress executable accepts an event count (CTest default: 1,000) and prints CSV fields `events,elapsed_ns,events_per_second,delivered,retries`. Reproduce with the same OS, compiler/version, standard library, CPU model/quota, build type, payload size, receiver worker count, retry count, and event count; repeat at least 10 times and report median and range. Run ASan/UBSan and TSan in separate builds. Add real multi-host tests and packet-loss/connection-reset injection before claiming production network reliability. No tests or performance measurements were executed in the authoring session.

## Plugin security validation
CTest registers `engine_plugin_security_unit`, `engine_plugin_security_integration`, `engine_plugin_security_concurrency`, `engine_plugin_security_stress`, and `engine_plugin_security_failure_recovery`, plus `engine_plugin_security_security`. Tests use the built test module in its generated build directory and calculate its digest at runtime; no production trust hashes are embedded. Unit verifies the SHA-256 `abc` known vector. Integration verifies trusted load/find/unload. Concurrency runs eight independent managers for 20 load/unload cycles each. Stress runs 250 load/unload cycles and prints CSV. Recovery proves a rejected hash does not poison a subsequent correctly configured manager. Security cases cover deny-by-default, missing capability, size limit, and trusted-root rejection. Reproduce on each platform with the same compiler, OS, build type and filesystem; repeat stress at least 10 times and report median/range. Run ASan/UBSan and TSan in separate builds. These tests do not prove hostile-code isolation; no OS sandbox tests exist because no process sandbox has been implemented.

## Plugin hot reload validation
CTest targets: `engine_plugin_hot_reload_unit`, `engine_plugin_hot_reload_integration`, `engine_plugin_hot_reload_concurrency`, `engine_plugin_hot_reload_stress`, `engine_plugin_hot_reload_failure_recovery`, and `engine_plugin_hot_reload_security`. Two separately built module binaries export the same plugin name but different required capability metadata; tests verify generation switching without unloading an old generation while a lease exists. Concurrency uses six threads, each acquiring and calling through leases while one thread alternates reloads. Stress performs 1,000 reloads and emits CSV `reloads,elapsed_ns,reloads_per_second`. Failure recovery denies the candidate capability and verifies the previous active generation remains usable. Run on Windows, Linux, and macOS; use ASan/UBSan and TSan separately; repeat stress at least 10 times and record compiler, OS, filesystem, CPU, build mode, and median/range. These tests have not been built or run in this session and provide no measured performance results.


## Advanced configuration intelligence validation
CTest targets: `engine_config_intelligence_unit`, `engine_config_intelligence_integration`, `engine_config_intelligence_concurrency`, `engine_config_intelligence_stress`, `engine_config_intelligence_failure_recovery`, and `engine_config_intelligence_security`. The concurrency test performs 24,000 independent resolutions across eight reader threads. The stress mode performs 50,000 resolutions and emits CSV fields `resolutions,elapsed_ns,resolutions_per_second`. Reproduce with the same compiler/version, standard library, OS, CPU model/quota, build type, context, and layer count; run at least 10 repetitions and report median and spread. Run ASan/UBSan and TSan in separate builds. Security tests cover unknown keys, exact type enforcement, range/choice rejection, and redaction in the explanation API. The configuration resolver itself does not encrypt or authorize access to secret values. These tests were not built or executed in the authoring session; no performance result is claimed.


## Configuration transaction validation
CTest targets: `engine_config_transactions_unit`, `engine_config_transactions_integration`, `engine_config_transactions_concurrency`, `engine_config_transactions_stress`, `engine_config_transactions_failure_recovery`, and `engine_config_transactions_security`. The concurrency mode runs eight snapshot readers while a writer publishes 500 complete generations. The stress mode performs 10,000 validated commits and emits CSV fields `commits,elapsed_ns,commits_per_second`. The recovery mode verifies invalid candidates do not change the published snapshot and can be corrected before retry. Security coverage verifies sensitive-value redaction through the explanation API; it does not establish authorization or encryption. Reproduce on each target OS/compiler and run ASan/UBSan and TSan in separate builds. Record compiler/version, standard library, OS, CPU/quota, build type, sanitizer mode, and repeat stress at least 10 times reporting median and spread. These tests have not been executed in the implementation session; no passing result or performance number is claimed.


## Universal serialization validation
CTest targets: `engine_universal_serialization_unit`, `engine_universal_serialization_integration`, `engine_universal_serialization_concurrency`, `engine_universal_serialization_stress`, `engine_universal_serialization_failure_recovery`, and `engine_universal_serialization_security`. The concurrency case runs eight threads performing 3,000 encode/decode cycles each. Stress performs 20,000 round trips and emits CSV fields `roundtrips,bytes,elapsed_ns,roundtrips_per_second`. Security/recovery cases cover configured byte/depth limits, duplicate keys, unknown tags, non-finite numbers, truncation, and trailing bytes. For reproducible measurements, record compiler/version, standard library, OS, CPU model/quota, build type, sanitizer mode, and repeat stress at least 10 times reporting median and range. Run ASan/UBSan and TSan in separate builds. No build, test execution, sanitizer result, cross-platform run, or measured throughput is claimed for this source addition.


## Serialization security and hostile-input validation
The existing universal serialization CTest targets also exercise cumulative resource budgets and canonical-input validation. Security mode verifies document-wide value and string-byte caps, rejection of oversized declared container counts before container reservation, duplicate and descending object keys, unknown tags, non-finite floating-point values, nesting limits, and total-byte limits. Failure-recovery mode verifies rejection of truncated and trailing data while a valid archive remains decodable. Integration mode covers the versioned schema envelope. Concurrency mode performs 24,000 independent encode/decode round trips over eight threads. Stress mode emits CSV fields `roundtrips,bytes,elapsed_ns,roundtrips_per_second`; repeat at least 10 times and report median and range with compiler/version, standard library, OS, CPU model/quota, build type, and sanitizer mode. Run ASan/UBSan and TSan in separate builds. These are authored tests only until the targets are built and executed; this session reports no pass/fail result, platform runtime result, sanitizer result, or measured throughput.


## Advanced schema evolution validation
CTest targets: `engine_schema_evolution_unit`, `engine_schema_evolution_integration`, `engine_schema_evolution_concurrency`, `engine_schema_evolution_stress`, `engine_schema_evolution_failure_recovery`, and `engine_schema_evolution_security`. Unit covers adjacent and explicit version edges, unique path resolution and identity migration. Integration loads a v1 versioned archive and verifies migration to v3. Concurrency performs 32,000 read-only migrations across eight threads. Stress performs 25,000 migrations and emits CSV fields `migrations,output_bytes,elapsed_ns,migrations_per_second`; repeat at least 10 times and report median/range with compiler, standard library, OS, CPU quota and build mode. Recovery injects a failing intermediate migration and verifies a separate valid path remains usable. Security covers ambiguous paths, unsupported versions, callback exceptions and output-size limits. Run ASan/UBSan and TSan separately. These targets are authored but not executed in this session; no platform pass, sanitizer result or measured throughput is claimed.

## Distributed diagnostics validation
CTest targets: engine_distributed_diagnostics_unit, engine_distributed_diagnostics_integration, engine_distributed_diagnostics_concurrency, engine_distributed_diagnostics_stress, engine_distributed_diagnostics_failure_recovery, and engine_distributed_diagnostics_security. Integration uses two local TCP nodes with ephemeral ports and verifies a diagnostic record arrives with the originating trace ID. Concurrency runs 32,000 parallel frame encodes. Stress encodes 50,000 records and emits CSV records,encoded_bytes,elapsed_ns,records_per_second; repeat at least 10 times and report median/range with compiler, standard library, OS, CPU/quota, build mode, and sanitizer mode. Security/recovery covers invalid traceparent, oversized fields, malformed records and bounded parsing. Run ASan/UBSan and TSan separately and repeat on Windows/Linux/macOS. These targets were authored but not built or executed in this session; no passing result or measured throughput is claimed.


## Continuous performance intelligence validation
CTest targets: `engine_continuous_performance_unit`, `engine_continuous_performance_integration`, `engine_continuous_performance_concurrency`, `engine_continuous_performance_stress`, `engine_continuous_performance_failure_recovery`, and `engine_continuous_performance_security`. The concurrency mode submits 8,000 observations from eight threads. Stress submits 50,000 observations and emits CSV fields `observations,elapsed_ns,observations_per_second`. Use the same compiler/version, standard library, OS, CPU model/quota, build type, policy values, and workload; repeat at least 10 times and report median and range. Run ASan/UBSan and TSan in separate builds. Add platform-specific benchmark workloads from the renderer, allocator, and scheduler before making engine-wide performance claims. These targets were authored but have not been built or executed in this implementation session; no passing result or measured throughput is claimed.


## Advanced crash recovery validation
CTest targets: `engine_crash_recovery_unit`, `engine_crash_recovery_integration`, `engine_crash_recovery_concurrency`, `engine_crash_recovery_stress`, `engine_crash_recovery_failure_recovery`, and `engine_crash_recovery_security`. Stress writes 1,000 records with a synchronous durability barrier per record and emits `durable_appends,elapsed_ns,appends_per_second`; report repeated-run median/range with OS, filesystem, storage, compiler, build type and device cache configuration. Add subprocess kill-at-each-write-phase tests and VM/device power-cut testing before claiming power-loss validation. Run ASan/UBSan and TSan separately. No build, CTest, sanitizer, abrupt-process-kill, power-cut, Windows, Android, or measured throughput result is claimed; the current recovery test simulates a torn trailing frame and reopen, not a real power interruption.


## Fault isolation validation
CTest targets: `engine_fault_isolation_unit`, `engine_fault_isolation_integration`, `engine_fault_isolation_concurrency`, `engine_fault_isolation_stress`, `engine_fault_isolation_failure_recovery`, and `engine_fault_isolation_security`. Concurrency runs eight independent EngineRuntime instances; stress runs 100,000 ticks with one injected subsystem exception and verifies the healthy subsystem continues for all ticks. Repeat stress at least 10 times and record compiler, OS, CPU, build type, worker count, elapsed time, and median/range. Run ASan/UBSan and TSan separately. Current fault injection uses C++ exceptions only; subprocess SIGSEGV/abort tests require process workers. These targets are authored but unexecuted; no passing result or throughput figure is claimed.


## Deterministic runtime validation
CTest targets: `engine_deterministic_runtime_unit`, `engine_deterministic_runtime_integration`, `engine_deterministic_runtime_concurrency`, `engine_deterministic_runtime_stress`, `engine_deterministic_runtime_failure_recovery`, and `engine_deterministic_runtime_security`. Stress executes two identical 200,000-tick sessions and prints elapsed nanoseconds plus a digest; repeat at least 10 times and record compiler/version, OS, CPU, build mode, and median/range. Cross-platform validation must compare the same fixed input sequence and digest across separately built Windows, Linux, and Android targets; it is not yet run. ASan/UBSan and TSan should be run separately. Test sources and CTest registration are committed; no execution result is asserted.


## Engine state snapshot and restoration validation
CTest targets: engine_snapshot_unit, engine_snapshot_integration, engine_snapshot_concurrency, engine_snapshot_stress, engine_snapshot_failure_recovery, and engine_snapshot_security. The stress case runs 10,000 ticks and reports encoded snapshot bytes and elapsed nanoseconds; repeat at least 10 times and report median/range with compiler/version, standard library, OS, CPU model/quota, build mode, filesystem, and storage device. The integration case persists through the CRC-framed recovery journal and restores a second initialized runtime. Recovery appends an incomplete trailing frame and verifies the prior committed snapshot is recovered. Security rejects truncated archives, unsupported schema versions, and subsystem identity mismatches. Run ASan/UBSan and TSan in separate builds and repeat on Windows, Linux, and Android-compatible toolchains. Tests are registered but have not been built or executed in this implementation session; no pass/fail, platform, sanitizer, power-loss, or performance result is claimed. The store currently appends records without compaction and must not be opened by multiple writer processes concurrently.


## Platform capability detection
CTest targets: `engine_platform_capabilities_unit`, `engine_platform_capabilities_integration`, `engine_platform_capabilities_concurrency`, `engine_platform_capabilities_stress`, `engine_platform_capabilities_failure_recovery`, and `engine_platform_capabilities_security`. The stress case performs 100,000 full detection queries and emits elapsed nanoseconds plus a digest; it is a reproducible harness, not a benchmark result. Record CPU model, OS/version, compiler/version, standard library, build flags, and repeat at least 10 times reporting median and range. Run ASan/UBSan and TSan separately. Validate native Windows x64, Linux x64, Android arm64, and macOS arm64 builds; a cross-compiled binary does not prove runtime feature detection. No platform build, CTest, sanitizer, or performance result is claimed until executed on the target device.


## Cross-platform deterministic arithmetic validation
CTest targets: `engine_deterministic_fixed_point_unit`, `engine_deterministic_fixed_point_integration`, `engine_deterministic_fixed_point_concurrency`, `engine_deterministic_fixed_point_stress`, `engine_deterministic_fixed_point_failure_recovery`, and `engine_deterministic_fixed_point_security`. Integration includes a fixed canonical digest vector; stress runs one million fixed-point iterations and emits elapsed nanoseconds and digest. Run the identical executable source/tests natively on Windows x64, Linux x64, and Android arm64 (plus macOS arm64 where supported), then compare digest values. Record compiler/version, target triple, flags, OS, CPU and build type; repeat at least 10 times and report median/range. Run ASan/UBSan and TSan separately. This fixed-point module does not establish determinism for unconverted floating-point subsystems or whole-engine lockstep. No build, test, sanitizer, platform, or performance result is claimed until run.

## Engine resource governance validation
CTest target: `engine_resource_governance`. The single executable currently combines quota admission, governed real allocations, concurrent reservation/release, limit-lowering rejection, and post-release recovery cases; it is not six independent test suites. Concurrency holds 4,096 one-byte leases across eight threads and verifies exact quota admission and zero usage after release. Stress performs 200,000 reserve/release requests and emits accepted count, elapsed nanoseconds, peak bytes, and rejections. Recovery verifies limits cannot be lowered beneath live usage and admission resumes after release. Security covers empty categories and size_t boundary accounting. Repeat stress at least 10 times with compiler/version, standard library, OS, CPU/quota, build mode and workload fixed; report median/range. Run ASan/UBSan and TSan separately and execute native builds on Windows, Linux and Android-compatible targets. Tests are authored and registered only; this session has not run CMake, CTest, sanitizers, platform builds, or performance measurements.

## Runtime security validation
CTest targets: `engine_runtime_security_unit`, `engine_runtime_security_integration`, `engine_runtime_security_concurrency`, `engine_runtime_security_stress`, `engine_runtime_security_recovery`, and `engine_runtime_security_security`. Integration uses the built test plugin and proves that context-free loading is denied in secured mode, authorized loading succeeds, and authorized unloading succeeds. Concurrency performs 80,000 authorization decisions across eight threads. Stress performs 200,000 authorization checks and emits CSV throughput. Recovery revokes then re-grants a capability and verifies denial/recovery using the same context. Security checks default-forged and foreign-authority contexts, revoked principals, and unknown principals. Repeat stress at least 10 times on each target with compiler/version, standard library, OS, CPU/quota and build type fixed; report median and range. Run ASan/UBSan and TSan separately. These tests are authored only; this session has not run CMake, CTest, sanitizers, platform builds or performance measurements.

 
## Runtime observability validation
CTest targets: engine_runtime_observability_unit, engine_runtime_observability_integration, engine_runtime_observability_concurrency, engine_runtime_observability_stress, engine_runtime_observability_failure_recovery, and engine_runtime_observability_security. Integration verifies telemetry is emitted by EngineRuntime itself. Concurrency records 80,000 updates from eight threads against one recorder. Stress performs 200,000 paired tick/update observations and emits CSV throughput. Recovery verifies bounded-ring eviction and reset. Security verifies category, subsystem, and message truncation and event-capacity clamping. Repeat stress at least 10 times with fixed compiler/version, standard library, OS, CPU/quota and build type; report median/range. Run ASan/UBSan and TSan separately. No build, CTest execution, sanitizer, platform build, or measured performance result is claimed until executed.


## Engine API compatibility validation
CTest targets: `engine_api_compatibility_unit`, `engine_api_compatibility_integration`, `engine_api_compatibility_concurrency`, `engine_api_compatibility_stress`, `engine_api_compatibility_failure_recovery`, and `engine_api_compatibility_security`. The tests cover inclusive/exclusive range boundaries, major-version rejection, public umbrella-header exposure, 80,000 parallel evaluations, 250,000 checks with CSV throughput output, invalid-range recovery, and malformed/cross-major range rejection. Repeat stress at least 10 times per native target with compiler/version, standard library, OS, CPU/quota, and build mode fixed; report median and range. Run ASan/UBSan and TSan separately. Tests are authored and registered only; no CMake configure/build, CTest, sanitizer, platform build/run, or performance measurement is claimed for this change.


## Automated Engine production verification and evidence report
Run the production gate from the Engine source directory:
```sh
python3 tools/verify_engine.py --source . --build ../Engine-prod-build --config Release --jobs 4 --repeat 3
```
The fail-closed runner requires a known revision and clean source tree, configures and builds all Engine targets, inventories CTest and requires all six categories, runs the complete test suite, installs the library/headers/exported CMake package into a clean prefix, then configures, builds, and runs a separate external consumer using only the installed `Engine::Engine` package. It atomically writes JSON evidence. It also accepts `--sanitizer address`, `--sanitizer address-undefined`, `--sanitizer thread`, and `--fuzz`; use separate build directories. The fuzz mode requires Clang/libFuzzer. Exit code 0 and report status PASS mean all recorded host stages succeeded. It does not establish cross-platform or cross-compiler ABI qualification.

The release operations, API/Plugin ABI contracts, Android cross-build limitations, diagnostic commands, immutable package staging, checksum verification, activation, and rollback procedure are documented in [PRODUCTION_RELEASE.md](PRODUCTION_RELEASE.md). The release utility is covered by CTest unit tests. No host build, test, install, or consumer execution is claimed until the runner has actually completed successfully.

The report is not a signed certificate, SBOM, SLSA provenance, external accreditation, static-analysis/dependency-audit result, complete ABI proof, or cross-platform qualification. Run natively on each desktop target. Android NDK cross-compilation does not prove device execution; Android qualification requires a device/emulator test harness and actual run. Sanitizers must be configured and run separately. For performance claims, repeat stress workloads at least 10 times with fixed compiler, standard library, CPU model/quota, OS, build type, and workload; report median and range. The runner does not trigger GitHub Actions or other remote workflows.

## ThreadPool shutdown and concurrent workload contract

`ThreadPool::shutdown()` uses drain semantics: submissions accepted before shutdown are allowed to finish, and new submissions are rejected once the stop request is published. Per-task cancellation is available through `submit_cancellable` (pending cancellation plus cooperative cancellation of running callables). Shutdown itself remains drain-only; there is no cancel-pending shutdown mode. A shutdown request made from one of the pool's own workers only publishes the stop request and returns; a non-worker caller (normally the owner/destructor) must subsequently call shutdown and join the workers. Concurrent non-worker shutdown callers are serialized so only one caller joins the worker threads at a time.

The concurrency test covers worker-initiated shutdown, four simultaneous external shutdown callers while 2,000 accepted tasks drain, and submissions racing against shutdown (accepted futures must all complete). The stress test submits work concurrently from eight producer threads. A separate CTest soak target runs four producers against four workers for 10 seconds with bounded batches of outstanding futures, then verifies the final submitted/completed/queued/active counters. These tests are authored and registered but have not been executed in this session.

Known limits requiring further work before a no-deadlock or no-starvation claim:
- A task that calls std::future::get()/wait() directly on child work from the same pool can still exhaust all workers. Use ThreadPool::wait_and_help(future) for nested waits.
- FIFO tie-breaking plus priority aging reduces starvation, but there is no formal hard real-time or bounded-latency guarantee.
- Queues are unbounded; overload/backpressure limits are not yet exposed.
- submit_cancellable supports pending cancellation and cooperative cancellation of running work. Pool shutdown still drains accepted work; there is no global cancel-pending shutdown mode.
- The MPMC queue requires all producer/consumer threads to stop before its destructor runs. Its is_lock_free() query reports the target's atomic lock-free capability; it is not a portable guarantee that every supported CPU provides lock-free atomics.

For the MPMC queue stress target, the workload uses four concurrent producers and four concurrent consumers, checks every item exactly once, and reports elapsed time and throughput. CTest's configured item count is a finite stress sample, not a multi-hour soak test. Run the stress target repeatedly under TSan and ASan/UBSan on native target machines before making production claims.

## Cooperative cancellation, nested waits, and scheduler fairness

`ThreadPool::submit_cancellable` accepts a callable receiving `CancellationToken` and returns `TaskSubmission<R>` (its `future` carries the result and its `cancel()` requests cancellation). If cancellation is requested before the callable starts, the future completes exceptionally with `TaskCancelled`. Once running, cancellation is cooperative: the callable must periodically check `token.stop_requested()` and return/clean up itself. C++ code is never forcefully interrupted. The ordinary `submit()` API remains non-cancellable.

A worker that waits on child work submitted to the same pool must use `ThreadPool::wait_and_help(future)` rather than calling `future.get()` directly. The helper executes available pool work while waiting, including work stolen from other workers, so a fixed-size pool does not deadlock merely because every worker is waiting for its own child task. Calling `std::future::get()/wait()` directly inside a worker remains a blocking wait and can still exhaust the pool; this is an explicit API contract, not a guarantee that arbitrary user waits are intercepted. External threads may also call `wait_and_help`; they simply wait for readiness without executing worker queues.

Local owner scheduling is FIFO for equal effective priority, matching the FIFO policy used by global and stolen work. Priority aging increases a queued task's effective priority by one level per 250 ms, capped at two levels above its base priority. Once tasks reach the same effective priority, the oldest sequence is selected. This reduces starvation under sustained higher-priority submissions, but does not constitute a hard real-time or formal bounded-latency guarantee.

Unit tests now cover pending cancellation, cooperative cancellation of a running task, one-worker nested waits, all workers waiting on nested child tasks, an aged background task competing with 1,000 high-priority tasks, earliest-deadline ordering at equal effective priority, skip-on-expiry, bounded retries, final exception propagation, and timing counters. Failure-recovery tests verify that the pool accepts new work after exhausted retries. Stress output includes aggregate and maximum queue-wait/execution nanoseconds. These tests are registered but have not been built or executed in this session.


## Resource governance contract

`EngineResourceGovernor` enforces thread-safe global and per-category requested-byte quotas. The `EngineRuntime` owns the central `MemoryManager` and injects it into every subsystem through `ISubsystem::bind_memory_manager` before subsystem initialization. The manager path is composed as `TrackingAllocator -> GovernedAllocator -> HeapAllocator`: every general heap allocation obtains a governor reservation before calling the upstream allocator, and deallocation releases that reservation. Pool creation reserves the normalized backing-store capacity for the complete pool lifetime; individual block allocations are charged through that pool reservation rather than double-charged.

`MemoryManager::resource_snapshot()` exposes global and category usage, peak usage, reservations, and rejections. `MemoryManager::leaks()` exposes currently live general-heap allocations with their requested sizes. The memory-governance test executable has distinct CTest modes for unit admission, real MemoryManager integration, concurrent allocation/reservation, 200,000-allocation multithreaded stress, quota-exhaustion recovery, and guarded-memory security checks.

This is requested-byte accounting, not a process-wide OS memory limit. Allocations that bypass `MemoryManager`, allocator metadata, stack memory, GPU/driver allocations, and external libraries are not included. Pool storage is reserved by its normalized capacity, including per-block alignment padding. `GuardedAllocator` red-zones and quarantine detect tested overwrite/use-after-free patterns only while blocks remain tracked; they cannot guarantee detection after quarantine eviction and do not replace ASan/UBSan/TSan. No build, test, sanitizer, OOM-kill, cross-platform, or benchmark result is claimed until actually run.

 
## Deadline-aware scheduling, retries, and timing metrics

`ThreadPool::submit_with_options` adds per-task priority, an optional absolute `steady_clock` deadline, an opt-in `skip_if_deadline_missed` policy, and a bounded `max_retries` count. Among queued tasks with equal effective priority, an earlier deadline is selected first; tasks without a deadline follow deadline-bearing tasks at that priority, with FIFO sequence ordering for equal deadlines. Existing priority aging still applies before deadline tie-breaking.

When `skip_if_deadline_missed` is enabled, a task whose deadline has expired before it starts completes its future with `TaskDeadlineExceeded` instead of running. If disabled, overdue work still executes; completion after the deadline increments the miss counter. The scheduler does not preempt a running callable. Retries are immediate re-enqueues, preserve the original deadline, and occur only after an exception; the future receives the final value or final exception. `ThreadPool::submit_cancellable` remains the separate cancellation path: queued cancellation prevents callable entry, while running cancellation is cooperative.

`ThreadPoolStats` reports accumulated and maximum queue-wait and execution nanoseconds, deadline misses, retry attempts, and final failures observed through `submit` and `submit_with_options`; `submit_cancellable` reports its callable exception through its future but is not included in the final-failure counter. Timing is measured with `steady_clock`; it is observational telemetry, not a latency guarantee. Submitted/completed counters count queue attempts, so retries add queue submissions and completions.

No hard real-time guarantee is made. The implementation uses general-purpose OS threads, mutexes, condition variables, dynamic allocation, and non-preemptive user callables; it has no WCET analysis, priority-inheritance protocol, CPU isolation, bounded queue admission, interrupt-latency proof, or schedulability proof. Deadlines and budgets are detected/reported, not guaranteed.


### Advanced event delivery semantics and limits
The in-process AdvancedEventBus applies queue capacity to pending subscriber deliveries (active callbacks are outside the pending capacity). Under DropOldest, the lowest-priority queued delivery is evicted and recorded in the bounded dead-letter history with an explicit eviction reason; the dropped counter counts evicted deliveries, not whole published events. Dead-letter history retains at most 256 entries, so older records are discarded when that diagnostic buffer fills. A callback failure is distinguished from success even if its exception has an empty `what()` string. Retry is at-least-once: a callback that performs a side effect and then throws may perform that side effect again on retry. Consumers must therefore make retryable handlers idempotent. The bus does not provide durable storage, cross-process delivery, exactly-once effects, delayed retry scheduling, or per-subscriber deduplication. Concurrent calls to stop on the same instance and concurrent destruction/use are not a supported lifecycle contract. The new DropOldest dead-letter unit case is registered in `engine_advanced_events_unit`; it has not been built or executed in this session.

## Repeated, sanitizer, and fuzz verification

The host-local runner supports reproducible repeated execution and records the selected configuration in its JSON evidence report:

```sh
python3 tools/verify_engine.py --build ../Engine-build-release --config Release --jobs 4 --repeat 10
python3 tools/verify_engine.py --build ../Engine-build-asan --config Debug --sanitizer address --repeat 3
python3 tools/verify_engine.py --build ../Engine-build-asan-ubsan --config Debug --sanitizer address-undefined --repeat 3
python3 tools/verify_engine.py --build ../Engine-build-tsan --config Debug --sanitizer thread --repeat 3
```

`--repeat N` runs the complete CTest suite with CTest's `until-fail:N` mode; the runner stops on the first failing iteration. It is not a claim that N successful runs have occurred until the command has actually completed. Keep build directories separate for each sanitizer configuration. ASan and UBSan can be combined; TSan must use its own build.

### Coverage-guided fuzzing

Fuzzing requires Clang and a working libFuzzer runtime:

```sh
python3 tools/verify_engine.py --build ../Engine-build-fuzz --config RelWithDebInfo --jobs 4 --fuzz --repeat 1
```

The `engine_config_archive_fuzzer` target sends bounded arbitrary byte sequences through the configuration parser and binary archive string/integer readers. The CTest smoke run executes 1,000 libFuzzer mutations with a 1 MiB maximum input. For longer campaigns, run the built fuzzer directly with a persistent corpus directory and retain crash artifacts:

```sh
./engine_config_archive_fuzzer -max_len=1048576 -max_total_time=3600 ./fuzz-corpus
```

Use a separate, versioned corpus per target and preserve any reproducer that crashes. The harness is an initial parser-coverage target, not exhaustive fuzz coverage of every Engine subsystem, ABI boundary, or plugin worker. Fuzzing is not available with MSVC through this target; use a supported Clang/libFuzzer toolchain.

The report records source revision, host/toolchain details, sanitizer mode, fuzz mode, CTest inventory, and repeat count. A report is PASS only after configure, build, inventory, all selected CTest repetitions, and the required category gate succeed. Cross-platform qualification still requires separate native runs on each target OS/architecture. Sanitizer and fuzz options do not themselves prove absence of memory errors.


## Reproducible performance and scalability benchmarks

The optional `engine_performance_benchmarks` executable runs real Engine workloads against `ThreadPool`, `EventBus`, and `MemoryManager`. It is deliberately not registered as a pass/fail CTest: throughput and latency depend on the host, scheduler, thermal state, and background load, so a timing threshold would make ordinary CI flaky.

Configure and build the benchmark target:

```sh
cmake -S . -B ../Engine-build-bench -DCMAKE_BUILD_TYPE=Release -DENGINE_BUILD_TESTS=ON -DENGINE_BUILD_BENCHMARKS=ON
cmake --build ../Engine-build-bench --target engine_performance_benchmarks --config Release --parallel 4
```

Run a repeatable workload and preserve the raw JSON evidence:

```sh
../Engine-build-bench/engine_performance_benchmarks --tasks 100000 --events 100000 --resources 100000 --threads 1,2,4,8 --warmup 2 --repeat 10 --output ../Engine-build-bench/performance.json
python3 tools/analyze_performance.py ../Engine-build-bench/performance.json
python3 tools/analyze_performance.py ../Engine-build-bench/performance.json --json > ../Engine-build-bench/performance-analysis.json
```

On Windows, invoke the executable from the selected configuration directory when using a multi-configuration generator (for example, `../Engine-build-bench/Release/engine_performance_benchmarks.exe`). The target links the Windows process-status API only on Windows.

### Measurements produced

- CPU: process CPU time and CPU percentage expressed as one-core equivalents. Values can exceed 100% when multiple cores are busy; this is not a percentage capped at 100.
- RAM: process peak resident set size (RSS), plus the Engine MemoryManager's live requested bytes at the allocation high-water point. RSS is process-wide and includes more than Engine-managed allocations.
- Task latency: end-to-end submit-to-completion p50/p95/p99, task throughput, and isolated task-phase wall time.
- Event delivery: synchronous EventBus publish-to-callback p50/p95/p99, callback count/checksum, event throughput, and isolated event-phase wall time.
- Resource pressure: real 64-byte MemoryManager allocate/deallocate operations, peak live requested bytes, allocation throughput, and a post-run assertion that all allocations were released.
- Scalability: the same configured workload is executed at each requested worker count. Task submission uses the Engine ThreadPool; event publishers and MemoryManager allocate/free workers also run concurrently at that worker count, allowing throughput scaling and contention to be compared.

The benchmark defaults to one warmup and five measured repetitions; use `--warmup` and `--repeat` to override them. To measure load growth, run the same worker matrix with increasing workload sizes and keep a separate JSON file for each size, for example `--tasks 10000 --events 10000 --resources 10000`, then `--tasks 100000 --events 100000 --resources 100000`, then `--tasks 1000000 --events 1000000 --resources 1000000`. The analyzer reports the median and min/max range over raw repetitions, compares task throughput against the smallest worker-count baseline, and flags throughput regression or parallel efficiency below 50%. Its bottleneck label identifies only the slowest measured phase (tasks, events, or allocations); it is a coarse phase-level heuristic, not a function-level sampling profiler. Use a native profiler such as Linux `perf`, Windows Performance Analyzer, or Instruments to locate individual hot functions.

### Reproducibility protocol and limits

Keep compiler/version, standard library, Release flags, OS/kernel, CPU model, power mode, worker counts, workload sizes, warmup count, and repeat count fixed when comparing commits. Close unrelated CPU/memory-heavy applications, run on an otherwise idle host, and retain the raw JSON alongside the analyzed report. Compare medians and ranges, not a single run. Run at least 10 measured repetitions after warmup for release comparisons. Repeat natively on each target architecture; a desktop measurement does not qualify Android or another platform.

The benchmark reports the host OS, compiler family/version, hardware thread count, workload, warmups, repetitions, and raw samples. CPU model and exact build flags should be captured in the surrounding benchmark record when the host does not expose them through the executable. Peak RSS may be unavailable on unsupported platforms and is then reported as zero. The harness measures Engine ThreadPool, EventBus, and MemoryManager paths; it does not claim to benchmark every Engine subsystem, GPU work, external libraries, kernel scheduling internals, or whole-application frame time. No performance number, bottleneck, speedup, or cross-platform qualification is claimed until the executable has been built and run on the target machine.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
