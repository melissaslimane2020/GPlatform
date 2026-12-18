# TracingProfiling load and overhead benchmark

## Purpose

The load benchmark measures the cost of the canonical `GPlatform::Diagnostics::Tracer` under contention. It compares identical deterministic CPU work with tracing disabled and enabled, so the delta includes span creation, trace identity generation, completion, and bounded recorder synchronization.

The benchmark is diagnostic, not a universal pass/fail performance gate. Hardware, compiler, build type, scheduler state, and background load affect absolute latency. It therefore reports measurements and validates sample integrity without asserting arbitrary nanosecond thresholds.

## Measurements

For every worker-count scenario the executable reports:

- P50, P95, P99, and maximum per-operation wall-clock latency in nanoseconds (nearest-rank percentile convention).
- Aggregate operations per second.
- P50/P95/P99 latency overhead: `(traced - baseline) / baseline * 100`.
- Throughput loss: `(baseline throughput - traced throughput) / baseline throughput * 100`.
- Sample count and dropped spans from the bounded tracer.

Each worker owns a pre-reserved sample buffer. Samples are sorted and aggregated only after the timed worker loops have completed. The warm-up run is excluded. The traced path uses the real bounded Tracer and does not perform snapshotting or JSON export inside the timed region.

## Build and run

The executable is added when `GPLATFORM_BUILD_TESTS=ON`:

```powershell
cmake --build build --config Release --target GPlatformTracingProfilingLoadBenchmark
ctest --test-dir build -C Release -R GPlatform.TracingProfiling.LoadBenchmark --output-on-failure
```

The CTest invocation is a short smoke/load exercise (5,000 operations per worker, up to two workers). For a deeper local run:

```powershell
.\build\Release\GPlatformTracingProfilingLoadBenchmark.exe --iterations 250000 --max-threads 8
```

The executable sweeps worker counts 1, 2, 4, and the requested maximum when it is not already in that sequence. Iterations must be between 1,000 and 1,000,000; maximum workers must be between 1 and 64; the combined sample count per scenario is capped at 16,000,000 to bound memory use. Output is CSV on standard output and can be redirected to a file for comparison.

## Interpretation

- Compare traced and baseline percentiles at the same worker count. A rise in P99 that is much larger than P50 indicates tail-latency amplification under contention.
- A positive throughput-loss value means the traced path completed fewer operations per second.
- A negative overhead value can occur from measurement noise and scheduling variance; it is not proof that tracing is free.
- A non-zero dropped-span count is expected once completed spans exceed the recorder's fixed capacity. It confirms bounded retention rather than unbounded memory growth.
- Use Release builds and repeat runs on an otherwise idle, consistently configured machine before drawing conclusions. Preserve compiler/build/workload/hardware metadata alongside captured CSV.

## Scope and limitations

This benchmark isolates the canonical tracer's CPU-side instrumentation overhead. It does not claim to measure GPU timestamps, OS stack sampling, allocator-wide memory cost, exporter/serialization cost, or application-specific end-to-end frame latency. Those require their own instrumented workloads and platform-specific facilities.

The CTest target is registered but must be built and executed in the configured Windows toolchain before its runtime status can be considered verified.
