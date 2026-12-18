# Android Toolchain Discovery

The Level 2 Android exporter performs read-only host toolchain discovery and records an immutable readiness snapshot. It never installs tools, mutates environment variables or copies tool distributions into the repository.

## Required build tools

- JDK major version pinned by the export manifest.
- Android SDK platform matching compileSdk and installed Android build-tools.
- Exact Android NDK revision pinned by the manifest.
- CMake version pinned by the manifest and supported by the selected NDK.
- Gradle distribution pinned by the manifest; the generated project bootstraps its Wrapper when a local Gradle executable is available.
- AGP version pinned in the generated plugins block and verified by Gradle during sync/build.

## Discovery

The current host resolver checks JAVA on PATH, ANDROID_SDK_ROOT/ANDROID_HOME, SDK platform/build-tools directories, NDK source.properties, CMake and Gradle versions. It reports each component independently. AGP remains pending until Gradle resolves the plugin, rather than being falsely reported as host-discovered.

Android Studio is optional. ANDROID_STUDIO may identify its executable or installation directory; otherwise the launcher checks the studio command and conventional installation locations. A missing IDE does not invalidate CLI Gradle usage.

## Rules

- Never vendor Android Studio, SDK, NDK, JDK or Gradle distributions.
- Keep signing credentials outside source control and outside the export manifest.
- Do not silently select another NDK/CMake/JDK version when the locked version is missing.
- Do not let IDE discovery gate command-line build readiness.
- Report missing/incompatible components before any build attempt.
