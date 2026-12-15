# Architecture file map
- `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`: implemented public types and contracts.
- Category headers under `Core`, `Logging`, `Sinks`, `Storage`, `Metrics`, `Tracing`, `Profiling`, `Crash`, `Health`, `Export`, `Platform`: focused include paths.
- `src/Diagnostics.cpp`: lifecycle, storage, health and platform services.
- `src/Logger.cpp`: queue, redaction and sink implementations.
- `src/Metrics.cpp`, `src/Tracing.cpp`, `src/CrashReporter.cpp`, `src/Exporters.cpp`: telemetry, reports and export implementations.
- `integrations/`: subsystem-neutral instrumentation adapters.
- `tests/`: executable behavioral checks; `examples/`: usage programs.
