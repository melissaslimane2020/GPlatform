# Android Game Export Platform (Level 2)

Level 2 is the Android export owner under AssetCooking. It consumes validated project/asset snapshots and publishes a standalone Android Gradle project. It does not own game runtime, renderer, audio backend or editor presentation.

## Implemented host-side pipeline

- Export manifest schema: Exporter/schema/gplatform-android-export-manifest.v1.schema.json.
- Manifest validator and project generator: Exporter/python/gplatform_android_exporter.py.
- ABI-specific native libraries, cooked asset dependency closure and backend-specific shader artifacts are verified by digest before staging.
- The generated project contains Gradle/AGP configuration, AndroidX GameActivity application glue, NDK CMake target configuration, cooked assets, Project.gproj/Scenes/Timelines, per-ABI jniLibs and runtime/shader manifests with explicit packaged paths.
- Toolchain readiness and Gradle Wrapper bootstrap status are written to gplatform-generation-report.json.
- Android Studio is optional. The IDE is launched only through the explicit --open-existing action or the combined --open-android-studio generation action after user consent.

See Exporter/README.md for the manifest contract, invocation and ownership details.

## Ownership boundaries

- Level 2: project/asset snapshot, cooking, dependency closure, export manifest, native/shader artifact selection, Gradle generation, toolchain and package report.
- Level 5: Vulkan/OpenGL ES backend, GPU resources, renderer capability metadata and shader artifact production.
- Level 6: Android GameActivity host, runtime lifecycle/session and runtime native artifact.
- Level 7: Android audio backend and native audio artifacts.
- Level 10: export UI, request identity, progress/errors and explicit Open in Android Studio action.

Level 2 depends only on lower-level contracts. Contributions from Levels 5/6/7/10 enter through the versioned manifest and artifact map, never through private headers or upward dependencies.

## Directory map

- Toolchain/: external SDK/NDK/JDK/CMake/Gradle discovery policy.
- BuildSystem/: generated Gradle/CMake project and packaging policy.
- Exporter/: manifest validation, project generation and CLI.
- Templates/: source-controlled application template policy; generated projects remain outside template source.
- Tests/: deterministic host-side and opt-in device tests.
- IDE/AndroidStudio/: optional IDE integration documentation.

## Status semantics

A successful generator run means only that the manifest passed validation and the project was staged. It does not prove Gradle sync/build, APK/AAB packaging/signing, device deployment, runtime session, rendering, audio or gameplay. The report keeps toolchain readiness, missing Level 5/6/7 artifact roles and playableRuntimeReady separate. The current host explicitly reports playableRuntimeReady=false until the native runtime composition and device acceptance are complete.


## Manual Android Platform Readiness workflow

The repository provides a diagnostic-only GitHub Actions workflow:

- Workflow: `.github/workflows/android-platform-readiness.yml`
- Trigger: `workflow_dispatch` only. It does not run on push or pull requests.
- Run it from GitHub Actions → **Android Platform Readiness (Manual)** → **Run workflow**.
- Select `both`, `arm64-v8a` or `x86_64` for the native ABI scope.
- Keep `run_native_build` enabled to attempt the real NDK build when the approved external native dependencies are present.

The run installs the versions pinned by the Android toolchain lock, runs the Android Python contract tests, invokes the read-only toolchain resolver, and attempts the native build when its prerequisites are available. Missing prerequisites and failed checks are recorded rather than silently skipped or converted into success.

Every run uploads an artifact containing:

- `android-platform-readiness.md`: human-readable findings and remediation.
- `android-platform-readiness.json`: machine-readable status records.
- Toolchain resolver output, Python test log, native build report and build logs when produced.

Statuses are deliberately distinct: `PASS`, `FAIL`, `BLOCKED` and `NOT RUN`. A passing source test or native library build does not certify a playable game. This workflow does not create fake runtime libraries, synthetic export manifests, APKs or scenes. Android Studio GUI interaction, Gradle sync/build of a real generated game export, emulator/physical-device tests, rendered-frame validation and profiling remain explicitly `NOT RUN` until those real prerequisites and lanes exist.

This workflow is manual and diagnostic only; it is not a release or publishing workflow.
