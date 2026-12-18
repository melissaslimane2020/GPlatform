# Tracing & Profiling implementation status

This document distinguishes code that exists from capabilities that remain unavailable. A source change or a registered test is not evidence that the project builds or that the test passes; build/runtime verification must be performed in a configured Windows toolchain.

## Implemented in the current source

- A single public GPlatform::Diagnostics contract header now defines TraceId, TraceContext, Span, Tracer, SpanScope, Profiler, ProfileScope and the exporter interface.
- Public export visibility macros are owned by this module.
- Trace IDs are generated as 128-bit hexadecimal identifiers. Span completion is guarded by shared atomic state, preventing duplicate completion even when the same span is presented to multiple recorder instances.
- The Tracer retains a bounded circular history and exposes overwrite accounting.
- Thread-local context capture/restore and BindTraceContext support propagation into asynchronous callables. The JobSystem adapter captures context at Submit and restores it on the worker. EventBus EventContext carries trace/span identity and middleware restores it for synchronous and queued dispatch.
- CPU scoped timing aggregates call count, total/min/max and rolling P50/P90/P95/P99 estimates. Per-name history and metric-name cardinality are bounded.
- Metrics provide atomic counters, atomic gauges, bounded registry cardinality and finite-bucket histograms with explicit overflow-bucket quantile behavior.
- Telemetry uses a preallocated bounded ring, event byte limits, validation counters and both wall-clock and monotonic timestamps.
- MemoryMetricsAdapter reads actual Engine::MemoryManager governor snapshots (live/limit/peak bytes and cumulative reservations/rejections); it does not infer allocator usage from scene estimates.
- The canonical GPlatform::Diagnostics ChromeTraceExporter emits completed spans with trace/span identity and JSON escaping. The legacy Engine Trace serializer also escapes JSON control characters and clamps invalid negative durations to zero.
- Continuous performance analysis avoids infinite ratios for zero baselines, emits schema-versioned CSV with RFC-style quote escaping, and accepts a caller-supplied matched environment fingerprint.
- SceneProfiler reuses a bounded percentile scratch buffer, uses nth_element for P95, and labels its memory estimate as scene-owned CPU bytes while retaining the old field as a compatibility alias.
- A CTest contract executable is registered when GPLATFORM_BUILD_TESTS is enabled. It covers API headers, lifecycle, context propagation, JobSystem/EventBus/MemoryResources adapters, bounded retention, telemetry, metrics and exporter escaping.
- `Runtime::FrameExecutionPipeline` now records canonical nested spans for the frame, input, update, optional parallel-task phase, fixed-step simulation and render; the frame pipeline exposes its bounded trace recorder for inspection.
- `GameRuntime` delegates `TickFrame` through `GameSessionController::AdvanceFrame` into `FrameExecutionPipeline::Execute`; lifecycle spans now cover runtime initialize/project/scene load/start/tick/stop/shutdown and session start/advance/stop. The session and facade expose the same pipeline-owned tracer.
- `RuntimeTaskCoordinator::Execute` accepts an optional task wrapper. The frame pipeline uses it to bind the active trace context before worker submission and record a child span per runtime task; the worker context is restored after each task.
- The GameSessionController public header now has a stable module-owned include path and is included in the runtime target's build/install interface.
- Runtime API contract tests now exercise facade-to-session-to-frame delegation, task execution on a worker, parent trace identity, and worker context cleanup. These are registered assertions, not verified test results.

## Not yet implemented / not claimed

- No native OS CPU stack-sampling backend is implemented. Scoped CPU timing is not sampling.
- No GPU timestamp-query or GPU-memory backend is implemented.
- The new facade/session/task tracing path has contract assertions but has not been built or executed in the required Windows toolchain; runtime correctness and overhead therefore remain unverified.
- Runtime scheduler systems are represented by aggregate per-system timing in `RuntimeDiagnostics`; individual ECS system spans and plugin callback spans are not yet emitted into the canonical trace.
- The legacy Engine::TraceRecorder remains a separate compatibility implementation; migration to a single canonical recorder is not complete.
- Perfetto and metrics JSON exporters are not implemented.
- Canonical and legacy JSON exporters have escaping/lifecycle contract assertions, but no independent JSON parser integration test has been run.
- Baseline persistence/version history, confidence intervals/noise classification beyond the existing median/MAD threshold, and reproducible experiment storage remain incomplete.
- No external consumer install test, sanitizer, benchmark, build, CTest or runtime verification is claimed.

## Required next work

1. Migrate existing Engine/Core trace consumers to the canonical API after a complete reference audit.
2. Build and execute the Runtime facade/session/task integration tests in the configured Windows toolchain; then add individual ECS-system and runtime-plugin spans and measure tracing overhead. CPU Sampling remains blocked until this validation is complete.
3. Add a platform-native sampling backend and report Unsupported where the OS/backend is unavailable.
4. Implement asynchronous GPU timestamp adapters in renderer-owned code and report CPU/GPU timings separately.
5. Add Perfetto/metrics exporters and validate Chrome Trace output with an independent parser.
6. Add versioned baseline storage, workload/build/hardware matching, and a confidence/noise policy.
7. Run configured Windows builds, CTest, sanitizer/stress tests and overhead benchmarks; record exact commands and results.

## Performance/load measurement added

- A dedicated `GPlatformTracingProfilingLoadBenchmark` executable is registered with CTest. It warms both paths, compares the same deterministic CPU workload with tracing disabled/enabled, and runs at increasing worker counts.
- Each run reports nearest-rank P50/P95/P99 and maximum operation latency, aggregate throughput, percentage latency overhead at P50/P95/P99, throughput loss, sample count, and bounded-recorder dropped-span count. Per-thread sample buffers keep result aggregation outside the timed operation.
- The benchmark uses the canonical `GPlatform::Diagnostics::Tracer` with its bounded ring capacity; it does not export or format traces in the timed path. No machine-independent performance threshold is asserted.
- The benchmark target and CTest registration are source-level additions only until compiled and executed in the configured Windows toolchain. No runtime numbers or pass result are claimed here.
