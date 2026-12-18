# Generated Android Project Contract

The generated project is a normal Android Studio/Gradle project. Android Studio is used to inspect, edit, profile, and debug it; Gradle is the authoritative build entry point.

Expected generated structure:
- root Gradle settings and version-pinned plugin configuration;
- `app/` Android application module and manifest;
- `app/src/main/assets/GameData/` cooked game content;
- `app/src/main/cpp/` application-owned native entry glue and CMake configuration;
- ABI-specific native runtime libraries under the Android-supported JNI library layout;
- export manifest and build report.

The template is generated per export. Do not store user game content, generated signing keys, local SDK paths, or build outputs in this source template directory.
