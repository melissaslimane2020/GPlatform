# Game Packaging & Cooker

## نظام بناء حزم الألعاب وتصدير المشاريع

This directory is the **sole authoritative home** for GPlatform project packaging and cooking.

It owns the end-to-end distributable project workflow:

- The `GPlatformCooker` command-line executable, including `cook` and `extract` operations.
- Portable `.gpack` package creation and extraction.
- Project export jobs, validation, cancellation, progress snapshots, and reports.
- Recursive dependency discovery and validation through the separately owned Dependency Extraction public API.
- Embedded and sidecar export manifests, SHA-256 asset records, and post-cook integrity verification.
- CMake registration and installation of the public packaging API.

## Module layout

- `include/GPlatform/Project/AssetCooker.hpp`: package cooking and extraction API.
- `src/AssetCooker.cpp`: portable package format, safe path handling, SHA-256 verification, and extraction.
- `include/GPlatform/Project/ProjectExportService.hpp`: asynchronous export job API and status snapshots.
- `src/ProjectExportService.cpp`: project validation, dependency graph collection, manifest generation, cooking orchestration, and integrity checks.
- `tools/CookerMain.cpp`: standalone `GPlatformCooker` CLI.
- `CMakeLists.txt`: owns both runtime integration and the `GPlatformCooker` executable.
- `ARCHITECTURE_FILE_MAP.md`: authoritative ownership and integration map.

## Dependency boundaries

Dependency Extraction remains an independently owned service. This module consumes its public API and does not duplicate its implementation. Project Management, Asset Registry, Scene serialization, and Timeline serialization likewise remain dependencies rather than copied implementations.

No second Project Export, Asset Cooking, or GPlatformCooker implementation is authoritative elsewhere in the repository.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
