# AssetCooking — Architecture / File Map

| Path | Actual responsibility |
|---|---|
| `CMakeLists.txt` | Sole module-owned CMake target wiring, public include export, CLI target and header installation |
| `include/GPlatform/Project/AssetCooker.hpp` | Public package cook/extract API and explicit inclusion/progress options |
| `include/GPlatform/Project/ProjectExportService.hpp` | Asynchronous export job, snapshot, dependency and cancellation contract |
| `src/AssetCooker.cpp` | GPACK archive writer/extractor, path checks, hashing and integrity validation |
| `src/ProjectExportService.cpp` | Project preflight, scene/Timeline references, dependency resolution, export manifest/report and orchestration |
| `tools/CookerMain.cpp` | Sole `GPlatformCooker cook|extract` CLI entry point |
| `tests/AssetCookerTests.cpp` | Real extraction contract tests for v1/v2 round-trip, traversal rejection and existing-destination preservation |
| `tests/CMakeLists.txt` | Registers module-owned AssetCooking tests with CTest when `GPLATFORM_BUILD_TESTS` is enabled |
| `docs/ASSET_COOKING_MASTER_PLAN_AR.md` | User-approved architecture and phased implementation plan |
| `docs/ASSET_COOKING_PROFESSIONAL_ROADMAP.md` | Migrated prior packaging/cooker roadmap |
| `docs/IMPLEMENTATION_STATUS.md` | Evidence-based implementation/verification status |

## Build graph

`src/CMakeLists.txt` adds this module from the canonical Level 2 path. This module compiles its two implementation files into the existing `GPlatformRuntime` target and defines one `GPlatformCooker` executable. No Level 6 source path is used for AssetCooking.

## Ownership boundaries

ProjectManagement, AssetRegistry, DependencyExtraction, Scene/Timeline serialization, and cryptographic/platform APIs remain external canonical dependencies. Runtime consumes cooked/package contracts; it does not own or duplicate the cooker implementation.

## Status semantics

“Implemented” means source exists and is wired into the actual target. “Verified” additionally requires the relevant build/test/runtime command to have run and its result observed. Planned contracts and unexecuted tests must remain explicitly marked.
