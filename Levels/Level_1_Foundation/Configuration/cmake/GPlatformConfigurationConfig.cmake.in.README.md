# GPlatformConfigurationConfig.cmake.in — Package Discovery Contract

## 1. Purpose and ownership

This document defines the required product contract for:

`Levels/Level_1_Foundation/Configuration/cmake/GPlatformConfigurationConfig.cmake.in`

The file is the **CMake package configuration template** for the installable
`GPlatformConfiguration` library. It is consumed indirectly by downstream
projects through:

```cmake
find_package(GPlatformConfiguration CONFIG REQUIRED)
```

It is not the module's build definition, a runtime configuration file, a
configuration schema, or a place to implement Configuration service behavior.
Its responsibility is deliberately narrow and critical: make the installed
Configuration package discoverable, relocatable, dependency-complete, and
safe to consume from an independent CMake project.

The template is owned by Level 1 / Configuration. Its generated counterpart
belongs in the package's install CMake directory; consumers must never need
the source checkout or the original template.

## 2. Required public contract

A correct installed package must provide the following stable contract:

| Contract item | Required behavior |
|---|---|
| Package identity | `GPlatformConfiguration` |
| Config file | `GPlatformConfigurationConfig.cmake` |
| Version file | `GPlatformConfigurationVersion.cmake` |
| Export file | `GPlatformConfigurationTargets.cmake` |
| Public imported target | `GPlatform::Configuration` |
| Required public dependency | `Threads::Threads` |
| Include interface | Installed public headers under the package prefix |
| Version compatibility | Same-major compatibility, as declared by the package version file |
| Component policy | No public components unless they are explicitly designed, exported, and tested |

The imported target is the supported consumption interface. Consumers should
link to `GPlatform::Configuration`, not to a guessed library filename,
source-tree path, private implementation target, or manually reconstructed
include directory.

## 3. Template responsibilities

### 3.1 Package initialization

The template must begin with CMake's package initialization expansion:

```cmake
@PACKAGE_INIT@
```

This is supplied by `configure_package_config_file()`. It establishes the
package-relative helpers and prefix handling needed for relocatable installs.
The template must not replace this with a hard-coded source, build, staging,
drive-letter, or absolute installation path.

The generated configuration must remain valid when the installation prefix
is moved after installation, provided the package's installed files move
together.

### 3.2 Dependency discovery

The template must load CMake's dependency helper before invoking
`find_dependency()`:

```cmake
include(CMakeFindDependencyMacro)
find_dependency(Threads REQUIRED)
```

Every dependency that appears in the public usage requirements of the
exported target must be discoverable before the exported targets file is
included. This is a transitive package contract, not an optional convenience.

Only dependencies genuinely required by the exported public interface belong
here. Private implementation dependencies must not be promoted to public
dependencies without a target-interface reason. Conversely, if a future
change makes another dependency part of the exported interface, the package
configuration and consumer tests must be updated together.

Do not use a locally available target as a substitute for dependency discovery:
an independent consumer must be able to configure from the installed package
without having first configured the GPlatform source tree.

### 3.3 Exported target loading

The generated config must include the targets export adjacent to itself:

```cmake
include("${CMAKE_CURRENT_LIST_DIR}/GPlatformConfigurationTargets.cmake")
```

Using `CMAKE_CURRENT_LIST_DIR` is essential. The path must be relative to
the installed config file, not to the caller's working directory and not to
the original repository.

The export must define the namespaced imported target
`GPlatform::Configuration`. The target must carry the installed include
directories, language feature requirements, and transitive link requirements
that consumers need.

The config template must not recreate the imported target manually, add
duplicate aliases, mutate the consumer's global build settings, or reach back
into the source tree.

### 3.4 Component validation

The package must finish with:

```cmake
check_required_components(GPlatformConfiguration)
```

This makes unsupported requested components fail package discovery rather
than being silently treated as available.

The package is a single public component today unless and until a separately
designed component model is implemented. If components are introduced later,
each supported component must have an explicit and truthful
`GPlatformConfiguration_<component>_FOUND` result, documented semantics,
and tests for both present and absent components. Never mark an unimplemented
component as found merely to satisfy a consumer.

## 4. Relationship with the owning CMake build

The template and the owning `Configuration/CMakeLists.txt` form one package
publication pipeline:

1. The module defines the `GPlatformConfiguration` build target.
2. The build target publishes the build-tree and install-tree usage
   requirements.
3. `configure_package_config_file()` generates the package config using this
   template and the selected install destination.
4. `write_basic_package_version_file()` generates the version-selection
   metadata.
5. `install(TARGETS ... EXPORT ...)` installs the library and associates it
   with the export set.
6. Public headers are installed under the configured include directory.
7. `install(EXPORT ... NAMESPACE GPlatform::)` publishes the namespaced
   imported target.
8. The generated config and version files are installed beside that export.
9. A clean downstream project discovers the installation using
   `find_package()` and links only the public imported target.

These steps must remain consistent. Changing the package name, export-set
name, export filename, namespace, target export name, install destination,
or version-file name requires a coordinated update to the template, owning
CMake file, consumer example, and package tests.

The package config must not assume that the module is built as part of the
GPlatform root project. It must also work when Configuration is installed
and consumed independently, subject to the module's declared platform
support.

## 5. Consumer usage

A downstream project should need only the installed package:

```cmake
cmake_minimum_required(VERSION 3.20)
project(ConfigurationConsumer LANGUAGES CXX)

find_package(GPlatformConfiguration 1.0 CONFIG REQUIRED)

add_executable(configuration_consumer main.cpp)
target_link_libraries(configuration_consumer
    PRIVATE
        GPlatform::Configuration
)
```

A consumer must not need to:

- add the GPlatform repository as a subdirectory;
- include headers from the repository's source tree;
- manually add the installation's internal include path;
- manually locate or name the library archive/shared library;
- call `find_package(Threads)` itself to repair an incomplete package config;
- know the build directory or the path used when GPlatform was originally built.

The package version request must be resolved through the installed version
file. A request for an incompatible major version must fail. A compatible
same-major request must be evaluated according to the version file's declared
compatibility policy; the config template must not override that policy.

## 6. Relocatability and installation integrity

A production-quality package must satisfy all of the following:

- All package-owned paths are derived from the installed package location or
  CMake's package initialization helpers.
- The targets export contains no leaked source or build directory paths.
- Public include directories resolve inside the installation prefix.
- The config, version, and targets files are installed together in the
  documented CMake package directory.
- The imported target exists exactly once and has the documented name.
- Required transitive dependencies are resolved before target import.
- A consumer can configure and build after the original build tree and source
  checkout are unavailable.
- Moving the install prefix does not invalidate package discovery.
- Debug/Release and multi-configuration generators resolve the correct
  installed artifacts through the exported target.
- Static and shared library variants, when supported, expose correct runtime,
  link, and platform requirements without consumer-side path reconstruction.

No absolute path from the machine that produced the package may be embedded
as a required consumer path.

## 7. Platform and dependency policy

The package config must reflect the support policy declared by the owning
module, not invent additional platform support.

The module currently declares Windows and Android as its supported build
platforms and rejects other platforms at configure time. The generated package
must therefore be validated for the supported Windows and Android toolchains,
including the Android ABI, platform level, and toolchain context used to
produce the package.

Platform-specific implementation libraries that are private to the library
must remain private where the linker/export model permits. Any platform
dependency that becomes part of the consumer-visible link interface must be
represented in the exported target contract and made available to the
consumer in the correct toolchain environment.

The Android Java bridge is an installed runtime/support artifact, not a
replacement for the CMake imported target. Its installation and packaging
requirements must remain documented by the owning module and tested
separately from basic CMake package discovery.

## 8. Security and side-effect boundaries

This file participates in build-system package discovery only. It must not:

- read, write, decrypt, or expose user configuration data;
- access DPAPI, Android Keystore, credentials, tokens, or secret stores;
- execute downloaded scripts or arbitrary commands;
- modify the consumer's cache or global compiler/linker policy without an
  explicit package contract;
- silently download dependencies;
- change environment variables or machine-wide configuration;
- write files outside normal CMake package initialization behavior.

Package discovery should be deterministic and safe to repeat. Failure to find
a required dependency or exported target must produce a clear configure-time
failure rather than leave a partially usable package.

## 9. Error handling and diagnostics

Errors should identify the failed package contract clearly. In particular:

- missing required dependencies must fail through `find_dependency()`;
- a missing or malformed targets export must fail during package loading;
- incompatible versions must be rejected by version selection;
- unsupported requested components must fail through
  `check_required_components()`;
- missing installed files must not be hidden by fallback paths into the
  repository or build tree.

Do not catch or suppress package-loading errors merely to let
`find_package()` appear successful. A package that was only partially loaded
is not a valid package.

## 10. Required verification strategy

The package config is not proven correct merely because the GPlatform module
itself configures or compiles. Verification must use a clean external
consumer and the installed artifact.

### 10.1 Required package tests

| Test | Expected proof |
|---|---|
| Install-tree discovery | A separate project finds the installed package with `find_package(GPlatformConfiguration CONFIG REQUIRED)`. |
| Imported target contract | `GPlatform::Configuration` exists and is linkable. |
| Public header consumption | The consumer includes public Configuration headers without source-tree include paths. |
| Transitive Threads dependency | The package resolves `Threads::Threads` itself. |
| Clean consumer build | The external consumer compiles and links using only the install prefix. |
| Version compatibility | A compatible 1.x request is accepted according to the generated version file. |
| Incompatible major | A 2.x request is rejected for the 1.x package. |
| Relocation | The installed prefix is moved and package discovery/build still succeed. |
| Source/build isolation | The consumer succeeds when source and original build directories are unavailable. |
| Missing dependency | Package discovery fails clearly when a required dependency cannot be resolved. |
| Component rejection | An unsupported required component is rejected. |
| Supported platforms | The install-and-consume path is exercised with supported Windows and Android toolchains. |

### 10.2 Existing test coverage to preserve

The Configuration test suite already contains an installed-package consumer
path under `Tests/PackageConsumer`, driven by
`RunInstalledPackageConsumer.cmake`. That path installs the build, configures
a separate consumer, builds it, and checks rejection of an incompatible
major version.

Any changes to this template must preserve that contract and extend it when
the package surface changes. The test's existence is not evidence that it
has passed in a particular environment; report execution results only after
the test has actually been run.

### 10.3 Failure and regression cases

The package verification suite should additionally exercise:

- a relocated install prefix with no stale original prefix;
- repeated `find_package()` calls in one consumer configure;
- a consumer that does not inherit GPlatform's parent-project targets;
- missing or corrupted targets export files;
- absent required dependencies;
- unsupported component requests;
- Debug and Release configurations where the generator supports them;
- Windows and Android package consumption in their supported toolchains;
- package generation and consumption from paths containing spaces;
- installation to a non-default prefix;
- stale build-tree paths accidentally appearing in exported properties.

Tests must inspect the actual generated and installed package, not merely
search the template text for expected strings.

## 11. Change-control rules

Any change to this template must be reviewed together with:

- `Configuration/CMakeLists.txt`;
- the exported target's `PUBLIC`, `PRIVATE`, and `INTERFACE` usage
  requirements;
- the generated version file policy;
- the install layout and public header layout;
- `Tests/PackageConsumer`;
- `Tests/PackageConsumer/RunInstalledPackageConsumer.cmake`;
- the Configuration test registration.

Do not add optional dependencies speculatively. Do not add components before
the module has real component boundaries. Do not expose implementation
targets as public API. Do not encode build-machine paths in the generated
package. Do not claim relocatability or external-consumer compatibility
without running the corresponding tests.

## 12. Acceptance criteria

This template is production-ready only when all of these statements are true:

1. It initializes a relocatable CMake package using `@PACKAGE_INIT@`.
2. It discovers every required transitive public dependency before importing
   targets.
3. It loads the installed targets export relative to its own directory.
4. It exposes the stable `GPlatform::Configuration` target.
5. It validates requested components without falsely advertising unsupported
   ones.
6. It is consistent with the package name, export names, namespace, version
   file, and install destination defined by the owning CMake build.
7. It contains no source-tree/build-tree or machine-specific absolute paths.
8. It performs no runtime Configuration work and has no secret-handling side
   effects.
9. A clean external consumer can discover, compile, and link the installed
   package.
10. Relocation, version rejection, dependency failure, and supported-platform
    consumption are covered by executable tests.

The authoritative implementation contract is the installed package behavior.
A short template is entirely appropriate when it enforces this complete
contract; line count or the number of CMake commands is not a quality metric.
