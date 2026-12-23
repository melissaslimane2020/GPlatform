# GPlatformRuntimeConfig.cmake.in — Package Configuration Contract

**Document type:** Normative file-level architecture and maintenance specification  
**Owned template:** `cmake/GPlatformRuntimeConfig.cmake.in`  
**Owning product:** GPlatform Runtime — Level 6, Game Runtime and Execution  
**Package name:** `GPlatformRuntime`  
**Export namespace:** `GPlatform::`  
**Canonical consumer target:** `GPlatform::Runtime`  
**Baseline inspected:** `main`

---

## 1. Purpose and authority

`GPlatformRuntimeConfig.cmake.in` is the source template from which CMake generates the installed package configuration entry point for GPlatform Runtime. It is the supported boundary between the producer's build graph and an independent downstream CMake project.

Its responsibilities are deliberately limited:

1. initialize CMake package-config helper support;
2. recreate all external package targets required by the installed export;
3. load the installed runtime target export;
4. validate required package components.

It is not a runtime implementation, a replacement for `RuntimeBuild/CMakeLists.txt`, a general build dependency manifest, or a second place to define imported targets. The target export remains the authority for imported target definitions and usage requirements.

This document specifies what the file and its surrounding package must guarantee. It is a normative target contract, not proof that every platform, generator, dependency combination, or relocation scenario has already passed.

## 2. Package lifecycle

The complete package lifecycle is:

1. Level 6 defines the runtime target and its public usage requirements.
2. RuntimeBuild installs the runtime target(s) into `GPlatformRuntimeTargets` and installs the public headers owned by their respective Levels.
3. `configure_package_config_file()` processes this template and generates `GPlatformRuntimeConfig.cmake`.
4. `write_basic_package_version_file()` generates `GPlatformRuntimeConfigVersion.cmake`.
5. `install(EXPORT GPlatformRuntimeTargets ... NAMESPACE GPlatform::)` generates the imported target definitions.
6. The config, version, and export files are installed together, normally under `<prefix>/<CMAKE_INSTALL_LIBDIR>/cmake/GPlatformRuntime/`.
7. A consumer calls `find_package(GPlatformRuntime CONFIG REQUIRED)`.
8. The config resolves external dependencies before loading the export.
9. The consumer links `GPlatform::Runtime`, without depending on the original source checkout or producer build tree.

The template is therefore the installed package entry point, not the owner of the build graph.

## 3. Required template structure

### 3.1 Package initialization

The first executable line must be:

```cmake
@PACKAGE_INIT@
```

This token is expanded by CMake's `configure_package_config_file()` and provides package-prefix/relocation support. Do not replace it with manually computed paths, hard-coded prefixes, or absolute producer paths.

### 3.2 Dependency helper and ordering

Include the helper before any dependency lookup:

```cmake
include(CMakeFindDependencyMacro)
```

All required dependency lookups must occur before the exported targets file is included. Imported dependency targets referenced by the export must already exist when CMake loads it.

### 3.3 Dependency discovery contract

The inspected template currently requests these packages:

- `assimp` (CONFIG);
- `EngineMemory` (CONFIG);
- `Engine` (CONFIG);
- `GPlatformAudio` (CONFIG);
- `GPlatformDiagnostics` (CONFIG);
- `GPlatformEvents` (CONFIG);
- `nlohmann_json` (CONFIG);
- `Threads`.

This list records the current template's declarations. It must not be interpreted as proof that every lookup is necessary on every platform or for every consumer. The definitive dependency set must be derived from the installed `GPlatformRuntimeTargets.cmake` and the complete transitive public/interface requirements of every exported target.

For every dependency, maintainers must identify:

1. the exact exported target/property that references it (for example, `INTERFACE_LINK_LIBRARIES`, `INTERFACE_INCLUDE_DIRECTORIES`, or interface compile requirements);
2. the exact imported target name expected by the export;
3. the dependency's documented package name and discovery mode;
4. whether it is mandatory for all consumers or conditional on an actual exported platform/component branch;
5. whether it is public, transitive-public, private implementation-only, build-only, or a platform system dependency.

Use `find_dependency(<Package> CONFIG REQUIRED)` when the exported interface requires a config package and its imported target. Use the dependency's documented discovery mode when it differs. Mandatory dependencies must fail package discovery clearly when absent; never fabricate a placeholder imported target or silently report a partially usable package.

Do not add a lookup just because a dependency appears in a source file, private link list, vcpkg manifest, or producer configure step. Do not omit a dependency referenced by an installed imported target's public/interface requirements.

### 3.4 Platform conditions

A conditional lookup is valid only when the exported target graph is conditional in the same way. Producer and consumer conditions must agree.

The inspected root project currently routes Android-native and audio-only builds through separate build paths and restricts the desktop editor/runtime product to Windows. RuntimeBuild links Windows SDK/system libraries including COM, Windows Imaging Component, Media Foundation, property-system, cryptography, and system utility libraries.

Operating-system SDK libraries supplied by the platform/toolchain are not third-party CMake packages and must not be passed to `find_dependency()`. Do not invent package names for Windows SDK libraries or frameworks. If Runtime is ported to another platform, review the actual platform-specific export and supported package matrix before adding branches here.

### 3.5 Load the export exactly once

After dependency discovery, include the installed export exactly once:

```cmake
include("${CMAKE_CURRENT_LIST_DIR}/GPlatformRuntimeTargets.cmake")
```

Use a path relative to the installed config. Never use `PROJECT_SOURCE_DIR`, `PROJECT_BINARY_DIR`, `CMAKE_SOURCE_DIR`, a developer workspace path, or a build-tree export.

The config must not define imported targets manually, recreate aliases, load a second export set, or duplicate target usage requirements. The producer currently sets `EXPORT_NAME Runtime` on `GPlatformRuntime` and uses namespace `GPlatform::`; the expected installed target is therefore `GPlatform::Runtime`.

A downstream project should consume it like this:

```cmake
find_package(GPlatformRuntime CONFIG REQUIRED)

add_executable(MyGame main.cpp)
target_link_libraries(MyGame PRIVATE GPlatform::Runtime)
```

Consumers must not hard-code archive paths or depend on source-tree targets.

### 3.6 Component validation

The final package check must be:

```cmake
check_required_components(GPlatformRuntime)
```

The argument must match the package name passed to `find_package()`. If selectable components are introduced, define each `GPlatformRuntime_<Component>_FOUND` variable accurately before this check. A component is found only if its implementation, exported targets, dependencies, and platform availability are genuinely installed. Do not advertise each exported target as a component unless component semantics are explicitly implemented and tested.

## 4. Relocatability and path hygiene

An installed package must remain consumable after its installation prefix is moved, provided separately installed runtime and third-party prerequisites remain available.

Neither this template nor the installed export may depend on:

- an absolute path into the GPlatform source checkout;
- an absolute path into the producer's binary/build directory;
- a developer home directory, workstation SDK path, or temporary directory;
- a producer-local vcpkg installed-tree path or machine-specific triplet path;
- an uninstalled private header, source file, generated file, or build artifact;
- a hard-coded `lib/cmake` path when `CMAKE_INSTALL_LIBDIR` was customized.

Use `CMAKE_CURRENT_LIST_DIR` or a supported variable provided by `@PACKAGE_INIT@` for package-relative files.

The config must not call `add_subdirectory()`, compile project sources, create build targets, mutate global compiler flags/definitions/language standards, modify the consumer toolchain/cache, download dependencies, or add source-tree include paths. Exported targets own include directories, compile features, compile definitions, and transitive link requirements. The config makes those requirements resolvable; it does not duplicate them.

## 5. Dependency boundary

| Dependency class | Meaning | Config behavior |
|---|---|---|
| Public usage dependency | Needed by consumers of an exported target | Discover before loading the export |
| Transitive public dependency | Needed by another public dependency's exported interface | Ensure its package recreates the referenced target; add a direct lookup only when the Runtime export itself requires it |
| Private implementation dependency | Used internally and absent from installed interfaces | Do not expose it |
| Build tool/package-manager dependency | Needed only by the producer | Do not discover it from the installed config |
| Platform system library | Supplied by the OS/SDK/toolchain | Do not treat it as a third-party package |
| Optional component dependency | Needed only by a real optional component | Resolve only under an implemented component contract |

Changes to public headers, target link interfaces, compile definitions, or exported targets can change this boundary. Review the installed export and this template together whenever that happens.

## 6. Version and install layout

The package-discovery contract consists of three generated/installed artifacts:

- `GPlatformRuntimeConfig.cmake` — generated from this template;
- `GPlatformRuntimeConfigVersion.cmake` — generated by `write_basic_package_version_file()`;
- `GPlatformRuntimeTargets.cmake` and any configuration-specific companion files — generated by `install(EXPORT)`.

RuntimeBuild must install all required artifacts into the same package directory. The inspected producer currently uses `SameMajorVersion` for version compatibility; that policy belongs to the version-file generation rule, not this template.

Respect GNUInstallDirs and customized install prefixes. Consumers must not know the repository's Level directory structure.

## 7. Required verification

A producer configure or successful compile is not proof that an installed package works. Verification must use the installed artifact from a separate consumer project.

### 7.1 Producer/export checks

- Configure the documented supported producer/toolchain combination.
- Generate the install export and package config/version files.
- Confirm `@PACKAGE_INIT@` has been expanded in the generated config.
- Inspect the installed export's transitive interface and compare every external target reference with the dependency lookups performed before export inclusion.
- Confirm the installed namespace and canonical target name.

### 7.2 Independent consumer smoke test

A clean external project must:

1. use only the installation prefix (for example via `CMAKE_PREFIX_PATH`);
2. call `find_package(GPlatformRuntime CONFIG REQUIRED)`;
3. link a small target to `GPlatform::Runtime`;
4. include representative installed public runtime headers;
5. compile and link without source-tree or producer-build-tree include paths;
6. fail clearly if a mandatory dependency is intentionally unavailable.

The consumer must be outside the producer's source/build directory relationship. Accidental visibility of producer targets or headers invalidates the test.

### 7.3 Relocation test

Install to a temporary prefix, move the complete prefix, make the original prefix unavailable, then configure and build the external consumer against the moved installation. Inspect imported target properties and generated files for leaked absolute producer paths.

### 7.4 Matrix and failure tests

Where supported, test Debug and Release, documented generators, the supported Windows architecture, and every platform configuration that truly exports this package. Also cover missing required dependencies, missing/malformed target exports, incompatible versions, unsupported requested components, absent public headers, stale source/build paths, and relocated-prefix operation.

Every test must assert observed behavior. A test name, a generated file, or a successful producer build is not evidence that the package contract passed.

## 8. Maintenance rules

Review changes to this template together with:

- `Levels/Level_6_Game_Runtime_and_Execution/RuntimeBuild/CMakeLists.txt`;
- the generated `GPlatformRuntimeTargets.cmake`;
- the public headers installed by RuntimeBuild and their owning Levels;
- dependency package names and imported target names;
- package version generation and install destinations;
- the external consumer and relocation tests.

When dependencies are added or removed, derive the change from the installed interface. When the export name or namespace changes, update the consumer contract and verify the generated export. When components are introduced, implement and test their availability semantics before documenting them.

Keep this file deterministic and minimal. Runtime initialization, application startup, editor/player composition, asset discovery, and engine lifecycle logic do not belong here.

## 9. Definition of done

- [ ] `@PACKAGE_INIT@` is present and expanded by the package helper.
- [ ] The dependency helper precedes dependency lookups.
- [ ] Every required external target referenced by the installed export exists before the export is loaded.
- [ ] Private/build-only dependencies are not exposed without a public-interface reason.
- [ ] The target export is included exactly once through a package-relative path.
- [ ] The installed namespace and imported target names match the producer export.
- [ ] Required component validation uses `GPlatformRuntime`.
- [ ] Config, version, and target-export files are installed together.
- [ ] No source-tree, build-tree, workstation, or package-manager absolute path leaks into the installed package.
- [ ] A clean external consumer configures, compiles, and links using only the installation.
- [ ] A moved installation passes the external consumer test.
- [ ] Missing dependencies and invalid package requests fail deterministically and diagnostically.
- [ ] Every reported success is backed by an actually executed test on the stated toolchain/platform.

Unchecked items are requirements, not claims of completion. Report only configurations and checks actually executed.

## 10. Neighboring-file responsibilities

| File | Authority |
|---|---|
| `CMakeLists.txt` | Repository-wide build modes, product configuration, and Level ordering |
| `Levels/Level_6_Game_Runtime_and_Execution/RuntimeBuild/CMakeLists.txt` | Defines/links/installs Runtime and generates package config/version artifacts |
| `cmake/GPlatformRuntimeConfig.cmake.in` | Installed package entry point: prerequisites, export loading, component validation |
| `GPlatformRuntimeTargets.cmake` | Generated imported target definitions and installed usage requirements |
| `GPlatformRuntimeConfigVersion.cmake` | Generated version and compatibility decision |
| Runtime package consumer tests | Validate the installed package from an independent CMake project |

The package config must remain a thin, relocatable boundary between the exported target graph and downstream consumers—not a second build system or parallel source of target truth.
