# Project Export

## نظام تصدير المشاريع

This directory is the single authoritative implementation home for GPlatform's distributable project export system.

### Ownership

- `include/GPlatform/Project/ProjectExportService.hpp`: public asynchronous export-job API, status snapshots, dependency records, options, cancellation, waiting, and embedded-manifest verification.
- `src/ProjectExportService.cpp`: project validation, scene and Timeline reference collection, recursive dependency extraction, cycle and missing-reference detection, SHA-256 hashing, package cooking, embedded manifest/report generation, and post-cook integrity checks.
- `CMakeLists.txt`: registers this module's implementation and public include directory with `GPlatformRuntime`.
- `ARCHITECTURE_FILE_MAP.md`: ownership and integration map.

### Runtime contract

`ProjectExportService` runs export work on a dedicated `std::jthread`. Callers start a job, poll `Snapshot()` without blocking the editor thread, request cancellation with `Cancel()`, and join with `Wait()` when required. Export output includes the cooked package, an embedded `GPlatformExportManifest.json`, a sidecar manifest, and a report.

Dependency extraction remains the responsibility of the sibling `DependencyExtraction` module. Asset discovery, cooking, project manifests, scene serialization, and Timeline serialization remain public dependencies consumed by this module; their implementation is not duplicated here.

The service is compiled into `GPlatformRuntime` by this directory's CMake file. There is no second Project Export implementation elsewhere in the repository.
