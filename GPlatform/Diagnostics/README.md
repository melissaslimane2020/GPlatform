# GPlatform Diagnostics

Standalone C++20 observability library. It provides bounded asynchronous logging, console/file/rotating/debugger/memory sinks, secret redaction, counters/gauges/histograms, trace spans, CPU scope profiling, health checks, crash reports, exporters and the functional observability modules below.

## Functional observability modules

- **TelemetryRecorder** stores timestamped, sequenced structured events in a bounded in-memory buffer. It validates names/attributes, reports overwritten-event counts, supports snapshots and destructive drains.
- **Sampling** provides always-on, always-off, deterministic trace-ID probability sampling and parent-based sampling. A trace's probability decision is stable for a given trace ID within the same standard-library implementation.
- **RollingAggregator** aggregates finite numeric samples per series, maintains bounded recent samples, and calculates count/sum/min/max/mean and p50/p95/p99 over the retained sample window.
- **AlertEngine** evaluates metric snapshots against validated threshold rules, supports consecutive-breach activation, independent resolve thresholds (hysteresis), cooldowns and active/resolved transition events.

These modules are compiled into GPlatform::Diagnostics, exported through Diagnostics.hpp, and covered by GPlatformDiagnosticsObservabilityTests. They are in-process primitives; this release does not claim a network telemetry exporter, durable event store, GPU profiler, distributed collector, or native Android/Linux crash dump support.

## Build independently

~~~sh
cmake -S GPlatform/Diagnostics -B build/diagnostics -DGPLATFORM_DIAGNOSTICS_BUILD_TESTS=ON
cmake --build build/diagnostics
ctest --test-dir build/diagnostics --output-on-failure
~~~

Requires a C++20 compiler and Threads. Include GPlatform/Diagnostics/Diagnostics.hpp and link GPlatform::Diagnostics.

Call DiagnosticsRuntime::Start() before using the singleton logger, and Stop() before host shutdown. Windows uses DbgHelp to write a real process minidump. Other platforms return DiagnosticError::Unsupported and do not create a fake dump.
