# GPlatform Diagnostics

GPlatform Diagnostics is the C++20 observability subsystem for recording, measuring, inspecting and exporting diagnostic information produced by GPlatform applications and engine modules.

It is designed as a reusable library: application systems publish logs, metrics, spans and structured events through the public Diagnostics API. Diagnostics owns the collection primitives and their bounded in-process state; it does not own the renderer, scene, audio engine, editor or project lifecycle.

> **Implementation status:** This document distinguishes working in-process functionality from capabilities that are not yet implemented. Telemetry, Sampling, Aggregation and Alerts are compiled C++ implementations, not network services or durable distributed observability infrastructure.

## What the subsystem provides

| Area | Actual responsibility |
|---|---|
| Core / service | Shared diagnostic types, result/error reporting and service lifecycle. |
| Logging / sinks | Asynchronous log queue, severity/category filtering, log statistics, redaction and pluggable sinks. |
| Metrics | Counters, gauges, histograms, named metric registry and metric snapshots. |
| Tracing | Trace IDs, parent-linked spans, scope-based span completion and Chrome Trace JSON export. |
| Profiling | CPU wall-clock scope measurements and per-name call/total/min/max summaries. |
| Telemetry | Bounded structured event recording with timestamps, sequence numbers, snapshots, draining and dropped-event accounting. |
| Sampling | Always-on, always-off, trace-ID probability and parent-based sampling decisions. |
| Aggregation | Per-series numeric aggregation and quantiles over a bounded recent sample window. |
| Alerts | Metric threshold rules, consecutive-breach activation, resolve thresholds, cooldown and state-transition events. |
| Health | Registered callback checks and health snapshots. |
| Crash | Text crash reports and an opt-in terminate handler; native minidump support is platform-dependent. |
| Export / storage | JSON, CSV, Prometheus text and Chrome Trace export, plus local diagnostic storage and log retention helpers. |

## Read the implementation guide

See [Diagnostics implementation and usage guide](docs/DIAGNOSTICS_GUIDE.md) for component responsibilities, public APIs, C++ examples, lifecycle and thread-safety notes, integration guidance, and a clear list of implemented and outstanding capabilities.

## Build

From the repository root:

~~~sh
cmake -S GPlatform/Diagnostics -B build/diagnostics -DGPLATFORM_DIAGNOSTICS_BUILD_TESTS=ON
cmake --build build/diagnostics
ctest --test-dir build/diagnostics --output-on-failure
~~~

The library requires a C++20 compiler and Threads. The public target is GPlatform::Diagnostics. Include the umbrella header:

~~~cpp
#include <GPlatform/Diagnostics/Diagnostics.hpp>
~~~

When using the service-managed logger, start Diagnostics before logging and stop it during orderly application shutdown:

~~~cpp
GPlatform::Diagnostics::DiagnosticsRuntime diagnostics;
auto started = diagnostics.Start();
if (!started) {
    // Handle started.Error() and started.Message().
}
// Application work...
auto stopped = diagnostics.Stop();
~~~

## Important boundaries

- Telemetry events are held in a bounded in-memory buffer. They are not persisted or sent to a remote collector by TelemetryRecorder.
- The rolling aggregator retains only a bounded recent sample set for quantiles. Count, sum, minimum, maximum and mean cover all observations since reset; p50/p95/p99 describe the retained sample window.
- Probability sampling uses the C++ standard-library hash of the trace ID. It is repeatable within a given implementation/runtime, but is not a cross-platform stable sampling protocol.
- Profiling currently measures CPU wall-clock duration. It is not a GPU timer, hardware-counter profiler or memory-allocation profiler.
- Native crash dump support is not claimed on platforms where the implementation reports it unsupported.
- An adapter instruments a subsystem only when it is actually called from that subsystem's execution path.
- A documentation update is not evidence that the module has compiled or that tests have passed. Run the build and CTest commands above to validate the checkout.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
