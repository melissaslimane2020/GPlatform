# Architecture file map

- include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp: shared public API contracts and concrete type declarations.
- include/GPlatform/Diagnostics/Diagnostics.hpp: supported umbrella include.
- include/GPlatform/Diagnostics/Telemetry/Telemetry.hpp, src/Telemetry/Telemetry.cpp: bounded structured event recording, validation, snapshots, drains and drop accounting.
- include/GPlatform/Diagnostics/Sampling/Sampling.hpp, src/Sampling/Sampling.cpp: always-on/off, deterministic probability and parent-based samplers.
- include/GPlatform/Diagnostics/Aggregation/Aggregation.hpp, src/Aggregation/Aggregation.cpp: bounded rolling aggregation and recent-window quantiles.
- include/GPlatform/Diagnostics/Alerts/Alerts.hpp, src/Alerts/Alerts.cpp: validated metric rules, breach counters, hysteresis, cooldown and alert transitions.
- src/Core/DiagnosticsService.cpp: lifecycle and singleton service.
- src/Logging/Logger.cpp, src/Sinks/Sinks.cpp, src/Storage/Storage.cpp: async logging, sinks, archive enumeration, retention and storage initialization.
- src/Metrics/Metrics.cpp, src/Tracing/Tracing.cpp, src/Profiling/Profiler.cpp: metrics, spans and CPU scope profiling.
- src/Crash/CrashReporter.cpp, src/Health/HealthMonitor.cpp, src/Export/Exporters.cpp, src/Platform/PlatformDiagnostics.cpp: crash reporting, health evaluation, exports and platform facts.
- integrations/: subsystem instrumentation adapter implementations; host subsystem callsites opt into them.
- tests/Unit/ObservabilityTests.cpp: behavior tests for telemetry, sampling, aggregation and alert state transitions. Other test targets cover logging, lifecycle, concurrency, stress, security, recovery, platform and packaging.
