# Android Toolchain Discovery and NDK Validation

The Level 2 Android exporter performs read-only host toolchain discovery and records an immutable readiness snapshot. It never installs tools, mutates environment variables or copies tool distributions into the repository.

## Required build tools

- JDK major version pinned by the export manifest.
- Android SDK platform matching compileSdk and installed Android build-tools.
- Exact Android NDK revision pinned by the manifest.
- NDK host prebuilt containing Clang, Clang++, LLD, sysroot headers and the official CMake toolchain file. For the locked NDK r28c, supported hosts are Windows x86_64, macOS x86_64/Apple Silicon (universal `darwin-x86_64` prebuilt), and Linux x86_64.
- CMake version pinned by the lock.
- Gradle distribution pinned by the manifest; generated projects carry a verified Gradle Wrapper.
- AGP version pinned in the generated plugins block and verified by Gradle during sync/build.

## NDK resolution precedence

1. `ndk.dir` in the generated project's `local.properties`, when explicitly set.
2. `ANDROID_NDK_HOME`.
3. `ANDROID_NDK_ROOT`.
4. The exact side-by-side installation at `<SDK>/ndk/<locked-version>`.

An explicit override is never silently ignored. If it points to a missing or wrong-version NDK, readiness fails rather than falling back to a different installation.

The resolver verifies:

- `source.properties` reports the exact locked NDK revision.
- The host-specific directory exists under `toolchains/llvm/prebuilt`.
- `clang`, `clang++` and `ld.lld` are present for that host.
- `sysroot/usr/include` exists.
- `build/cmake/android.toolchain.cmake` exists.

This prevents a directory containing only `toolchains/llvm` from being incorrectly reported as a usable NDK.

## Discovery

The resolver checks SDK platform/build-tools, platform-tools, command-line tools, NDK, CMake and JDK independently. Android Studio is optional for CLI builds. Gradle Wrapper files, the pinned distribution checksum and AGP/GameActivity declarations are inspected when a generated project is supplied.

## Rules

- Never vendor Android Studio, SDK, NDK, JDK or Gradle distributions.
- Keep signing credentials outside source control and outside the export manifest.
- Do not silently select another NDK/CMake/JDK version when the locked version is missing.
- Do not let IDE discovery gate command-line build readiness.
- Report missing/incompatible components before any build attempt.
