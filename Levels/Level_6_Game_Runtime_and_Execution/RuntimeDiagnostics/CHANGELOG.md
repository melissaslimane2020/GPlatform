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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
