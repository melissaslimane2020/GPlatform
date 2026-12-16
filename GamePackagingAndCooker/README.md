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
