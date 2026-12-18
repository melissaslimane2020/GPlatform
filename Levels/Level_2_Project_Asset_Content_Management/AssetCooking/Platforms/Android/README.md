# Android Game Export Platform (Level 2)

This module is the Level 2 entry point for preparing GPlatform projects and assets for native Android game packages. It extends the existing `AssetCooking` owner; it is not a second asset registry, runtime, renderer, or editor.

## Responsibilities
- Validate an export request and resolve its project/asset snapshot through existing Level 2 contracts.
- Select and stage runtime-ready assets and their dependency closure.
- Generate a standalone Android Gradle project from versioned templates.
- Resolve and validate the developer-installed JDK, Android SDK, NDK, CMake, and Gradle environment.
- Invoke the Android build/package tools and collect structured diagnostics.
- Validate APK/AAB outputs and produce an export report.

## Ownership boundaries
- Game execution and Android lifecycle: Level 6 `AndroidGameRuntime/`.
- Vulkan/OpenGL ES rendering and GPU resources: Level 5 backends.
- Audio device/backend implementation: Level 7.
- Export UI and presentation: Level 10.
- Project/asset identity, source storage, dependency graphs, and package cooking remain owned by existing Level 2 systems.

Level 2 must not depend on Level 5, Level 6, Level 7, or Level 10 implementation details. Exported projects consume their public runtime contracts and prebuilt runtime artifacts through an explicit versioned export manifest.

## Directory map


## Android Studio IDE integration

The Android Studio IDE integration and its production engineering documentation are maintained under [IDE/AndroidStudio/DOC](IDE/AndroidStudio/DOC/README.md). Android Studio is an optional developer IDE; Gradle/AGP remain the authoritative build system, and SDK/NDK/CMake installations remain external to the repository. The IDE opens generated Android projects and provides debugging/profiling; it does not own game runtime, rendering, asset cooking, or export logic.
- `Toolchain/`: discovery and validation only. SDK/NDK/JDK/Gradle installations are external and must never be vendored here.
- `BuildSystem/`: Gradle/CMake project generation, build invocation contracts, and packaging policy.
- `Exporter/`: project and asset export orchestration.
- `Templates/`: versioned Android application project templates.
- `Tests/`: deterministic unit/contract tests and opt-in device integration tests.

## Current implementation status
This directory establishes the Android export module contract and ownership boundary. It does not yet provide a complete Android exporter, native runtime, APK/AAB build, or device-tested game. Do not report Android export as available until the end-to-end acceptance tests pass.

## Required invariants
1. Use the existing AssetCooking project export and dependency-resolution contracts; do not create a parallel registry or cooker.
2. Keep tool installations outside the repository. Record detected versions and paths in local build configuration, never source control secrets or machine-specific paths.
3. Pin tool versions in generated projects and validate the complete toolchain before starting a build.
4. Never silently omit assets, native ABIs, shaders, or runtime modules.
5. Generate reproducible manifests and actionable diagnostics.
6. Do not claim APK/AAB success unless the artifact exists and its package/signature/ABI checks pass.
