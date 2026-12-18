# Android Build System

The Level 2 generator creates a standalone Android application project from the versioned export manifest. Gradle/AGP own Android project configuration and packaging; NDK/CMake compile the per-ABI native host and selected runtime libraries.

## Generated project pipeline

1. Validate gplatform.android-export.v1 and all project/runtime/renderer/toolchain fields.
2. Verify asset dependency closure, native libraries and shader artifacts using SHA-256 and byte-size records.
3. Reject path traversal, symlink escape, missing dependencies, renderer/shader mismatch and ABI-map mismatch.
4. Stage the application project atomically from the versioned generator template.
5. Copy cooked assets and shader artifacts to app/src/main/assets; copy native libraries to app/src/main/jniLibs/<abi>.
6. Generate the GameActivity Java entry, Android Manifest, Gradle/AGP build scripts and NDK CMake imported-library map.
7. Write a device-side runtime manifest and shader manifest for Level 6/5/7 consumers.
8. Report toolchain readiness, Gradle Wrapper status, integration roles and generated-project status.

## Build and wrapper

The generator bootstraps the pinned Gradle Wrapper by invoking a locally installed Gradle executable when available. If Gradle is absent, it records bootstrap-required rather than inventing a wrapper JAR. Android Studio remains optional; command-line builds use the generated Gradle Wrapper after bootstrap.

CMake consumes the Android NDK toolchain selected by AGP. Runtime/renderer/audio libraries are mapped per ABI and are not copied across ABI boundaries. The generated project must not rely on the GPlatform editor checkout.

## Packaging boundary

APK/AAB inspection, signing, ELF page alignment, package identity and device deployment are later build/export stages. Project generation does not claim those stages passed. Build scripts must not trigger GitHub Actions or repository workflows.
