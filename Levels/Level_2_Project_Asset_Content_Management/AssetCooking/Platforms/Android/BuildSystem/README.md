# Android Build System

The build system turns an exported game package and selected native runtime artifacts into a standalone Android application project.

## Pipeline
1. Validate export manifest and toolchain report.
2. Stage the versioned application template.
3. Place cooked game data under the app asset/package contract.
4. Resolve native runtime libraries for every requested ABI.
5. Configure CMake with the NDK-provided Android toolchain file.
6. Invoke the Gradle Wrapper with explicit variant and output settings.
7. Inspect APK/AAB contents, ABI coverage, manifest, and signing state.
8. Write a machine-readable build report.

## Subdirectories
- `AndroidProject/`: generated-project layout contract.
- `GradleScripts/`: pinned Gradle/AGP configuration templates.
- `CMake/`: Android native target configuration and ABI rules.
- `Packaging/`: APK/AAB validation and signing boundaries.

Generated projects must build independently of the GPlatform editor checkout. Build scripts must not trigger GitHub Actions or other repository workflows.
