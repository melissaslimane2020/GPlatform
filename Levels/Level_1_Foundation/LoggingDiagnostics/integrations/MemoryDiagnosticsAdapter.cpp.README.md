# MemoryDiagnosticsAdapter.cpp — Memory Diagnostics Integration Contract

## 1. Document status and authority

This document defines the intended engineering contract for the translation unit:

`Levels/Level_1_Foundation/LoggingDiagnostics/integrations/MemoryDiagnosticsAdapter.cpp`

It is a normative design and maintenance specification. It describes the behavior, boundaries, guarantees, and verification that this integration unit is expected to provide; it is not a claim that every capability described here is already implemented.

The implementation must remain consistent with:

- `Levels/Level_1_Foundation/LoggingDiagnostics/README.md` — the product-level Runtime Diagnostics vision and cross-platform observability requirements.
- `Levels/Level_1_Foundation/LoggingDiagnostics/include/GPlatform/Diagnostics/Integrations.hpp` — the public declarations for the lightweight diagnostics integration entry points.
- `Levels/Level_1_Foundation/LoggingDiagnostics/include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp` — the owning diagnostics service and metric contracts.
- `Levels/Level_1_Foundation/LoggingDiagnostics/CMakeLists.txt` — the owning build target and dependency boundary.
- `Levels/Level_1_Foundation/MemoryResources/README.md` and the MemoryResources public API — the authoritative source of memory/resource accounting.
- `Levels/Level_1_Foundation/TracingProfiling/include/GPlatform/Diagnostics/Adapters/MemoryMetricsAdapter.hpp` — the existing memory-to-metrics integration point whose responsibilities must not be duplicated.
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` and `Levels/TEST_OWNERSHIP.md` — repository ownership and test-placement rules.

If this document conflicts with a higher-level ownership contract, the ownership contract prevails and this document must be updated.

## 2. Mission

MemoryDiagnosticsAdapter is the narrow integration boundary through which authoritative memory-usage observations become Runtime Diagnostics metrics.

Its mission is to make memory pressure, consumption, peaks, allocation failures, and resource-budget behavior observable in a consistent, low-overhead, privacy-safe form. It must allow operators and developers to correlate memory behavior with application components and runtime events without taking ownership of memory allocation, resource lifetime, or allocator policy.

The adapter is instrumentation glue, not a memory manager, allocator, profiler, leak detector, resource governor, or independent source of memory truth.

## 3. Ownership and architectural boundaries

### 3.1 MemoryResources owns memory truth

Level 1 MemoryResources remains the sole authority for:

- Allocation and deallocation behavior.
- Allocator and arena implementation.
- Resource pools and their capacity.
- Global and category budgets, reservations, and rejection decisions.
- Live allocation and byte accounting.
- Peak usage and allocation-failure accounting.
- Resource and lease lifetime, shutdown barriers, and cleanup.
- The semantics of each memory/resource snapshot.

The adapter must not recalculate these values by walking application objects, estimating scene sizes, counting containers, intercepting arbitrary `new`/ `delete` calls, or maintaining a second allocation registry.

### 3.2 LoggingDiagnostics owns diagnostic publication

LoggingDiagnostics owns the destination diagnostic metric registry and the publication of observations through its public diagnostics contracts. It may name, aggregate, snapshot, and export diagnostic measurements, but it must not become the owner of allocator state or resource-governor policy.

The adapter must not:

- Allocate or free application memory on behalf of MemoryResources.
- Change memory budgets, category quotas, pool sizes, or allocator configuration.
- Retain pointers, references, leases, or reservations into MemoryResources.
- Extend the lifetime of a MemoryManager or resource governor.
- Make allocation decisions based on diagnostic thresholds.
- Block, retry, or alter an allocation because metrics publication failed.
- Add a competing memory manager or duplicate resource accounting model.

### 3.3 TracingProfiling coordination

The repository already contains a `MemoryMetricsAdapter` under TracingProfiling that reads allocator-owned information from `Engine::MemoryManager` and publishes it into that subsystem's metric registry.

The two integrations must have an explicit, non-overlapping responsibility:

- The MemoryResources owner produces authoritative memory measurements.
- The TracingProfiling integration may collect and expose allocator-governor measurements to its own metrics contract.
- MemoryDiagnosticsAdapter publishes the memory observations intentionally supplied to the Runtime Diagnostics integration contract.
- A single source observation must not be counted twice merely because it is visible through more than one diagnostics surface.

Any future unification must use one documented collection path and explicit registry/export ownership. It must not silently create two polling loops, two independent baselines for cumulative counters, or two competing definitions for the same metric.

## 4. Dependency direction

The dependency direction is one-way:

```text
MemoryResources (authoritative allocation/accounting)
        |
        | immutable measurements / neutral scalar values
        v
MemoryDiagnosticsAdapter (this translation unit)
        |
        v
LoggingDiagnostics MetricRegistry / DiagnosticsService
        |
        v
diagnostic snapshots, exporters, viewers and authorized consumers
```

The adapter must depend only on the public diagnostics API needed to publish metrics. It must not include private MemoryResources implementation headers or reach into allocator internals.

If richer memory snapshots are required, the boundary should use a small, stable, value-based integration contract. That contract must avoid transferring ownership and must not force LoggingDiagnostics to depend on MemoryResources implementation types. A higher-level composition component may read the owning MemoryManager snapshot and pass the relevant values into the adapter.

LoggingDiagnostics must not depend on higher architecture levels, editor UI, project internals, renderer internals, or a particular application host to collect or publish these measurements.

## 5. Functional responsibilities

The adapter is expected to provide the following behavior.

### 5.1 Publish current memory usage

It must publish the current authoritative byte count supplied by the owning memory subsystem. The value is a measurement, not an estimate.

The metric must have a stable name and an unambiguous unit. The existing integration vocabulary uses `memory.bytes`; any rename or replacement must be deliberate, documented, and compatible with existing dashboards and exporters.

A current-usage metric is a gauge: it represents the latest observed state and may increase or decrease. It must never be implemented as a monotonically increasing counter.

### 5.2 Support a complete memory observation model

Where the owning MemoryResources API provides the corresponding authoritative values, the diagnostics model should be capable of representing:

| Measurement | Meaning | Metric semantics |
|---|---|---|
| Global used bytes | Current bytes charged to the global resource budget | Gauge |
| Global limit bytes | Configured global budget | Gauge |
| Global peak bytes | Highest observed global usage for the current accounting lifetime | Gauge |
| Category used bytes | Current bytes charged to a named resource category | Gauge, bounded category set |
| Category limit/reserved bytes | Configured category limit and protected quota | Gauge |
| Active reservations | Reservations currently held | Gauge |
| Successful reservations | Cumulative successful reservations | Counter |
| Rejected reservations | Cumulative rejected reservation attempts | Counter |
| Live allocations | Current number of live tracked allocations, when the source defines it | Gauge |
| Allocation failures | Cumulative failed allocation attempts | Counter |
| Allocation/deallocation latency | Measured latency from the owning memory subsystem | Histogram or distribution |

This table defines the desired semantic vocabulary, not permission to fabricate values. A metric must only be published when the authoritative source exposes a value with the same meaning. Missing source data must remain unavailable; it must not be replaced with zero, a guessed value, or a value from an unrelated subsystem.

The adapter should publish the smallest useful set supported by the actual public source contract. It must not create high-cardinality metric names by embedding arbitrary allocation addresses, object identifiers, file paths, project names, or user-controlled labels.

### 5.3 Preserve measurement semantics

- Gauges are set to the latest absolute observation; they are not incremented by the current usage.
- Counters represent cumulative events and must not be reset or decremented by the adapter.
- Counter deltas may only be calculated when the adapter has a well-defined source lifetime, monotonicity guarantee, and reset/restart policy.
- Histograms must preserve the source unit and sampling semantics.
- Byte quantities are bytes, not kilobytes or megabytes disguised by a name.
- Latencies must identify their time unit in the metric name or descriptor.
- A snapshot's timestamp and source lifetime must be preserved by the higher-level contract if temporal interpretation depends on them.

The adapter must not mix global usage, category usage, pool backing storage, and live allocation bytes as though they were interchangeable quantities. Their definitions must be explicit to prevent double counting.

## 6. Public integration contract

The public integration declarations belong in:

`include/GPlatform/Diagnostics/Integrations.hpp`

The implementation belongs in this translation unit. The public header must remain self-contained and must declare only stable integration operations.

The current scalar entry point `RecordMemoryUsage(std::uint64_t bytes)` represents an absolute current-usage observation. Its contract is:

1. The caller supplies an authoritative byte value from the owning memory subsystem.
2. The function publishes that value as the current memory-usage gauge.
3. The function does not take ownership of the source, retain source references, or change allocator state.
4. The function is safe to call from the documented caller threads.
5. A diagnostics subsystem that is unavailable must not cause the caller's memory operation to fail.
6. The unit and metric identity remain stable.

If the integration later needs to accept a richer observation, define a value-type snapshot with explicit fields and units, document its source and lifetime semantics, and add a deliberate public API evolution. Do not overload an ambiguous scalar with several meanings or expose private allocator types through the diagnostics public header.

## 7. Runtime and lifecycle behavior

The adapter is subordinate to the DiagnosticsService lifecycle.

- It must not initialize or shut down DiagnosticsService as a side effect of recording a measurement.
- It must not assume that the service has been initialized merely because the adapter function was called.
- It must not own the singleton service or cache references/pointers to service-owned objects across shutdown.
- It must tolerate repeated observations throughout the service's supported running period.
- It must define a safe, documented behavior for calls before initialization and during/after shutdown.
- It must not resurrect a stopped service or silently reinitialize it.
- Restart behavior must be consistent with the metric registry's documented lifetime and reset semantics.

If the diagnostics service is unavailable, the memory subsystem remains authoritative and continues according to its own result. Metric publication is best-effort unless a stronger contract is explicitly introduced by the owning diagnostics API; it must never become a prerequisite for successful allocation or deallocation.

The adapter must not perform filesystem, network, serialization, UI, or export work in the caller's memory-management path.

## 8. Thread-safety and concurrency

Memory observations may originate from worker threads, the main thread, render-adjacent code, or periodic sampling tasks. The adapter's concurrency contract must therefore be explicit.

- Concurrent calls must not corrupt metric state or introduce data races.
- The adapter must rely on the documented thread-safety of the owning MetricRegistry primitives.
- Any local state, such as a cumulative-counter baseline, must be synchronized and must have a defined reset/restart policy.
- It must not hold an adapter lock while invoking user callbacks or arbitrary external code.
- It must not introduce lock-order dependencies with MemoryManager, allocator, pool, or resource-governor locks.
- It must not call back into MemoryResources while holding a diagnostics lock.
- It must not retain references to mutable source snapshots after the call returns.
- Shutdown races must have a deterministic, non-crashing outcome.

The preferred implementation is stateless publication of immutable values. Local synchronization is justified only when a documented aggregation or counter-delta requirement makes it necessary.

## 9. Performance and backpressure

Memory instrumentation must remain cheaper than the behavior it observes.

The adapter should:

- Perform bounded, constant-time work for the scalar publication path.
- Avoid heap allocations where the metric API permits allocation-free updates.
- Avoid string construction, dynamic label generation, formatting, or exporter work on hot allocation paths.
- Avoid polling the MemoryManager on every allocation or deallocation.
- Avoid scanning allocation tables, pools, categories, or resource registries.
- Avoid synchronous I/O, sleeps, waits, and unbounded retries.
- Avoid unbounded queues or retained sample histories.
- Permit periodic sampling and aggregation to be scheduled outside latency-sensitive allocation operations.
- Respect the diagnostics system's backpressure and failure policy without blocking memory management indefinitely.

The sampling cadence must be selected by the owning composition/runtime layer and should balance visibility with overhead. The adapter must not create its own background thread or timer merely to publish a gauge.

Performance claims require measurements under representative allocation pressure. A low-overhead design is a requirement, not a measured result until benchmarked.

## 10. Failure handling and degraded operation

Diagnostics are auxiliary to memory correctness. Every publication path must fail safely.

- Invalid or unavailable diagnostics state must not crash the process.
- A failed metric lookup or publication must not be converted into a false successful memory operation.
- The adapter must not throw exceptions across a memory-management boundary unless the public contract explicitly permits it; the preferred contract is non-throwing best-effort publication.
- It must not recursively log a diagnostics-publication failure through the same failing diagnostics service.
- It must not attempt a fallback allocation, alternate allocator, or budget change.
- It must not conceal the original MemoryResources allocation failure.
- Any dropped observation must be distinguishable from an authoritative zero usage value where the public metrics contract supports that distinction.

If a future API returns a status, that status describes publication only. It must not be confused with the success or failure of the allocation operation that produced the measurement.

## 11. Metric naming, cardinality and compatibility

Metric names must be stable, documented, and consistent with the diagnostics naming convention.

Recommended semantic namespace:

- `memory.bytes` — current usage in bytes, if retained as the compatibility name.
- `memory.limit_bytes` — configured global limit.
- `memory.peak_bytes` — peak global usage.
- `memory.allocations.live` — current live allocation count.
- `memory.allocations.failures` — cumulative failed allocation count.
- `memory.reservations.active` — current active reservation count.
- `memory.reservations.total` — cumulative successful reservation count.
- `memory.reservations.rejected` — cumulative rejected reservation count.
- `memory.allocation.latency_ns` and `memory.deallocation.latency_ns` — latency distributions, only when the source provides those measurements.

Names are illustrative contract vocabulary; the final published names must be registered and documented consistently across all metric producers and exporters.

Metric labels must be bounded and drawn from an approved category vocabulary. Never use raw pointers, arbitrary resource names, filenames, project paths, user IDs, or other unbounded/user-sensitive values as labels.

Changing a metric's unit, aggregation, reset behavior, or meaning is a compatibility change even if its string name remains unchanged. Introduce a deliberate migration or versioned metric rather than silently redefining it.

## 12. Security and privacy

Memory diagnostics must report resource behavior without exposing memory contents.

The adapter must never:

- Read or serialize allocated memory contents.
- Publish pointer values, raw addresses, allocator metadata that reveals memory layout, or stack contents.
- Include secrets, credentials, project content, asset paths, usernames, or personal data in metric labels.
- Dump allocation records or leak lists into ordinary metrics.
- Treat arbitrary category names as safe labels without validation and cardinality controls.
- Export diagnostic observations to a remote destination directly.

The adapter should publish aggregate numeric measurements and only the minimum approved categorical dimensions. Any richer diagnostic event must pass through the normal redaction, access-control, retention, and export policies of the owning diagnostics subsystem.

## 13. Build, packaging and source ownership

This translation unit is compiled by the `GPlatformDiagnostics` target declared in the LoggingDiagnostics CMake configuration.

Requirements:

- Keep the implementation in the LoggingDiagnostics owner directory.
- Keep stable declarations in the owner's public integration header.
- Do not add a second implementation to MemoryResources, TracingProfiling, or a higher-level consumer.
- Do not introduce a dependency from LoggingDiagnostics to a higher architecture level.
- Do not add a dependency on private headers or implementation details of MemoryResources.
- Preserve the public C++ standard and compiler-warning policy of the owning target.
- Ensure the public declaration and implementation remain synchronized.
- Keep install/export behavior consistent with the owning target; private implementation details must not leak into the installed public interface.

Any change to the public signature, metric contract, or dependency graph must be reflected in the owning CMake target, public declarations, tests, and relevant system documentation.

## 14. Required verification

The existence of this adapter or its compilation is not proof that memory diagnostics are correct. Verification must establish the data path and the semantics.

### 14.1 Unit and contract tests

Tests should cover:

- An absolute usage observation updates the gauge to the supplied value.
- A later smaller observation replaces the gauge rather than accumulating.
- A zero-byte observation is represented as zero, not treated as a missing sample.
- Large values are converted without unintended integer truncation.
- Metric names and units remain stable.
- Concurrent observations do not produce data races or corrupted state.
- Calls made when DiagnosticsService is unavailable follow the documented safe behavior.
- Repeated initialization/shutdown and supported restart sequences do not leave stale metric handles or baselines.
- A metric publication failure does not change the result of an allocation/deallocation operation.
- Cumulative counters are not double-counted across repeated refreshes or service restarts.
- Bounded category labels cannot create unbounded registry growth.
- No pointer, memory content, path, or secret is exposed.

### 14.2 Integration tests

The integration path must prove that:

1. A real MemoryResources owner produces the authoritative snapshot or scalar measurement.
2. The measurement reaches this adapter through the declared public boundary.
3. The DiagnosticsService metric snapshot contains the expected value and semantics.
4. A memory allocation/deallocation or reservation lifecycle changes the observed values as expected.
5. Shutdown and restart do not cause use-after-free, stale references, or counter discontinuities.
6. Failure of diagnostics publication does not prevent MemoryResources from operating correctly.

Integration tests must live with the owning orchestration boundary and be labelled as integration tests. MemoryResources unit tests remain owned by MemoryResources; LoggingDiagnostics unit tests remain owned by LoggingDiagnostics.

### 14.3 Concurrency, stress and performance

Where supported by the environment, verification should include:

- ThreadSanitizer or an equivalent race detector for concurrent metric publication.
- AddressSanitizer/UndefinedBehaviorSanitizer for lifetime and invalid-state checks.
- Stress tests with concurrent allocations, deallocations, and metric refreshes.
- Benchmarks comparing memory operations with instrumentation enabled and disabled.
- A bounded-overhead assertion for the publication path.
- Shutdown under active sampling and concurrent callers.

A test is only considered passed when it has actually been executed and its result recorded. Tests that exist but were not run must be reported as not run.

## 15. Observability of the observability path

The integration should make its own limitations diagnosable without recursively depending on the same metric path.

Where the diagnostics framework supports it, expose bounded evidence for:

- Number of accepted memory observations.
- Number of dropped/unavailable observations.
- Last successful observation time.
- Source availability or snapshot validity.
- Sampling interval and source lifetime, when needed to interpret the data.

These signals must not recursively emit through the failing metric operation. They must also distinguish "no sample has been received" from "the measured usage is zero".

## 16. Acceptance criteria

The MemoryDiagnosticsAdapter contract is satisfied only when all applicable criteria are true:

1. MemoryResources remains the sole source of memory/resource accounting truth.
2. The adapter publishes only authoritative values with explicit units and semantics.
3. Current usage is represented as a gauge and cumulative events as counters.
4. The adapter does not allocate, free, govern, or retain memory resources.
5. LoggingDiagnostics remains independent of private MemoryResources implementation details.
6. TracingProfiling and LoggingDiagnostics do not duplicate collection or count the same source event twice.
7. Calls are safe under the documented threading and DiagnosticsService lifecycle.
8. Diagnostics unavailability cannot disrupt allocation, deallocation, or resource cleanup.
9. Work is bounded and does not introduce I/O, unbounded retries, or a new polling thread.
10. Metrics are low-cardinality, privacy-safe, and compatible across exporters.
11. Unit, contract, integration, concurrency, and performance evidence is available at the owning test boundaries.
12. Public API, build registration, package exports, and documentation agree.
13. Every claim about behavior or verification is backed by observable evidence.

## 17. Non-goals

This translation unit is not responsible for:

- Allocator implementation or allocation policy.
- Memory budget configuration or enforcement.
- Leak detection or leak remediation.
- Heap snapshots or memory-content inspection.
- Object/scene/asset size estimation.
- GPU memory accounting unless an authoritative GPU-resource owner supplies a separate, clearly named measurement contract.
- Sampling policy scheduling or background-thread ownership.
- Trace/span creation or detailed CPU profiling.
- Diagnostic UI, dashboards, export transport, or remote telemetry.
- Cross-level runtime lifecycle orchestration.

These responsibilities remain with their canonical owners.

## 18. Maintenance rule

When changing this translation unit:

1. Re-read the current MemoryResources public contract and the LoggingDiagnostics metric API.
2. Trace the actual producer and consumer path; do not infer integration from filenames or CMake registration.
3. Check the TracingProfiling memory adapter for overlap before adding metrics or counters.
4. Update the public integration declarations if the contract changes.
5. Add tests at the correct owning boundary.
6. Review units, monotonicity, reset semantics, cardinality, privacy, thread safety, and shutdown behavior.
7. Verify that the CMake target and installed package remain correct.
8. Update this document whenever the intended contract changes.
9. Report implemented, integrated, tested, verified, and not-run capabilities separately.

**Core principle:** MemoryResources measures and governs memory; MemoryDiagnosticsAdapter communicates trusted measurements to Runtime Diagnostics. Observability must explain memory behavior without becoming part of the memory-management critical path.
