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

## Not yet implemented / not claimed

- No native OS CPU stack-sampling backend is implemented. Scoped CPU timing is not sampling.
- No GPU timestamp-query or GPU-memory backend is implemented.
- The `GameRuntime` facade/session lifecycle is not yet verified end-to-end against the instrumented `FrameExecutionPipeline`; startup, stop/shutdown and per-runtime-task child spans remain outstanding. The current change instruments the frame pipeline contract, not every Runtime lifecycle boundary.
- The legacy Engine::TraceRecorder remains a separate compatibility implementation; migration to a single canonical recorder is not complete.
- Perfetto and metrics JSON exporters are not implemented.
- Canonical and legacy JSON exporters have escaping/lifecycle contract assertions, but no independent JSON parser integration test has been run.
- Baseline persistence/version history, confidence intervals/noise classification beyond the existing median/MAD threshold, and reproducible experiment storage remain incomplete.
- No external consumer install test, sanitizer, benchmark, build, CTest or runtime verification is claimed.

## Required next work

1. Migrate existing Engine/Core trace consumers to the canonical API after a complete reference audit.
2. Verify `GameRuntime::TickFrame` delegates through the instrumented frame pipeline, then trace initialization/start/stop/shutdown and propagate parent context into RuntimeTaskCoordinator worker jobs; add facade-level end-to-end tests.
3. Add a platform-native sampling backend and report Unsupported where the OS/backend is unavailable.
4. Implement asynchronous GPU timestamp adapters in renderer-owned code and report CPU/GPU timings separately.
5. Add Perfetto/metrics exporters and validate Chrome Trace output with an independent parser.
6. Add versioned baseline storage, workload/build/hardware matching, and a confidence/noise policy.
7. Run configured Windows builds, CTest, sanitizer/stress tests and overhead benchmarks; record exact commands and results.
