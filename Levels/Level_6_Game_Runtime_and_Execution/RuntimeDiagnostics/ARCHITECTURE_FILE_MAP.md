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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
