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
