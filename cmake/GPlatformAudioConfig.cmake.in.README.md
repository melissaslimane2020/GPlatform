# GPlatformAudioConfig.cmake.in — Package Configuration Contract

**Document type:** Normative file-level architecture and maintenance specification  
**Owned file:** `cmake/GPlatformAudioConfig.cmake.in`  
**Owning system:** Level 7 — Audio Engine and Audio Workstation  
**Package:** `GPlatformAudio`  
**Export namespace:** `GPlatform::`  
**Supported package consumers:** CMake projects consuming the installed GPlatform audio package  
**Baseline:** `main`

---

## 1. Purpose and authority

`GPlatformAudioConfig.cmake.in` is the installed-package entry point generated from the source template by CMake's `configure_package_config_file()`. It is not an audio-engine implementation file, a build script for Level 7, or a dependency manifest for every library used while compiling GPlatform.

Its responsibility is to make an installed GPlatform Audio package discoverable and consumable by an independent CMake project, on a supported platform, without requiring that consumer to know GPlatform's source-tree layout.

The generated config file must establish the package's CMake-level prerequisites, load the package's exported imported targets, and perform the package-component checks expected by CMake's package-discovery conventions. It must preserve relocatability: moving the installation prefix must not make the package depend on the original GPlatform checkout or build directory.

This document specifies the required end state. It is not a statement that every requirement below has already been verified on every platform or generator.

## 2. Position in the package lifecycle

The intended package lifecycle is:

1. Level 7 defines the audio targets and their public usage requirements.
2. Level 7 installs the targets into the `GPlatformAudioTargets` export set.
3. `configure_package_config_file()` processes this template and generates `GPlatformAudioConfig.cmake` in the build tree.
4. `write_basic_package_version_file()` generates `GPlatformAudioConfigVersion.cmake`.
5. Installation places the generated config, version file, and target export under the same package directory, normally:
   `<prefix>/<CMAKE_INSTALL_LIBDIR>/cmake/GPlatformAudio/`.
6. A consumer calls `find_package(GPlatformAudio CONFIG REQUIRED)`.
7. The config resolves dependencies required by the exported public target interfaces before including `GPlatformAudioTargets.cmake`.
8. The consumer links imported targets such as `GPlatform::Audio`, not source-tree targets or hand-written library paths.

The template is therefore the bridge between the build-tree target graph and the installed, relocatable package contract.

## 3. Required responsibilities

### 3.1 Package initialization

The template must begin with the `@PACKAGE_INIT@` expansion supplied by CMakePackageConfigHelpers.

This initialization is required for the package-config helper's prefix and relocation support. The template must not replace it with a hard-coded installation path, a source directory, a build directory, or a manually computed absolute path.

All package-relative file references must be derived from `CMAKE_CURRENT_LIST_DIR` (or a package-helper-supported prefix variable where appropriate). Do not assume the installation is under `lib`: `CMAKE_INSTALL_LIBDIR` may be customized by the packager.

### 3.2 Dependency discovery

The config must include `CMakeFindDependencyMacro` before using `find_dependency()`.

It must resolve every external CMake package dependency that appears as a package-level dependency in the exported targets' public or interface link requirements. Dependency discovery must happen before including the exported targets file; otherwise imported target creation can fail because a referenced dependency target does not yet exist.

The dependency list is not an invitation to copy every build-time dependency into the installed package config. It must be derived from the installed export's transitive interface.

#### Current platform contract to preserve and verify

The inspected Level 7 Engine target definition currently expresses these platform link requirements:

| Platform | Public platform link requirements visible in the target definition | Package-config expectation |
|---|---|---|
| Windows | `winmm`, `ole32`, `propsys`, `uuid` | These are platform system libraries, not CMake package dependencies to discover with `find_dependency()`. |
| Android | `OpenSLES`, `android`, `log` | These are NDK/platform libraries, not standalone CMake packages. |
| Apple | CoreAudio, AudioToolbox, CoreFoundation and AudioUnit framework paths | These are platform frameworks discovered by the producer build; do not invent third-party package names for them. Verify the installed export remains usable with the supported Apple toolchain. |
| Non-Apple, non-Android UNIX | `Threads::Threads`, `${CMAKE_DL_LIBS}`, and `m` | `Threads::Threads` must be recreated by `find_dependency(Threads)` before loading the export. The system linker entries are not separate package dependencies. |

The current template's conditional Threads lookup is intentionally aligned with the Engine target's UNIX branch. If the Engine target's public interface changes, this condition must be re-evaluated from the actual exported target graph rather than copied mechanically.

In particular:

- Do not call `find_dependency(Threads)` unconditionally merely for symmetry if the package does not require it on that platform.
- Do not omit Threads on a platform where an exported target references `Threads::Threads`.
- Do not add `find_dependency(miniaudio)` merely because the producer compiles against miniaudio. The inspected Engine target places the miniaudio include directory in a PRIVATE include requirement, and the package's consumers must not need the producer's pinned vcpkg header tree unless the public interface is deliberately changed to expose that dependency.
- Do not expose `VCPKG_INSTALLED_DIR`, `VCPKG_TARGET_TRIPLET`, the source-tree miniaudio path, or developer-local paths as consumer prerequisites.
- If a future public target links a third-party imported target, add the matching `find_dependency(<Package> CONFIG REQUIRED)` (or the exact discovery mode required by that dependency) before importing GPlatform's targets.
- If a dependency becomes private and is absent from all installed public/interface properties, it should not be added to this config solely because it is used internally.

Use `REQUIRED` for dependencies that are mandatory to load and use the exported package. A missing required dependency must fail package discovery with a useful diagnostic rather than allowing a partially usable imported target graph.

### 3.3 Exported targets

The template must include the installed target export exactly once and only after dependency discovery:

```cmake
include("${CMAKE_CURRENT_LIST_DIR}/GPlatformAudioTargets.cmake")
```

The export file is generated by Level 7's `install(EXPORT GPlatformAudioTargets ... NAMESPACE GPlatform::)` rule. The config must not recreate targets manually, define a second namespace, or create aliases that conflict with the imported targets.

The package's canonical exported target surface currently includes:

| Installed imported target | Exported name |
|---|---|
| `GPlatform::Audio` | Native C++ audio engine |
| `GPlatform::AudioScripting` | Shared C ABI / scripting bridge |
| `GPlatform::AudioDSP` | Audio DSP module |
| `GPlatform::AudioAutomation` | Audio automation module |
| `GPlatform::AudioDeviceRecovery` | Audio device recovery module |
| `GPlatform::AudioQualityDiagnostics` | Audio quality diagnostics module |
| `GPlatform::AudioMixing` | Audio mixing module |
| `GPlatform::AudioWorkstation` | Platform-independent workstation session model |
| `GPlatform::AndroidAudio` | Android-only native C ABI shim, when that target is built and exported |

The first eight targets form the common installed package surface described by the Level 7 install rules. The Android target is conditional and must not be promised to non-Android consumers.

The config file should remain independent of the number of targets as long as the export file remains the single authority for target definitions. When components are introduced, their names and semantics must be documented and checked explicitly; do not infer component availability from a target's accidental presence.

### 3.4 Component validation

The template must call:

```cmake
check_required_components(GPlatformAudio)
```

This preserves CMake's required-component behavior. If the package later defines optional components, it must also define the corresponding `GPlatformAudio_<Component>_FOUND` variables accurately before this check. It must never mark an unimplemented or unavailable component as found simply to make `find_package()` succeed.

The package must not claim that every exported target is a separately selectable CMake component unless component handling is actually implemented.

## 4. Relocatability and path hygiene

The installed package must be usable after the install prefix is moved to another directory, subject to normal platform runtime-loader requirements.

The config and the export it loads must not contain:

- `PROJECT_SOURCE_DIR` or an absolute path into the GPlatform checkout;
- `PROJECT_BINARY_DIR` or an absolute path into the producer's build tree;
- a developer's home directory or machine-specific SDK path;
- the producer's vcpkg installed-tree path;
- a hard-coded `lib/cmake` assumption when the install uses `CMAKE_INSTALL_LIBDIR`;
- a path to an uninstalled private header or generated source file.

The config must not call `add_subdirectory()`, compile source files, create build targets, mutate global compiler settings, set a consumer's C++ standard globally, or alter the consumer's toolchain.

The exported targets own their include directories, compile features, compile definitions, and transitive link requirements. The config's role is to make those target interfaces resolvable, not to duplicate them.

## 5. Public versus private dependency boundary

The package boundary must preserve the distinction between:

- **Build-time dependency:** required to compile GPlatform's implementation.
- **Private implementation dependency:** used internally and absent from the installed target's public/interface requirements.
- **Public usage dependency:** required by consumers compiling or linking against an exported target.
- **Platform system dependency:** supplied by the target platform/toolchain rather than discovered as a third-party CMake package.

The config must discover public usage dependencies only. The producer's pinned miniaudio 0.11.26 policy belongs to the Level 7 build configuration and its dependency-policy tests. It must not leak into installed consumer configuration while miniaudio remains private.

A future header/API change that exposes a miniaudio type, header, compile definition, or link requirement would change this boundary and require a deliberate package-contract review.

## 6. Consumer contract

A normal downstream CMake project should be able to use the installed package without knowing the GPlatform repository layout:

```cmake
cmake_minimum_required(VERSION 3.25)
project(AudioConsumer LANGUAGES CXX)

find_package(GPlatformAudio CONFIG REQUIRED)

add_executable(audio_consumer main.cpp)
target_link_libraries(audio_consumer PRIVATE GPlatform::Audio)
```

A consumer using only the C ABI bridge may link `GPlatform::AudioScripting`. Consumers of DSP, mixing, automation, recovery, diagnostics, or workstation APIs should link the corresponding exported target when they use that module's public interface. A consumer should not manually add GPlatform include paths or guess archive/shared-library filenames.

The package config does not guarantee that a native audio device exists, that an audio backend can initialize on a particular machine, or that a runtime device is available. Those are runtime capabilities, not CMake package-discovery guarantees.

## 7. Version compatibility

The config template and generated version file are a pair. Level 7 currently generates the version file with `SameMajorVersion` compatibility using the project version.

Maintenance requirements:

- Keep the package name passed to `check_required_components()` consistent with the package and generated config filename: `GPlatformAudio`.
- Do not hard-code a version in this template; version policy belongs to `write_basic_package_version_file()`.
- Do not claim ABI compatibility merely because CMake accepts a version under the configured compatibility mode. ABI policy must be established and validated separately.
- Any future package component or target-surface breaking change must be reviewed against the versioning policy.

## 8. Required verification

The config is not production-ready merely because it parses or because the in-tree build succeeds. Verification must exercise the installed package from an independent consumer project.

### 8.1 Configure and export checks

The test suite should prove that:

1. The config and version files are installed at the package's configured CMake install destination.
2. `GPlatformAudioTargets.cmake` is installed and imports the expected targets.
3. Required public headers and transitive public headers are installed.
4. The exported target file does not leak the source-tree path or build-tree path.
5. `find_package(GPlatformAudio CONFIG REQUIRED)` succeeds in an external project using only the install prefix.
6. The external consumer can compile and link against each supported public target surface used by the test.
7. The generated package remains usable when its install prefix is relocated.
8. Required dependencies are discoverable before the targets file is loaded.
9. Missing mandatory dependencies fail clearly rather than leaving unresolved imported target references.
10. The config does not require private miniaudio/vcpkg implementation paths from the consumer.

### 8.2 Platform matrix

Run the install-and-consumer test in supported desktop configurations and the Android NDK cross-compilation configuration. The test must distinguish build/link validation from executable runtime validation: an Android cross-compiled consumer cannot be executed on the host unless an explicitly configured emulator/device runner is provided.

Generator-matrix coverage should include only generators whose native build tools are actually installed, plus the parent generator as a fallback. A matrix test passing on one host is not proof that every generator or platform has passed.

### 8.3 Negative tests

At minimum, package-level negative tests should cover:

- missing required dependency;
- an exported target that references a dependency target not yet discovered;
- stale or incorrect package paths after relocation;
- absent required target export;
- absent required public header;
- a consumer accidentally relying on the producer's source/build tree;
- unsupported component requested as REQUIRED;
- platform-specific target accidentally referenced on a platform where it is not exported.

Tests must assert the intended failure reason, not merely that configuration failed for any reason.

### 8.4 Evidence and reporting

Report separately:

- configure result;
- build result;
- install result;
- external consumer configure result;
- external consumer build/link result;
- consumer execution result, only where execution is supported;
- platform, architecture, generator, configuration, toolchain and dependency versions.

Do not report a package as fully verified based only on the producer build, a static text check, or a successful `find_package()` call. Do not claim tests were run unless their actual results were observed.

## 9. Maintenance procedure

Whenever an exported target's interface changes:

1. Inspect the target's `INTERFACE_LINK_LIBRARIES`, `INTERFACE_INCLUDE_DIRECTORIES`, `INTERFACE_COMPILE_DEFINITIONS`, and `INTERFACE_COMPILE_FEATURES` in the generated export.
2. Classify each referenced item as another GPlatform export target, external CMake package target, platform system library/framework, or generator expression.
3. Ensure all external package targets are created before the GPlatform export is included.
4. Confirm private dependencies remain private and do not leak producer paths.
5. Update this document if the supported package surface or dependency contract changes.
6. Run the install/export and independent-consumer tests for each supported platform/toolchain configuration.
7. Review the generated config and export files, not only the source template.

Never add a dependency to this config to silence an unrelated producer-build error. Fix the owning target's dependency declaration at its source.

## 10. Explicit non-responsibilities

This file must not:

- initialize or start an audio engine or device;
- enumerate audio devices;
- load miniaudio dynamically for the consumer;
- configure audio routing, DSP, voices, automation, or workstation state;
- install headers or libraries itself;
- define the exported targets manually;
- discover unrelated Runtime, Renderer, Editor, Player, or Studio dependencies;
- require the entire GPlatform repository to be present at consumer configure time;
- promise runtime audio functionality or hardware availability.

Those responsibilities belong to Level 7 implementation targets, the install rules, the platform toolchain, or the runtime application.

## 11. Acceptance criteria

The file is acceptable when all of the following are true:

- [ ] It uses CMakePackageConfigHelpers' `@PACKAGE_INIT@` initialization.
- [ ] It includes `CMakeFindDependencyMacro` before dependency discovery.
- [ ] It discovers exactly the external package targets required by the exported public interfaces, with correct platform conditions.
- [ ] It loads `GPlatformAudioTargets.cmake` from the package directory, not from the source/build tree.
- [ ] It calls `check_required_components(GPlatformAudio)`.
- [ ] It contains no hard-coded install prefix, source path, build path, developer path, or vcpkg path.
- [ ] It does not expose private miniaudio implementation requirements.
- [ ] It works with the generated version file and the package's configured install destination.
- [ ] Independent installed-consumer configure/build tests pass for the claimed platform matrix.
- [ ] Relocation and negative dependency tests provide evidence for the claims made.

**Final rule:** this template is the stable entry point to the installed Level 7 audio package. Its contents must stay minimal and declarative; correctness comes from an accurate dependency boundary, a single authoritative exported target set, relocatable paths, and independent consumer verification—not from accumulating unrelated build logic in the config file.
