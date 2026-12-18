# Android Export Tests

Host-side tests are registered with CTest when Python 3.10 or newer is available. They use only the Python standard library and do not require Android Studio, SDK/NDK or a device.

The current contract suite covers:
- Composition from the existing Level 2 project export manifest and Android profile.
- Gradle project layout and runtime/shader manifest generation.
- SHA-256 validation and asset dependency closure.
- Path traversal rejection and output non-overwrite behavior.
- ABI map and renderer/shader compatibility.
- Android Studio discovery and safe process-argument invocation.

Additional suites remain required for toolchain matrix coverage, Gradle sync/build, APK/AAB inspection, signing, ABI completeness, ELF page alignment and physical-device lifecycle/render/audio acceptance. Device tests must report not-run when no configured device exists; they must never pass silently by being skipped.
