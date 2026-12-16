# Game Packaging & Cooker — Architecture File Map

| Path | Responsibility |
|---|---|
| `include/GPlatform/Project/AssetCooker.hpp` | Public package cooking and extraction API, options, progress and cancellation callback. |
| `src/AssetCooker.cpp` | Portable `.gpack` format, safe path validation, SHA-256 entry integrity, package writing and extraction. |
| `include/GPlatform/Project/ProjectExportService.hpp` | Asynchronous export jobs, status snapshots, dependency records, cancellation and embedded-manifest verification. |
| `src/ProjectExportService.cpp` | Project validation, dependency graph resolution, export manifests/reports, cooking orchestration and integrity verification. |
| `tools/CookerMain.cpp` | `GPlatformCooker cook` and `GPlatformCooker extract` command-line entry point. |
| `CMakeLists.txt` | Registers implementation sources with `GPlatformRuntime`, defines `GPlatformCooker`, and installs public headers. |
| `README.md` | Module ownership, public contract and dependency boundaries. |

## Ownership rule

This directory is the only authoritative owner of project packaging, cooking, extraction, and project export orchestration. Dependency Extraction and the project/asset/scene services remain separately owned dependencies and are consumed only through their public interfaces.

## Build integration

The root build adds this module through `src/CMakeLists.txt` after `GPlatformRuntime` and its required public dependencies have been declared. The module contributes its implementation to the existing runtime target and creates the standalone `GPlatformCooker` executable. No second runtime library is created.
