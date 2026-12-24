# RunInstalledPackageConsumer.cmake — Installed Package Consumer Contract

## 1. Purpose

`RunInstalledPackageConsumer.cmake` is the end-to-end CMake driver for proving that the **installed** GPlatform Configuration package can be consumed by an independent project.

Its responsibility is not merely to compile the library from its source tree. It must exercise the public distribution boundary:

1. install the already-configured Configuration build into an isolated staging prefix;
2. configure a consumer that knows only that prefix and the public package contract;
3. resolve the exported `GPlatform::Configuration` target and its transitive requirements;
4. compile and link the consumer without private source-tree include paths or manually reconstructed library dependencies;
5. verify package-version compatibility and incompatibility behavior;
6. fail deterministically, with enough context to identify the failed phase.

The script is an integration-test driver. It is not a package implementation, a substitute for the package config/version files, or a mechanism for compiling the module directly from its source tree.

## 2. Product-level guarantee

A successful run should provide evidence for this narrowly defined guarantee:

> A separately configured CMake project can discover, configure, compile, and link against the installed GPlatform Configuration package through its supported public CMake target and declared package metadata.

The guarantee is intentionally bounded. It does not by itself prove runtime correctness of every Configuration feature, Android device behavior, Windows DPAPI behavior, ABI compatibility across arbitrary toolchains, or successful installation on every supported platform. Those require their own tests.

## 3. Position in the test architecture

The script belongs to the Configuration package-consumer fixture and is registered by the module's test CMake configuration as the `GPlatformConfigurationInstalledPackageConsumer` CTest test.

The intended relationship is:

- the Configuration module build produces the installable target and package metadata;
- the install step stages the distribution into a dedicated prefix;
- `PackageConsumer/CMakeLists.txt` describes an independent downstream project;
- `PackageConsumer/main.cpp` includes a public Configuration header, constructs a public service object, and links through `GPlatform::Configuration`;
- this script orchestrates the stages and converts any failed stage into a failing CMake script/CTest result.

The consumer must remain deliberately small. Its purpose is to validate the package boundary, not duplicate the module's unit or security suites.

## 4. Inputs and their contract

The driver receives its paths and optional toolchain settings as CMake variables. The caller must provide valid, non-empty values for the required inputs.

| Variable | Contract |
|---|---|
| `GPLATFORM_BINARY_DIR` | Absolute or otherwise unambiguous path to the configured Configuration build tree containing the install rules. |
| `GPLATFORM_SOURCE_DIR` | Configuration module source root; used only to locate the checked-in external-consumer fixture. |
| `GPLATFORM_TEST_PREFIX` | Dedicated staging root owned by this test invocation. It must not identify the source tree, build tree, user install prefix, or a shared production installation. |
| `GPLATFORM_GENERATOR` | Optional generator to use for the independent consumer build. When omitted, CMake's normal generator selection applies. |
| `GPLATFORM_TOOLCHAIN_FILE` | Optional toolchain file; when provided, it must be forwarded as a single CMake argument. |
| `GPLATFORM_ANDROID_ABI` | Optional Android ABI to preserve the target platform configuration. |
| `GPLATFORM_ANDROID_PLATFORM` | Optional Android platform/API level to preserve the target platform configuration. |
| `GPLATFORM_CONFIG` | Optional multi-configuration build configuration, such as the configuration selected by the outer build. |

Required path variables must be validated before any destructive filesystem operation. Optional variables must be ignored when undefined or empty; they must never create malformed command-line arguments.

All paths must be quoted as complete CMake arguments. Paths containing spaces, non-ASCII characters, or platform-specific separators must remain valid.

## 5. Required execution lifecycle

### 5.1 Validate the invocation

Before installation, validate that all required variables are defined and usable. Report the missing variable by name. Reject unsafe or ambiguous staging locations rather than attempting cleanup against them.

The script must not silently substitute the source directory, build directory, repository root, or a global installation prefix for a missing test prefix.

### 5.2 Prepare an isolated staging area

The test prefix and consumer build directories must be dedicated to this invocation. The driver may remove stale contents only inside the explicitly designated test-owned staging area.

Cleanup must be constrained to the validated prefix. It must never recursively delete a parent directory, the source tree, the configured build tree, a user-selected install prefix, or a shared cache.

If concurrent invocations are supported, each invocation must receive a unique staging directory or an explicit lock. One run must not remove or overwrite another run's files.

### 5.3 Install the configured package

Invoke CMake's install operation against `GPLATFORM_BINARY_DIR`, with the isolated prefix as the destination.

Installation failure is fatal. The diagnostic should identify the install phase and preserve useful command output. A failed install must prevent all later consumer stages from running.

The test must consume the installed result. It must not add the module's source `include` directory, source files, build-tree target exports, or other private paths to make the consumer succeed.

### 5.4 Configure an independent consumer

Configure the fixture under a fresh binary directory beneath the test prefix. The consumer's package search path must point to the staging prefix.

The consumer must discover the package using the installed Config package and link to the documented imported target:

`GPlatform::Configuration`

The consumer must not use internal target names, source-tree aliases, direct library file paths, private implementation headers, or manually supplied transitive dependencies that the installed package is responsible for exporting.

Forward generator and toolchain/platform settings only when supplied. Each setting must be passed as one correctly quoted argument. Do not leak unrelated outer-build cache variables into the independent consumer.

### 5.5 Build the consumer

Build only after configuration succeeds. Preserve the selected configuration for multi-configuration generators.

A build failure is fatal and must be reported as a consumer-build failure, distinct from package discovery/configuration failure.

The successful build must compile and link the external executable against the installed package. Merely finding a package config file or compiling a source file without linking the imported target is insufficient.

### 5.6 Verify package-version behavior

The fixture must exercise the package's declared version policy:

- an exact request for the installed supported version must configure successfully;
- a request for a different major version must be rejected when the package declares same-major compatibility;
- the negative case must be judged by the configure result, not by matching localized or generator-specific diagnostic text;
- a negative test must use its own clean binary directory so cached package discovery cannot influence the result.

The expected installed package version must come from the package's actual version contract. If the package version changes, the fixture and its documented expectation must be updated together; the test must not accidentally validate a stale hard-coded version.

### 5.7 Report and clean up

Each phase must have a distinct failure boundary: validation, staging preparation, installation, consumer configuration, consumer build, and compatibility rejection.

Diagnostics should identify the phase and relevant paths while avoiding unnecessary environment dumps or disclosure of secrets that might appear in toolchain/cache values.

On success, the script should return success only after every required positive and negative assertion has passed. Cleanup policy must be explicit: retain failure artifacts when useful for diagnosis, and remove successful temporary data only when doing so cannot erase evidence required by the surrounding test harness.

## 6. Package contract exercised by this test

The installed package is expected to provide:

- a discoverable `GPlatformConfigurationConfig.cmake`;
- a package version file expressing the supported compatibility policy;
- an exported targets file in the package's CMake package directory;
- the namespaced imported target `GPlatform::Configuration`;
- public headers under the documented include layout;
- the library artifact for the selected platform/configuration;
- transitive public requirements expressed by the exported target rather than hidden consumer-side setup.

For the current module contract, the public consumer links to `GPlatform::Configuration` and uses C++20. The package must propagate the requirements needed by that target to a downstream project. A consumer must not need to call `find_package(Threads)` independently merely to compensate for an incomplete exported target contract when Threads is a public dependency of the library.

Platform-specific package behavior must remain truthful. A package built for a supported platform must expose the artifacts and requirements for that platform; the consumer test must not imply support for platforms the module explicitly does not support.

## 7. Isolation and reproducibility requirements

The driver should be deterministic and independent of the caller's current working directory.

- Resolve fixture paths from the supplied module source root, not from the process working directory.
- Use a clean consumer binary directory for every logically distinct configure attempt.
- Do not rely on an existing user package registry, an unrelated installed copy, or an ambient build-tree package path.
- Make the intended staging prefix the authoritative package-discovery location.
- Avoid inheriting stale CMake cache entries between positive and negative cases.
- Quote all paths and preserve spaces.
- Propagate only the generator, toolchain, ABI, platform, and build configuration settings required to reproduce the outer target environment.
- Keep temporary files within the test-owned prefix.
- Make failure output actionable without depending on exact wording emitted by a particular CMake version.

Where CMake package registries or ambient search paths could cause the consumer to resolve another installation, the test harness should disable or constrain those sources so that the staged package is the one actually tested.

## 8. Failure semantics

The driver must fail closed. A missing prerequisite, failed install, failed configure, failed build, or unexpectedly accepted incompatible major version is a test failure.

It must never convert an error into success because output was suppressed, because an expected-failure command emitted a nonzero result for an unrelated setup error, or because a later phase happened to succeed using a different package.

The negative compatibility test is meaningful only if it reaches package-version resolution. The consumer fixture and its required CMake environment must be valid independently of the requested major version; otherwise the test could pass for the wrong reason. The harness should therefore distinguish a genuine incompatibility rejection from failures caused by malformed arguments, missing generators, invalid toolchains, or an unusable consumer project.

## 9. Security and filesystem safety

This script executes CMake commands and removes/recreates test directories. Its inputs therefore form a filesystem and process-execution boundary.

Required safeguards:

- validate the staging prefix before recursive deletion;
- refuse dangerous roots and paths that overlap the source or build trees;
- never derive a destructive path from an untrusted package name or an unchecked relative path;
- quote every path and pass arguments as CMake list elements rather than constructing shell command strings;
- do not invoke a shell for CMake operations;
- do not print secrets or dump the full environment;
- do not follow a cleanup strategy that can escape the test-owned directory through an unexpected path;
- preserve nonzero process exit results and fail closed.

The script must not modify repository files, user configuration, global package registries, or installed packages outside its staging prefix.

## 10. Maintenance rules

Any change to the package's public target name, package name, version policy, install layout, public dependency graph, consumer fixture, or platform matrix must be reflected in this integration test and its surrounding documentation in the same change.

The script should remain orchestration-focused. Package metadata belongs in the package configuration/version templates; public API usage belongs in the consumer fixture; test registration belongs in the test CMake configuration.

Do not add fake package files, mock imported targets, hard-coded library locations, or source-tree escape hatches to make the consumer pass.

## 11. Acceptance criteria

The driver is fit for its role when all of the following are demonstrated:

1. Missing required inputs are rejected before destructive operations.
2. Installation targets only the validated test prefix.
3. The consumer configures from the installed prefix in an independent binary directory.
4. The consumer includes public headers and links through `GPlatform::Configuration`.
5. The exported target supplies the public compile and transitive link requirements.
6. The consumer builds under the selected generator and configuration.
7. Toolchain and Android target settings are forwarded correctly when applicable.
8. An exact supported package-version request succeeds.
9. A different-major request fails specifically because of the package compatibility contract.
10. Positive and negative configuration attempts cannot contaminate each other's caches.
11. Paths containing spaces are handled correctly.
12. Parallel invocations cannot delete or overwrite one another's staging areas, or concurrency is explicitly serialized.
13. Every failure is reported at the phase where it occurs, with a nonzero test result.
14. No source-tree or build-tree shortcut can make a broken installed package appear valid.
15. The test makes no claim about runtime, platform, or security behavior outside the evidence it actually exercises.

## 12. How to run and interpret it

The supported entry point is the registered CTest test:

`GPlatformConfigurationInstalledPackageConsumer`

Run it from the configured build tree using CTest and the appropriate configuration selection for the generator. The script is invoked with the paths and platform settings supplied by the test registration; it is not intended to be run by manually inventing paths or pointing it at an arbitrary installation.

A passing result means the installed-package consumer contract described above passed for that configured build environment. It does not mean that every Configuration test passed, that a Windows or Android runtime test ran, or that all supported toolchains and architectures were validated.

## 13. Evidence boundary

This document defines the required behavior and acceptance contract for the driver. It is not a test report and does not assert that every criterion is already implemented or has been executed successfully.

Only report a criterion as proven when the corresponding test has actually run and its result has been observed. In particular, source inspection, successful package installation, successful consumer compilation, and successful platform runtime execution are distinct levels of evidence and must not be conflated.
