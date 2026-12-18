# AssetCooking — Level 2

AssetCooking is the sole authoritative owner of GPlatform project export, asset selection, package cooking/assembly, package extraction, integrity verification and the `GPlatformCooker` command-line tool.

## Canonical implementation

- `CMakeLists.txt`: module-owned build integration for the runtime sources, public include path, CLI target and header installation.
- `include/GPlatform/Project/AssetCooker.hpp`: public archive cooking/extraction API.
- `include/GPlatform/Project/ProjectExportService.hpp`: asynchronous project export job API.
- `src/AssetCooker.cpp`: GPACK serialization, integrity checks, validation and extraction.
- `src/ProjectExportService.cpp`: project validation, scene/Timeline reference discovery, dependency resolution, export manifest/report and cooking orchestration.
- `tools/CookerMain.cpp`: the single `GPlatformCooker` CLI entry point.
- `docs/`: architecture plans, format and implementation status.

## Build ownership

The repository's `src/CMakeLists.txt` adds this module exactly once after `GPlatformRuntime` and the required Level 2 dependencies exist. This module adds its source files to `GPlatformRuntime`, exports its public include directory and defines `GPlatformCooker`.

Level 6 is a consumer of runtime-ready package contracts; it does not own cooker source, export orchestration or the cooker executable. There must be no parallel implementation under Level 6 or a nested duplicate module.

## Implemented behavior — source-level status

The current implementation is a dependency-aware project archive/package workflow. It supports GPACK versions 1–3 compatibility paths as implemented in the package source, SHA-256 integrity records for version 3, explicit asset inclusion, progress/cancellation callbacks, staged extraction and project export orchestration. The version 3 writer now hashes the exact byte stream it writes into the package and back-patches that digest; version 2 entries are written without the version 3 digest field, matching the reader layout. These source changes have not yet been built or tested.

**It is not yet a complete asset compiler pipeline.** Mesh/texture/audio/shader/animation target conversion, CookTarget/CookProfile, deterministic output guarantees, Derived Data Cache, digital signatures/authenticity, package compression, chunk streaming, patching and a runtime package reader are not claimed as implemented.

## Dependency boundaries

AssetCooking consumes the existing ProjectManagement, AssetRegistry, DependencyExtraction, scene/Timeline serialization and lower-level platform services. It must not duplicate those owners. The module must not introduce a dependency from Level 2 to Level 6 or to Editor UI.

## Verification policy

A source change is not considered validated until the relevant MSVC build and module/integration tests have actually run. GitHub Actions are never started by automated repository work; the repository owner starts workflows manually.

## Android native game export

The Android game-export adapter is owned under [Platforms/Android](Platforms/Android/README.md). It extends this module's existing cooking/export contracts and does not create a second cooker or asset registry. Toolchain discovery, Gradle project generation, APK/AAB packaging, and export tests are documented there. The Android runtime remains owned by Level 6; graphics backends by Level 5; studio export UI by Level 10. The Android adapter is an initial architecture and lifecycle-contract scaffold, not a completed or integrated exporter.
