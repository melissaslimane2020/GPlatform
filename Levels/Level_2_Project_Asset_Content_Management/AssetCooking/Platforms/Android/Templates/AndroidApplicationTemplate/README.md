# Android Application Template

Template for the generated Android application shell. The launcher Activity subclasses AndroidX `GameActivity`; Gradle enables Prefab and pins `androidx.games:games-activity:4.4.2`; CMake links the AAR-provided `game-activity::game-activity_static` target.

The Java class, manifest native-library metadata, and CMake target use the same native library name: `gplatform_android_game`. The CMake target includes `GPlatformAndroidDiagnostics`, a bounded native log contract with severity, subsystem, thread hash and correlation ID. Host lifecycle transitions are logged on Android's log API from control-plane callbacks only. Do not call this mutex-backed logger from render hot paths, audio callbacks or signal handlers.

The Debug variant is debuggable and compiles native code with `-O0 -g3`; the Release variant emits a FULL native debug-symbol archive and compiles optimized code with `-O2 -g`. Preserve the symbols archive alongside the exact matching APK/AAB and its SHA-256/build identity. Never mix symbols from different builds.

The native entry point currently handles lifecycle delivery and diagnostics only. It is not a playable game until the Level 6 session, Level 5 renderer, Level 7 audio, and Level 2 runtime asset provider are integrated. No SDK/NDK, signing secrets, local machine paths, or user game assets are stored in this template.

## Gradle Wrapper

The template includes POSIX and Windows launchers plus a version-locked `gradle-wrapper.properties`. During export, Level 2 obtains the official Gradle 9.6.0 Wrapper JAR from the pinned `services.gradle.org` endpoint or a verified local cache, checks its SHA-256 against `Exporter/toolchain/android-toolchain.lock.json`, validates the ZIP and `GradleWrapperMain` entry, and stages it as `gradle/wrapper/gradle-wrapper.jar`. The Gradle distribution itself is separately pinned by `distributionSha256Sum` and verified by the official Wrapper on first use. Project generation never invokes a global `gradle` command. SDK, NDK, JDK and CMake remain external prerequisites.
