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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
