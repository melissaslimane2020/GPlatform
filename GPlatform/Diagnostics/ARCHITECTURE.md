# Architecture
Diagnostics is a leaf dependency. Engine systems call its public API; the module never imports Engine, Renderer, Scene, Audio, Editor or Project headers.
- Core: service lifecycle and shared contracts.
- Logging: bounded producer queue, worker thread, severity/category filtering and redaction.
- Sinks: console, file, rotation, debugger and bounded in-memory history.
- Metrics: atomic counters/gauges and bounded-sample histograms.
- Tracing: trace IDs, parent-linked spans and Chrome Trace export.
- Profiling: CPU wall-clock scope timing (not GPU profiling).
- Crash: textual report writer and opt-in terminate hook; Windows DbgHelp minidumps are supported; other platforms report them unsupported.
- Health: callback-based health checks evaluated outside registry locks.
- Export: JSON, CSV, Prometheus text and Chrome Trace JSON.
