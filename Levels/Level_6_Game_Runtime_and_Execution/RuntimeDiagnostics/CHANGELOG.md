# Changelog

## Unreleased
- Added compiled structured telemetry recording with bounded retention, validation, sequence IDs, snapshots and drains.
- Added deterministic probability and parent-based trace sampling.
- Added rolling numeric aggregation with bounded recent-window p50/p95/p99 calculations.
- Added metric alert rules with consecutive-breach activation, hysteresis, cooldown and resolved events.
- Exported the new APIs through the umbrella header and added a dedicated CTest target.

## 1.0.0
- Added standalone diagnostics library and CMake package.
- Added async logger, sinks, filtering, redaction, metrics, tracing, profiling, health checks and exporters.
- Added textual crash report persistence; Windows DbgHelp minidumps are supported; other platforms return an explicit unsupported result.
