# AssetCooking — Level 2

AssetCooking is the sole authoritative owner of GPlatform project export, asset selection, package cooking/assembly, package extraction, integrity verification and the GPlatformCooker command-line tool.

## Canonical implementation

- CMakeLists.txt: module-owned build integration and host-side Android exporter test registration.
- include/GPlatform/Project/AssetCooker.hpp: public archive cooking/extraction API.
- include/GPlatform/Project/ProjectExportService.hpp: asynchronous project export job API.
- src/AssetCooker.cpp: GPACK serialization, integrity checks, validation and extraction.
- src/ProjectExportService.cpp: project validation, scene/Timeline reference discovery, dependency resolution, export manifest/report and cooking orchestration.
- Platforms/Android/Exporter/: versioned Android export manifest, validator, Gradle project generator and IDE-open CLI boundary.
- tools/CookerMain.cpp: the single GPlatformCooker CLI entry point.

## Build ownership

The repository's src/CMakeLists.txt adds this module exactly once after GPlatformRuntime and required Level 2 dependencies exist. This module adds its source files to GPlatformRuntime, exports its public include directory and defines GPlatformCooker.

Level 6 consumes runtime-ready package contracts; it does not own cooker source, export orchestration or the cooker executable. There must be no parallel implementation under Level 6 or nested duplicate module.

## Implemented behavior and limits

The existing implementation is a dependency-aware project archive/package workflow. It supports GPACK versions 1–3 compatibility paths, SHA-256 integrity records for version 3, explicit asset inclusion, progress/cancellation callbacks, staged extraction and project export orchestration. This does not constitute a complete asset compiler pipeline: target-specific mesh/texture/audio/shader/animation cooking, deterministic output guarantees, Derived Data Cache, package compression, chunk streaming, patching and a runtime package reader are not claimed.

The Android host-side manifest validator and Gradle project generator are now implemented under Platforms/Android/Exporter. They verify the declared asset/native/shader closure and create an Android application project. They do not yet build/sign APK/AAB or prove a playable runtime.

## Dependency boundaries

AssetCooking consumes ProjectManagement, AssetRegistry, DependencyExtraction, scene/Timeline serialization and lower-level platform services. Level 2 must not depend on Level 5, Level 6, Level 7 or Level 10 implementation details. Those levels publish versioned artifacts/contracts consumed by the Android export manifest.

## Verification policy

The Android exporter has a standard-library host test suite registered with CTest when Python 3 is present. The repository's native MSVC build and all integration tests still require execution on the supported Windows/MSVC toolchain. GitHub Actions are never started by automated repository work; the repository owner starts workflows manually.
