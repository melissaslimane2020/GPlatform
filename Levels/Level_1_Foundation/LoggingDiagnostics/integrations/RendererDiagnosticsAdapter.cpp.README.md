# RendererDiagnosticsAdapter.cpp — Renderer Diagnostics Integration Contract

**Owning module:** Level 1 — Foundation / LoggingDiagnostics  
**Source file:** `integrations/RendererDiagnosticsAdapter.cpp`  
**Companion public contract:** `include/GPlatform/Diagnostics/Integrations.hpp`  
**Primary diagnostics API:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
**Build target:** `GPlatformDiagnostics` (`GPlatform::Diagnostics`)  
**Language level:** C++20  
**Document type:** Target-state engineering specification

---

## 1. Purpose of this document

This document defines what `RendererDiagnosticsAdapter.cpp` is required to be as a production-quality integration boundary. It is a design contract for the responsibility, behavior, invariants, error handling, performance characteristics, dependency direction, and verification of this translation unit.

It is deliberately not a line-by-line description of the current implementation and does not treat the current implementation as the design limit. The intended contract below is the standard against which the file, its public declarations, its callers, and its tests should be evolved.

A distinction is essential:

- **Target contract** describes the behavior and quality that the adapter is required to provide.
- **Implemented behavior** is established only by executable source and verified integration paths.
- A documented target is not proof that the target has already been implemented, connected to a live renderer, or tested on a graphics device.

The adapter must remain a small, explicit bridge between renderer-owned measurements and Foundation-owned diagnostics facilities. It must not become a second renderer, profiler, metrics registry, render scheduler, device manager, or runtime lifecycle owner.

## 2. Executive definition

`RendererDiagnosticsAdapter.cpp` is the Level 1 integration translation unit responsible for accepting renderer measurements that have already been produced by an owning rendering component and publishing those measurements into the canonical GPlatform diagnostics service.

Its central responsibilities are:

1. Accept well-defined renderer observations through a stable integration API.
2. Validate measurement values and their units before publishing them.
3. Map each observation to a stable, documented diagnostics metric name and metric type.
4. Record observations through the canonical `DiagnosticsService::Metrics()` registry.
5. Keep instrumentation best-effort and non-disruptive to rendering.
6. Preserve strict dependency direction: Foundation consumes renderer-neutral values and does not depend on Level 5 graphics implementations.
7. Provide a testable seam so metric naming, validation, and publication can be verified without a physical GPU.

The adapter is not responsible for measuring GPU execution itself. It is not responsible for deciding when a frame or render pass begins or ends. It is not responsible for creating a D3D device, reading device state, polling GPU queries, handling device loss, or owning the renderer's frame lifecycle. Those responsibilities belong to Level 5 renderer/profiling components.

## 3. Architectural placement and ownership

### 3.1 Foundation owns diagnostics publication

The owning module is:

`Levels/Level_1_Foundation/LoggingDiagnostics`

The translation unit is compiled into `GPlatformDiagnostics`. The Foundation diagnostics service owns the canonical metric registry and the semantics of metric publication.

The adapter therefore owns only the translation from renderer observations into that registry. It does not own the source measurements, the renderer's internal state, or the lifetime of rendering resources.

### 3.2 Rendering owns renderer facts

Level 5 owns graphics-specific implementation and the mechanisms that can establish renderer facts, including:

- renderer initialization and readiness;
- frame submission and presentation;
- render-core and graphics-device state;
- device-loss and recovery transitions;
- render graph execution and pass boundaries;
- CPU-side renderer timing;
- GPU timestamp query collection and interpretation;
- renderer resource and asset-resolution outcomes.

A Foundation adapter must not infer these facts from unrelated signals. It may publish a value only when the owning renderer or profiler has measured or authoritatively reported it.

### 3.3 The dependency direction is non-negotiable

The intended dependency direction is:

```text
Level 5 renderer / GPU profiler
        |
        | renderer-neutral observations
        v
Level 1 Integrations API
        |
        v
RendererDiagnosticsAdapter.cpp
        |
        v
DiagnosticsService -> MetricRegistry -> Counter / Gauge / Histogram
```

The adapter must not include or link against:

- `D3D11RenderCore.hpp`;
- `D3D11RuntimeRenderer.hpp`;
- `D3D11SceneRenderer.hpp`;
- Direct3D, DXGI, Vulkan, OpenGL, or platform graphics headers;
- Level 5 GPU profiler implementation headers;
- editor UI, player host, or Level 6 runtime lifecycle headers.

The Level 1 `GPlatformDiagnostics` target is a Foundation service. Adding a dependency from it to a higher-level renderer would invert the architecture and risk a dependency cycle. Graphics-specific integrations must call the Foundation-facing API from their owning targets; they must not force Foundation to discover or control graphics implementations.

### 3.4 Relationship to other adapters

The renderer adapter follows the same broad integration pattern as the neighboring runtime, scene, memory, event, project, and plugin diagnostics adapters: accept a domain observation and publish it into the shared diagnostics service.

It must nevertheless retain renderer-specific semantics. It must not reuse another subsystem's metric name, reinterpret memory or frame metrics as renderer metrics, or duplicate an existing owner’s source of truth.

The separate `RendererSubsystemAdapter` in the DependencyGraph subsystem has a different purpose: it publishes renderer and asset-dependency topology into dependency-graph snapshots. It is not the owner of renderer metrics and must not be treated as an alternate implementation of this adapter.

## 4. Responsibility boundaries

### 4.1 What this translation unit must do

- Provide the implementation for renderer-facing functions declared by the Foundation integrations API.
- Reject invalid measurement values before they enter a metric.
- Preserve the documented unit and meaning of each metric.
- Use only the canonical diagnostics registry.
- Avoid changing renderer behavior, timing, or lifecycle.
- Be safe when called from the renderer's permitted calling threads.
- Avoid unbounded allocations, blocking I/O, graphics API calls, and expensive formatting in hot paths.
- Preserve source compatibility for established integration declarations unless a deliberate API migration is approved.

### 4.2 What it must not do

The adapter must not:

- perform the timing measurement that belongs around the renderer operation;
- call `Render()`, `BeginFrame()`, `Present()`, `Resize()`, `Shutdown()`, or device-recovery functions;
- create, own, retain, or inspect graphics devices, contexts, swap chains, textures, buffers, or query objects;
- poll GPU queries or synchronously wait for the GPU;
- enumerate render passes by inspecting private renderer state;
- infer GPU time from CPU elapsed time;
- infer frame rate from a single CPU timing sample;
- report fabricated values when a metric is unavailable;
- own frame indices, frame scheduling, scene state, or renderer readiness;
- initialize or shut down the global diagnostics service on behalf of the renderer;
- configure sinks, files, log retention, exporters, alerts, or telemetry transport;
- create a private metric registry or a parallel logging pipeline;
- introduce a Level 5 dependency into the Foundation diagnostics target.

These exclusions preserve a clear boundary: the renderer measures and owns renderer facts; Foundation stores and exposes diagnostic observations.

## 5. Public integration contract

### 5.1 Canonical declaration

The renderer-facing integration declaration belongs in:

`include/GPlatform/Diagnostics/Integrations.hpp`

The implementation must match that declaration exactly in namespace, spelling, parameter type, return type, and exception contract. The declaration and implementation are one API and must be changed together.

The existing CPU timing concept is:

```cpp
namespace GPlatform::Diagnostics::Integrations {
    void RecordRendererCpuMilliseconds(double milliseconds);
}
```

This function is a publication endpoint. It receives a measurement; it does not start or stop a timer.

### 5.2 Call-site responsibility

The Level 5 caller must measure the intended CPU interval using a monotonic clock, such as `std::chrono::steady_clock`, and pass the resulting elapsed duration in milliseconds.

The caller must define the interval consistently. For a frame-level metric, the interval should represent the documented CPU-side renderer frame work and must be recorded once per completed measured frame. It must not sometimes represent the entire application frame, sometimes a render pass, and sometimes GPU execution.

If pass-level timings are required, they must use separately named metrics with explicit pass identity and cardinality rules. They must not be mixed into the frame-level series.

### 5.3 Unit and validity

The `renderer.cpu_ms` observation is expressed in **milliseconds**.

A valid sample must be:

- finite;
- greater than or equal to zero;
- measured from a monotonic clock;
- associated with the documented measurement interval;
- expressed in milliseconds, not ticks, microseconds, seconds, or a percentage.

NaN, positive or negative infinity, and negative durations must be rejected. The Foundation histogram implementation accepts finite negative values, so unit-specific non-negativity validation belongs at this adapter boundary rather than being assumed from the generic metric primitive.

A zero duration is a valid numeric observation, although the caller should avoid producing zero as a substitute for a failed measurement.

### 5.4 Stable metric identity

The established metric identity is:

| Metric | Type | Unit | Meaning |
|---|---|---|---|
| `renderer.cpu_ms` | Histogram | ms | CPU-side time for the documented renderer measurement interval |

Metric names are part of the diagnostics data contract. They must be stable, documented, and consistent across producers. Renaming a metric or changing its meaning is a schema change, not a harmless local refactor.

The metric registry's Prometheus text exporter normalizes punctuation in names. Consumers must therefore treat the canonical registry name as the source identity and account for exporter normalization at the export boundary.

### 5.5 Additional metrics require explicit contracts

A future extension may publish further renderer measurements, but each new metric must have an explicit owner, type, unit, sampling frequency, validity rule, cardinality limit, and compatibility policy before it is added.

Potential future observations include:

| Candidate metric | Required source | Required semantics |
|---|---|---|
| Renderer CPU frame time | Renderer frame orchestration | CPU wall-clock interval, milliseconds |
| GPU frame time | Level 5 GPU profiler | GPU timestamp duration, milliseconds; never inferred from CPU time |
| Render-pass CPU time | Render graph / renderer | One sample per named pass, with bounded pass identity |
| Render-pass GPU time | GPU profiler | Completed timestamp-query result for a named pass |
| Presented frame count | Presentation owner | Count only actual successful presentation events |
| Skipped or failed frame count | Renderer | Distinguish explicit skip reasons from device or rendering failures |
| Device-loss count | Render core | Count authoritative device-loss transitions, not repeated observations of one state |
| Device-recovery count | Render core | Count successful recovery completions |
| Asset-resolution failures | Runtime asset resolver | Count failed dependency resolutions with bounded, non-sensitive classification |

These are design candidates, not a claim that the current public API already exposes them. Adding them requires coordinated public declarations, implementation, caller integration, metric-contract documentation, tests, and build ownership review.

Do not encode unbounded identifiers such as arbitrary asset paths, user-provided scene names, shader source, or device strings as metric labels. High-cardinality data belongs in appropriately redacted diagnostic events or traces, not in metric identity.

## 6. Metrics publication and service interaction

### 6.1 Canonical service

The adapter must publish through:

```cpp
DiagnosticsService::Instance().Metrics()
```

The metrics registry is the single Foundation-owned destination. A renderer integration must not instantiate its own `MetricRegistry`, cache an unrelated registry, or write a second copy of the same metric into an independent store.

### 6.2 Histogram semantics

A histogram is appropriate for elapsed-time observations because it retains a sample count, sum, minimum, maximum, and bounded sample storage.

The adapter must use the histogram associated with the stable metric key and submit one valid observation per defined measurement interval.

The generic `MetricRegistry::Snapshot()` currently exposes histogram count and sum in its scalar metric snapshot. A consumer must not assume that this scalar snapshot automatically contains histogram percentiles or bucket distributions. If percentile or bucket export is required, that must be designed and implemented in the owning metrics/export contract.

### 6.3 Initialization and shutdown

The adapter must not call `DiagnosticsService::Initialize()` or `Shutdown()`. Those operations belong to application/service composition.

The metrics registry is a member of the process-wide diagnostics service and is distinct from the logger's start/stop lifecycle. The adapter must not require a logging sink merely to publish a metric.

The application is responsible for ensuring that diagnostics data is collected or exported at the appropriate point in its lifecycle. The adapter must not retain a reference to a service object beyond the service's process lifetime or create a competing lifetime model.

### 6.4 Thread safety

The generic registry protects metric lookup and histogram observation with internal synchronization. The adapter must preserve that contract and must not add unsynchronized mutable global state.

Callers may report from a render thread or another explicitly permitted producer thread. The adapter must not assume that it is called only from the UI thread.

If future optimization introduces cached metric handles, their initialization, publication, lifetime, and shutdown behavior must be explicitly synchronized. No cache may outlive the registry it references.

## 7. Performance and real-time behavior

Rendering is a latency-sensitive subsystem. Diagnostic instrumentation must not become a source of frame-time instability.

The target behavior is:

1. No synchronous file, console, network, or exporter I/O.
2. No waits for GPU completion.
3. No graphics API calls.
4. No renderer locks acquired by the Foundation adapter.
5. No unbounded queues, vectors, maps, or label creation in a per-frame path.
6. No expensive string formatting or stack walking.
7. No dynamic metric names derived from user-controlled or unbounded data.
8. No retries with unbounded duration.
9. No blocking on diagnostics shutdown from the render thread.
10. No instrumentation failure may change the success/failure result of rendering.

Metric lookup may involve registry synchronization and first-use allocation. Therefore metric handles should be created during an appropriate non-critical initialization phase if the implementation evolves to support pre-registration. Such pre-registration must not make the adapter responsible for owning the service lifecycle.

The adapter's overhead must be measured under realistic frame rates and concurrent producers. A claim that it is zero-cost or real-time safe requires benchmark evidence; it must not be inferred from the small size of the source file.

## 8. Failure isolation and exception policy

Diagnostics is ancillary to the rendering operation. A failure while recording a metric must not cause a frame to fail, prevent presentation, terminate a `noexcept` renderer call, or escape into a graphics callback.

The implementation contract must therefore define a non-disruptive failure policy:

- invalid numeric input is discarded;
- allocation or registry-publication failures are contained at the adapter boundary;
- no exception may cross into a renderer callback whose contract is `noexcept`;
- the adapter must not convert a failed render into a successful render or vice versa;
- the adapter must not recursively report its own publication failure through the same failing metric path;
- any future dropped-observation accounting must be bounded, thread-safe, and must not create an unbounded recursive diagnostics path.

The exact public failure-reporting shape must be coordinated with `Integrations.hpp`. If the established API remains `void`, callers must treat publication as best-effort and must not interpret the call as proof that a sample was persisted or exported. A future result-returning API requires a deliberate compatibility review.

## 9. CPU and GPU timing must remain distinct

This distinction is critical.

- **CPU renderer time** measures CPU-side work performed by the renderer on the calling thread or explicitly defined CPU worker scope.
- **GPU time** measures execution on the graphics device and requires valid GPU timestamp-query results.
- **Frame presentation time** measures a presentation-related interval and may include waiting or synchronization depending on the measurement point.
- **Application frame time** includes work beyond the renderer and belongs to the owning runtime/frame pipeline.

These values are not interchangeable. In particular:

- CPU time is not GPU time.
- CPU submission duration is not GPU completion duration.
- VSync wait is not pure GPU execution time.
- A frame skipped before rendering is not a zero-millisecond rendered frame.
- A failed or unavailable GPU query is not a zero-millisecond GPU frame.

Level 5's GPU profiler owns D3D11 timestamp queries, render-thread affinity, buffered query slots, polling, and GPU frame/pass snapshots. The Foundation adapter must consume only completed, validated, renderer-neutral observations when a GPU metric integration is deliberately added. It must never duplicate query management.

## 10. Lifecycle and renderer state

The adapter is stateless with respect to renderer lifecycle. It must not maintain a second representation of:

- initialized or ready state;
- active frame or pass;
- current device generation;
- device-lost state;
- swap-chain dimensions;
- active scene or camera;
- asset resolver state;
- renderer shutdown or recovery state.

Those values are owned by the renderer. If a future diagnostic event needs one of them, the owning renderer must pass a bounded, immutable observation or event value through a declared contract.

The adapter must not hold raw pointers or references to renderer objects. It must not retain D3D interfaces or callback closures into renderer-owned objects.

## 11. Privacy, security, and data minimization

Numeric renderer timings generally do not require user content. The adapter should publish the minimum information needed for operational analysis.

It must not emit:

- scene contents or serialized scene data;
- project file paths;
- asset file paths or user directory names;
- shader source or material contents;
- access tokens, credentials, or license material;
- personally identifying values;
- arbitrary user-provided labels;
- raw device or driver strings unless a separate, reviewed diagnostic event contract explicitly permits them.

Metric names must be fixed by code and reviewed as part of the public diagnostics schema. Any future renderer error event must use bounded classifications and the platform's redaction/privacy rules.

## 12. Build, packaging, and platform constraints

### 12.1 Source registration

The translation unit belongs to the `GPlatformDiagnostics` source list in:

`Levels/Level_1_Foundation/LoggingDiagnostics/CMakeLists.txt`

It must remain part of the owning Foundation library rather than being compiled ad hoc by a renderer executable.

### 12.2 Public include boundary

The public declaration belongs to the installed Foundation integrations headers. The implementation may include the canonical diagnostics API, but must not require renderer public headers to compile.

### 12.3 Cross-platform Foundation

The Foundation diagnostics target is intentionally generic and can be consumed independently of a particular graphics backend. Renderer instrumentation must therefore remain compilable on configurations where D3D11 is unavailable or not built.

A platform-specific renderer may choose to call the adapter only on its supported platform. That platform guard belongs in the renderer-owned caller or its target configuration, not as a graphics dependency injected into Foundation.

### 12.4 Build hygiene

Any change to this translation unit must preserve:

- C++20 compatibility;
- the target's existing warning policy;
- exported symbol and shared-library visibility conventions;
- the install/export package contract;
- the separation between Foundation diagnostics and higher-level renderer targets.

Do not add a new library dependency merely to record a scalar metric.

## 13. Testing and acceptance requirements

A production-quality adapter must be tested at the boundary where renderer-neutral measurements become diagnostics metrics. Tests should not require a physical GPU merely to validate Foundation metric publication.

### 13.1 Unit tests

The unit suite should verify:

- the declared integration function links from a consumer translation unit;
- a valid CPU timing observation creates or updates the expected histogram;
- the canonical key is exactly `renderer.cpu_ms`;
- the value is interpreted as milliseconds;
- each valid call contributes exactly one observation;
- zero is handled according to the documented validity rule;
- negative values are rejected;
- NaN and positive/negative infinity are rejected;
- invalid observations do not alter count, sum, minimum, maximum, or stored samples;
- repeated calls aggregate into the same metric rather than creating duplicate names;
- concurrent calls do not corrupt registry or histogram state;
- the adapter does not require logger initialization to access the metric registry;
- a diagnostics publication failure cannot escape into a renderer `noexcept` call path.

Tests must isolate or reset metric state where possible so that results do not depend on execution order or unrelated tests.

### 13.2 Integration tests

A renderer integration test should establish the real data path:

1. the renderer-owned code measures a documented CPU interval;
2. the owning caller invokes the Foundation integration API;
3. the canonical diagnostics registry receives the observation;
4. a diagnostics snapshot exposes the expected metric;
5. renderer behavior remains unchanged when diagnostics are disabled, unavailable, or unable to accept an observation.

A test that calls the adapter directly proves only the Foundation publication boundary. It does not prove that the live renderer calls the adapter.

### 13.3 Performance and concurrency tests

The test strategy should include:

- sustained per-frame observation at representative frame rates;
- multiple concurrent producers where the caller contract permits them;
- bounded memory behavior over long runs;
- contention measurement on the metric registry and histogram;
- measurement of added CPU overhead and frame-time variance;
- shutdown and restart sequencing around active metric producers.

Performance thresholds must be recorded with hardware, compiler, build configuration, and test methodology. Do not invent universal latency limits without workload evidence.

### 13.4 Platform and package tests

Because Foundation must remain graphics-backend independent, tests should include:

- a Foundation-only compile/link consumer;
- supported non-D3D11 compilation configurations;
- shared and static library visibility where supported;
- install-tree include and link validation;
- Windows/MSVC compilation for the actual renderer caller;
- renderer integration tests on the supported graphics backend.

The existence of a test source file is not evidence that it has been executed. Build, unit, integration, performance, and device validation must be reported separately.

## 14. Observability schema and compatibility governance

Every metric added by this adapter must have:

- a canonical name;
- a precise description;
- a metric type;
- a unit;
- a measurement interval;
- an authoritative producer;
- an aggregation interpretation;
- a validity and missing-data policy;
- a cardinality bound;
- a privacy classification;
- a compatibility and deprecation policy;
- a test that verifies the contract.

Existing metric names must not silently change meaning. If a measurement changes from renderer CPU frame time to pass-level CPU time, it requires a new metric identity or an explicitly versioned migration.

Missing measurements must remain missing. Do not publish fabricated zeroes to make dashboards appear complete. If a backend cannot provide GPU timings, the absence must be represented as unavailable rather than as a measured zero.

## 15. Integration sequence expected from an owning renderer

A correctly integrated renderer should follow this conceptual sequence:

1. The renderer reaches a well-defined measurement boundary.
2. It captures a monotonic start timestamp.
3. It performs the renderer-owned CPU work.
4. It captures the end timestamp.
5. It computes a finite, non-negative duration in milliseconds.
6. It submits the duration to the Foundation adapter.
7. It continues normal rendering and presentation regardless of whether diagnostics accepts the observation.

For GPU measurements, the sequence is different: Level 5 records timestamp queries, later polls completed results without stalling the GPU, validates disjoint/frequency/timestamp conditions, and then publishes a completed observation through an explicit renderer-neutral contract. The Foundation adapter must never try to reconstruct this process.

## 16. Operational interpretation

The `renderer.cpu_ms` series is intended to help answer questions such as:

- Is CPU-side renderer work increasing over time?
- Did a renderer change increase CPU cost per measured frame?
- Are there outlier CPU frames that correlate with asset or scene activity?
- Does renderer CPU cost differ between representative workloads?

It cannot, by itself, answer:

- How long the GPU executed commands;
- whether a frame was actually displayed;
- whether VSync or the compositor delayed presentation;
- total application frame time;
- whether a particular GPU resource caused a stall;
- whether the renderer is healthy or device-lost.

Those questions require additional authoritative measurements and must not be inferred from this one histogram.

## 17. Definition of done

The adapter is ready for production integration only when all of the following are true:

- [ ] Its responsibility remains limited to renderer-to-Foundation diagnostics publication.
- [ ] Its public declarations and implementation are synchronized.
- [ ] Metric names, units, types, and sampling semantics are documented and stable.
- [ ] Invalid values are rejected before publication.
- [ ] The adapter does not depend on graphics APIs or higher-level renderer headers.
- [ ] Metric publication is thread-safe under the documented producer model.
- [ ] Instrumentation is non-blocking with respect to rendering and performs no I/O.
- [ ] Diagnostic failures cannot alter renderer outcomes or escape into `noexcept` render paths.
- [ ] CPU, GPU, presentation, and application-frame timings remain semantically distinct.
- [ ] The real renderer caller is wired through an explicit integration path.
- [ ] Unit and integration tests prove both publication and the real caller path.
- [ ] Performance overhead and long-running memory behavior are measured.
- [ ] Foundation-only and supported platform builds preserve the dependency boundary.
- [ ] Installation/export and shared-library behavior are validated.
- [ ] Documentation clearly distinguishes implemented behavior from planned extensions.

A file that compiles but has no real renderer caller is not an integrated renderer diagnostics feature. A metric that appears in a snapshot is not proof of GPU timing. A passing unit test is not proof of device-level correctness.

## 18. Related source-of-truth files

The following files define the architectural and technical contracts that must remain consistent with this translation unit:

| File | Relationship |
|---|---|
| `include/GPlatform/Diagnostics/Integrations.hpp` | Public declarations for domain integration functions |
| `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp` | `DiagnosticsService`, `MetricRegistry`, `Histogram`, and metric data contracts |
| `src/Metrics/Metrics.cpp` | Registry lookup, histogram observation, and metric snapshot behavior |
| `src/Core/DiagnosticsService.cpp` | Process-wide service and lifecycle behavior |
| `LoggingDiagnostics/CMakeLists.txt` | Foundation target ownership, source registration, include paths, and packaging |
| `LoggingDiagnostics/README.md` | Overall Runtime Diagnostics vision and cross-platform diagnostics ownership |
| `integrations/RuntimeDiagnosticsAdapter.cpp` | Neighboring runtime integration pattern |
| `integrations/SceneDiagnosticsAdapter.cpp` | Neighboring scene integration pattern |
| `integrations/EventsDiagnosticsAdapter.cpp` | Event integration and middleware instrumentation pattern |
| `Level_5_Rendering_and_3D_Engine/RuntimeRenderer/include/GPlatform/Renderer/D3D11RuntimeRenderer.hpp` | Renderer-owned public lifecycle and rendering surface |
| `Level_5_Rendering_and_3D_Engine/RuntimeRenderer/src/Renderer/D3D11RuntimeRenderer.cpp` | Renderer-owned initialization, frame execution, and presentation path |
| `Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/include/GPlatform/Renderer/D3D11RenderCore.hpp` | Device, swap-chain, readiness, and device-loss ownership |
| `Level_5_Rendering_and_3D_Engine/Diagnostics/Profiling/GpuProfiler.cpp` | GPU timestamp-query collection and asynchronous result publication |
| `Level_1_Foundation/DependencyGraph/Subsystems/integrations/RendererSubsystemAdapter.cpp` | Separate renderer dependency-graph integration; not a metrics adapter |

This list is a navigation aid, not an exhaustive inventory of every repository dependency.

## 19. Final engineering rule

**The renderer owns the measurement; Foundation owns the diagnostic record.**

`RendererDiagnosticsAdapter.cpp` must remain the narrow, dependable boundary between those two responsibilities. It must publish accurate, validated, stable, privacy-conscious observations with negligible and measured overhead, while preserving the renderer's lifecycle, graphics ownership, performance, and failure semantics.
