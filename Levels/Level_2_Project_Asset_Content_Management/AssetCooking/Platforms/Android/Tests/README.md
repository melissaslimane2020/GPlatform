# Android Export Tests

Test ownership follows the exporter module:
- Toolchain tests: path/version discovery and actionable missing-tool diagnostics.
- Build tests: deterministic template generation and CMake/Gradle argument construction.
- Export tests: manifest validity, dependency closure, path traversal rejection, and atomic staging.
- Packaging tests: artifact inspection, ABI completeness, signatures, and ELF page alignment.
- Device tests: opt-in tests run only on explicitly configured Android devices/emulators.

Host-side tests must not require Android Studio. Device tests must report "not run" when no device is configured, never pass by being skipped silently.
