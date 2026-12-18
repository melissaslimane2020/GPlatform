# Android Native CMake Integration

The NDK supplies the Android CMake toolchain file. The generated project passes it through `CMAKE_TOOLCHAIN_FILE` and configures one ABI per Gradle native build variant.

Rules:
- keep host tools (asset cookers, shader authoring tools) built for the host machine;
- build only Android runtime libraries with the Android cross-toolchain;
- do not link Win32, Direct3D, Media Foundation, or other Windows-only targets;
- consume Level 5 renderer and Level 6 runtime through explicit platform-neutral contracts;
- verify every packaged shared library has the requested ABI and 16 KB-compatible ELF alignment.

The Android native target is not wired into the repository root build yet. Root CMake integration must be a separate reviewed change that removes Windows-only assumptions only for the appropriate targets, without weakening the existing Windows build.
