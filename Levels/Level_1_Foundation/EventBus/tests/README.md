# EventBus Tests — Engineering Contract

## 1. Purpose

This directory defines the executable verification boundary for **Level 1 Foundation / EventBus**. Its CMake configuration must turn the EventBus public contract into independently buildable, discoverable, deterministic, and diagnosable test targets.

This document is the normative target-state specification for `tests/CMakeLists.txt`. It describes what the file is responsible for guaranteeing, not a claim that every requirement is already implemented or that the current test suite has passed.

The test suite must protect both the local event-delivery model and the optional durable and distributed capabilities. It must detect regressions in correctness, lifecycle, concurrency, persistence, security, protocol compatibility, and failure recovery without changing production behavior merely to make tests pass.

## 2. Ownership and boundaries

- **Owner:** `Levels/Level_1_Foundation/EventBus/`.
- **Build entry point:** `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`.
- **Test target declaration:** this directory's `CMakeLists.txt`.
- **Production dependency:** the public target `GPlatform::Events` (alias of the EventBus library target).
- **Test registration:** CTest, using stable names under the `GPlatform.Events.` namespace.
- **Scope:** compile and register EventBus tests only. This file must not redefine production sources, duplicate the production library, install test artifacts, or change global compiler/runtime policy.

The root project owns global configuration and decides whether repository tests are enabled. EventBus owns its test targets, module-specific options, sanitizer policy, and test registration. Tests must consume the public EventBus target rather than reaching into private implementation object files or reproducing its link dependencies.

## 3. Required CMake contract

### 3.1 Configuration gates

The directory must honor these module options exactly:

| Option | Required effect |
|---|---|
| `GPLATFORM_EVENTS_BUILD_TESTS` | Builds and registers the normal unit and integration suite. |
| `GPLATFORM_EVENTS_BUILD_STRESS_TESTS` | Builds and registers the concurrency/stress profile even when the normal suite is disabled. |
| `GPLATFORM_EVENTS_BUILD_FUZZERS` | Builds the dedicated libFuzzer harness only when the compiler/toolchain supports it. |

When all three options are disabled, no EventBus test, stress, or fuzz executable may be added and no EventBus test may be registered. The production library must remain buildable.

The normal suite must remain opt-in through the owning module's option. The stress profile must not accidentally enable the entire normal suite. Fuzzing must remain a separate toolchain-specific profile and must not be silently treated as an ordinary deterministic CTest test.

### 3.2 Executable contract

Every test executable must:

1. Have one explicit, stable target name and one clear responsibility.
2. Compile as C++20, matching the public EventBus language contract.
3. Link to `GPlatform::Events`, not to an internal source-file list.
4. Receive the module's selected sanitizer instrumentation through the shared helper, except where a toolchain's fuzzer runtime has a documented, non-conflicting instrumentation arrangement.
5. Keep assertions active in every configuration in which the suite is expected to validate behavior. The build must not silently compile away test checks through `NDEBUG`.
6. Use warning settings consistent with the supported compiler family, without leaking test-only flags into production targets.
7. Be registered with `add_test` under a stable, namespaced CTest name.
8. Avoid target-name collisions with other GPlatform levels and avoid relying on the current working directory being the source directory.

A test target must not acquire a dependency merely because another test happens to use it. Shared test utilities, if introduced, must be explicit, minimal, and owned by this test directory.

### 3.3 Registration and discoverability

CTest names are part of the developer-facing interface. They must be stable, unique, descriptive, and grouped under `GPlatform.Events`. Renaming a test requires updating documentation and any scripts that select it.

The CMake file must not report a test as registered when its executable is not built. Every `add_test` must be controlled by the same feature gate as its executable.

Tests must be selectable individually with `ctest -R`, collectively by labels, and through the normal CTest suite. A developer must be able to distinguish fast contract tests from process integration, stress, and fuzz workloads.

### 3.4 Platform and toolchain handling

Platform-specific tests must be gated by the actual capability they require, not by an unrelated assumption about the host. The test configuration must:

- Build portable EventBus tests on every supported platform.
- Compile socket/process-specific coverage only when its source and required OS APIs are available.
- Keep Windows Winsock setup and POSIX socket/process setup isolated to their respective implementations.
- Fail configuration with an actionable message when a requested sanitizer or fuzzer is unsupported.
- Avoid applying GCC/Clang-only flags to MSVC or MSVC-only flags to other compilers.
- Avoid combining incompatible sanitizer runtimes.
- Preserve the repository's selected CRT policy on Windows.

Platform exclusions must be visible in this document and in CMake comments. A skipped platform test must never be mistaken for a passed test.

## 4. Test inventory and behavioral ownership

The normal suite should maintain explicit coverage for the following contracts. The names below are the stable target identities currently used by the EventBus test configuration; their behavioral purpose is the intended ownership map.

| Target | Contract it must protect |
|---|---|
| `EventBusFacadeCompatibilityTests` | Public facade compatibility and supported legacy entry points. |
| `EventMetricsTests` | Metric semantics, counters, gauges, and snapshot consistency. |
| `EventCoreTests` | Publish/subscribe behavior, schema checks, routing, priorities, and core lifecycle. |
| `EventMiddlewarePipelineTests` | Middleware ordering, short-circuiting, transformations, and failure propagation. |
| `EventHistoryTests` | Event-history ordering, retention, and query behavior. |
| `EventRoutingContractTests` | Routing rules, allow/deny decisions, and stable routing outcomes. |
| `EventFailureRecoveryTests` | Listener failure isolation, terminal results, and recovery/dead-letter behavior. |
| `EventQueueTests` | Capacity, overflow policies, blocking, closure, and queue metrics. |
| `EventRetrySchedulerTests` | Delayed scheduling, cancellation, execution, failure accounting, and shutdown. |
| `EventDeliveryExecutorTests` | Delivery attempts, retry policy, completion callbacks, and terminal handling. |
| `EventJournalTests` | Journal persistence, locking, corruption handling, and recovery boundaries. |
| `EventAuditStoreTests` | Audit record integrity, query semantics, and persistence guarantees. |
| `EventDeadLetterStoreTests` | Dead-letter persistence, bounded behavior, and replay/removal semantics. |
| `EventSubscriptionLifecycleTests` | Subscription ownership, cancellation, teardown, and safe concurrent lifecycle. |
| `EventSecurityTests` | Authentication, authorization, tenant/topic boundaries, and rejection behavior. |
| `EventOutboxTests` | Durable outbox records, acknowledgements, retry state, and restart recovery. |\n| `EventOutboxRetryStateConcurrencyTests` | Concurrent retry-attempt increments, atomic retry scheduling state, rejection of invalid racing updates, and exact journal replay. |
| `EventCheckpointStoreTests` | Checkpoint persistence, validation, and recovery semantics. |
| `EventDurabilityTests` | End-to-end durable publication and restart-safe delivery behavior. |
| `DistributedEventTests` | Distributed event contracts and node-level behavior. |
| `DistributedReliabilityTests` | Acknowledgement, retry, duplicate handling, and failure recovery across nodes. |
| `DistributedOutboxRetryWorkerTests` | Outbox retry worker scheduling, leasing, and shutdown. |
| `DistributedOutboxSenderTests` | Sender behavior, delivery outcomes, and backpressure. |
| `DistributedSecurityProviderTests` | Distributed peer authentication, authorization, and protected-message behavior. |
| `TransactionalConsumerTests` | Consumer transaction boundaries and acknowledgement consistency. |
| `EventSchemaRegistryPersistenceTests` | Schema registry persistence, compatibility, and reload behavior. |
| `EventBinaryPropertyTests` | Binary codec invariants, malformed input handling, and deterministic property cases. |
| `PeerStateStoreTopicCapacityTests` | Shared per-peer topic-capacity boundary across sent and received watermarks, including restart reconstruction and rejection without state mutation. |
| `DistributedTcpTransportTests` | TCP framing and transport behavior on platforms supported by its socket test implementation. |
| `DistributedProcessIntegrationTests` | Cross-process integration, process boundaries, and real transport lifecycle. |

The normal suite's inventory is a contract, not a reason to combine unrelated scenarios into one giant executable. Each target should remain focused enough that a failure points developers toward one subsystem. `EventOutboxRetryStateConcurrencyTests` is part of the normal suite and is labelled `events;concurrency` with a 60-second timeout; it synchronizes concurrent callers with latches rather than timing sleeps.

### 4.1 Concurrency and stress profile

`EventConcurrencyTests` is the dedicated concurrency target. It must cover concurrent publishers, subscription churn, completion accounting, shutdown races, queue pressure, and invariants that cannot be validated by single-threaded tests.

It must be buildable when either the normal suite or the stress option is enabled. When the stress option is enabled, it must carry the `events`, `stress`, and `concurrency` labels and an explicit bounded timeout. When included only in the normal suite, it must carry the `events` and `concurrency` labels and remain bounded by a timeout.

Stress tests must use bounded workloads, deterministic synchronization, and explicit completion conditions. Arbitrary sleeps must not be the primary correctness mechanism. Any probabilistic or long-running scenario belongs in an explicitly named stress profile rather than the default fast suite.

### 4.2 Fuzzing profile

`EventBinaryFuzz` is a libFuzzer entry point for binary parsers and persistence/protocol input surfaces. It must only be configured with a compatible Clang/libFuzzer toolchain and the intended AddressSanitizer runtime.

The fuzzer must not be registered as a normal CTest test that runs indefinitely. Its corpus, maximum input size, runtime budget, crash artifacts, and reproduction command must be documented by the fuzzing workflow or a dedicated fuzzing guide. Fuzzing flags must not contaminate unrelated production or unit-test targets.

## 5. Behavioral quality requirements

The CMake file is only the build/registration layer. The tests it declares must collectively establish the following properties:

- **Correctness:** observable results match the documented public API and event contract.
- **Isolation:** one subscriber's failure does not corrupt unrelated subscribers or the bus.
- **Lifecycle safety:** subscriptions, workers, queues, transports, and stores shut down deterministically.
- **Concurrency safety:** no lost completion, duplicate callback, data race, deadlock, or use-after-free under supported concurrent operations.
- **Bounded resources:** queues, retries, persistence buffers, and test workloads have explicit limits.
- **Durability:** acknowledged records survive the documented crash/restart boundary; tests distinguish accepted, persisted, sent, and acknowledged states.
- **Security:** malformed, unauthenticated, unauthorized, cross-tenant, replayed, or tampered input is rejected without leaking protected data.
- **Protocol robustness:** truncation, oversized lengths, invalid versions, unknown fields, malformed encodings, and partial I/O are handled safely.
- **Compatibility:** supported schema and persisted-format versions remain readable according to the compatibility policy.
- **Diagnostics:** failures provide enough context to identify the target, scenario, and violated invariant.

Tests must not rely on undefined behavior, timing luck, external network services, developer-specific paths, or pre-existing files in the temporary directory.

## 6. Isolation, temporary data, and cleanup

Tests that use files, journals, locks, sockets, child processes, or persistent stores must create their own uniquely named resources.

- Use the platform temporary directory, never a hard-coded developer workspace path.
- Include process identity and/or a collision-resistant per-test token in temporary names.
- Remove generated files, lock files, backups, and child-process artifacts on both success and failure paths.
- Use RAII cleanup helpers where practical.
- Do not delete files that the test did not create.
- Use loopback or local IPC for transport tests; do not depend on public endpoints.
- Allocate ephemeral ports where possible and ensure sockets are closed on every exit path.
- Ensure child processes are reaped and their exit status is checked.
- Keep tests independent so they can run serially, in parallel, or individually without shared mutable fixtures.

If a test intentionally leaves an artifact for debugging, it must print its exact path and explain the retention behavior.

## 7. Sanitizers, diagnostics, and failure reporting

The test directory must use the sanitizer helper defined by the owning EventBus build configuration. Sanitizer application must be target-scoped and must not alter the default production build.

The supported sanitizer profiles are owned by the parent EventBus CMake configuration. This file must not invent a second sanitizer option or silently override the selected profile.

A sanitizer-enabled test must compile and link with the matching runtime. Unsupported compiler/platform combinations must fail early with a clear diagnostic rather than generating obscure linker errors.

Test failures must return a non-zero process exit code. Assertions must remain active. A test must not swallow an unexpected exception, convert a failure into a success-shaped result, or report success after skipping its central scenario.

## 8. Required developer workflows

The following commands describe the intended use from the repository root on a supported host. They configure/build/run tests; they do not invoke CI workflows.

### Normal EventBus suite

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --config Debug --target EventCoreTests
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\."
```

### Concurrency-only profile

```powershell
cmake -S . -B build-events-stress -DGPLATFORM_BUILD_TESTS=OFF -DGPLATFORM_EVENTS_BUILD_TESTS=OFF -DGPLATFORM_EVENTS_BUILD_STRESS_TESTS=ON
cmake --build build-events-stress --config RelWithDebInfo --target EventConcurrencyTests
ctest --test-dir build-events-stress -C RelWithDebInfo -L "stress"
```

### Sanitizer profile

Select a sanitizer supported by the active compiler and platform through `GPLATFORM_EVENTS_SANITIZER` at configure time. Do not combine ThreadSanitizer with AddressSanitizer, and do not assume MSVC supports the GCC/Clang sanitizer set.

### Fuzzing profile

Configure with `GPLATFORM_EVENTS_BUILD_FUZZERS=ON` only under a supported Clang/libFuzzer toolchain. Build `EventBinaryFuzz` and run it with an explicit corpus and time/input budget. The fuzzer is not part of the ordinary CTest run.

The exact build configuration name may vary by generator. Multi-configuration generators require the same `-C` value for CTest as the configuration used to build the executable.

## 9. Maintenance rules for tests/CMakeLists.txt

Any change to this file must preserve these invariants:

1. Every declared test executable has one corresponding CTest registration, unless it is explicitly a non-CTest tool such as the fuzzer.
2. Every registration is protected by the same option gate as its executable.
3. Every ordinary test links the public EventBus target and inherits the C++20 contract.
4. Stress-only configuration does not build the normal suite.
5. Fuzzer configuration is rejected on unsupported toolchains before target generation.
6. Platform-specific tests are gated by actual source/API support.
7. Sanitizer flags are consistent across compilation and linking.
8. CTest names and labels remain stable and documented.
9. No test target changes the production library's public compile definitions or dependencies.
10. The default configuration does not add test-only packages or executables.
11. No test depends on execution order or another test's filesystem artifacts.
12. The file remains declarative and auditable; repeated target setup should be factored into a small local helper only when that improves consistency without hiding target-specific policy.

When adding a test, update the inventory in this README, give it a focused name, specify its gate, label and timeout policy, and ensure its failure mode is visible through CTest. When removing or renaming one, remove stale registrations and update all references in the same change.

## 10. Acceptance criteria

The test build configuration is considered complete only when all of the following can be demonstrated on the supported toolchain matrix:

- Normal tests OFF: no EventBus test executables or CTest entries are generated.
- Normal tests ON: all supported unit/integration targets are generated and discoverable by CTest.
- Stress ON with normal tests OFF: only the concurrency/stress target is generated from this directory.
- Fuzzer ON with supported Clang: the fuzz target is generated with the intended instrumentation and is not run as an ordinary CTest test.
- Unsupported fuzzer/sanitizer combinations fail during configuration with actionable messages.
- Every test executable builds and exits with a meaningful status.
- CTest can select one target, the complete EventBus suite, and the stress-labelled profile.
- Parallel execution does not cause temporary-file, port, or process collisions.
- A failure identifies the responsible test and preserves enough diagnostic information to reproduce it.
- The suite verifies the public EventBus contract rather than private implementation layout.

## 11. Relationship to adjacent documentation

- `../README.md` defines the EventBus product vision, responsibilities, and public behavior.
- `../CMakeLists.txt` owns module options, the production library, sanitizer policy, and inclusion of this directory.
- The repository root `CMakeLists.txt` owns global build policy and the top-level test opt-in.
- Individual test source files own scenario setup, assertions, cleanup, and behavioral evidence.

This README is intentionally scoped to the test-build contract. It must not become a duplicate of the full EventBus architecture or a substitute for API-level documentation.
