# Architecture

Diagnostics is a leaf dependency. Engine systems call its public API; the module never imports Engine, Renderer, Scene, Audio, Editor or Project headers.

- **Core:** service lifecycle and shared contracts.
- **Logging / Sinks:** bounded producer queue, worker thread, severity/category filtering, redaction, console/file/rotation/debugger/memory sinks.
- **Metrics:** atomic counters/gauges and bounded-sample histograms.
- **Tracing:** trace IDs, parent-linked spans and Chrome Trace export.
- **Profiling:** CPU wall-clock scope timing. It does not claim GPU timing or hardware-counter sampling.
- **Telemetry:** bounded, sequenced structured event buffer with snapshot/drain and drop accounting.
- **Sampling:** deterministic trace-ID probability decisions and parent-based sampling.
- **Aggregation:** bounded rolling numeric series with count, sum, extrema, mean and recent-window quantiles.
- **Alerts:** metric threshold rules with consecutive-breach activation, hysteresis, cooldown and transition events.
- **Crash:** textual report writer and opt-in terminate hook; Windows DbgHelp minidumps are supported; other platforms report them unsupported.
- **Health:** callback-based health checks evaluated outside registry locks.
- **Export:** JSON, CSV, Prometheus text and Chrome Trace JSON.

Telemetry, sampling, aggregation and alerts are compiled library features. Their state is process-local and in-memory. Durable telemetry, remote transport, cross-process context propagation, GPU profiling, native Android/Linux crash dumps and platform resource providers remain separate engineering work and are not advertised as implemented.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
