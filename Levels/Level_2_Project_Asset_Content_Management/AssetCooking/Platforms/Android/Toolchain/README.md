# Android Toolchain Discovery

Owns discovery and validation of externally installed Android build tools.

## Required tools
- Android SDK command-line/build tools and a selected Android platform.
- Android NDK (pinned per project).
- CMake version supported by the selected NDK.
- JDK version supported by the selected Android Gradle Plugin.
- Gradle Wrapper generated with the project template.
- Android Studio is an optional IDE integration, not a runtime dependency and not required for command-line builds.

## Rules
- Never copy Android Studio, SDK, NDK, JDK, or Gradle distributions into this repository.
- Prefer explicit user configuration and documented environment variables; do not silently modify the user's machine.
- Resolve paths, versions, required SDK packages, host OS, and supported ABIs into an immutable toolchain report.
- Fail early with a list of missing/incompatible components.
- Keep signing credentials outside source control.

## Planned components


## Android Studio

Android Studio is documented and integrated as an optional IDE under [IDE/AndroidStudio](../IDE/AndroidStudio/DOC/README.md), not as a vendored toolchain distribution. Its SDK Manager can install developer tools, while this Toolchain module discovers and validates the SDK/NDK/JDK/CMake requirements used by Gradle builds.
`AndroidSDK/`, `AndroidNDK/`, `CMake/`, and `Gradle/` are logical discovery adapters, not folders for vendored tool installations. Implement them as small version/path resolvers with unit tests.
