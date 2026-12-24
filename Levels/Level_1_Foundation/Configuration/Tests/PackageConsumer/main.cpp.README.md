# Package Consumer Entry Point — `main.cpp`

## 1. Purpose and ownership

This file is the source entry point of the **external installed-package consumer** for
`GPlatformConfiguration`. It is not an in-tree unit test, an implementation file of the
Configuration module, a package installer, or a test of private implementation details.

Its job is to prove, at the executable boundary, that a separately configured consumer can:

1. include the public Configuration API using its installed include path;
2. link only through the exported CMake target `GPlatform::Configuration`;
3. construct and use the public service without relying on repository-relative paths,
   private headers, implementation sources, or build-tree-only targets; and
4. return a deterministic process exit status that the surrounding CTest test can interpret.

The source must remain deliberately small and dependency-light. The comprehensive behavioral,
security, migration, persistence, concurrency, and recovery tests belong to the module's
dedicated test targets. This executable complements those tests by validating the public
package boundary from the perspective of a downstream project.

## 2. Required consumer contract

### 2.1 Public API only

The translation unit must include the canonical public umbrella header:

```cpp
#include <GPlatform/Configuration/Configuration.hpp>
```

It may include additional installed public headers only when the smoke scenario genuinely
needs them. It must never include:

- a header through a repository-relative path;
- anything from `src/`, `Tests/`, `cmake/`, or another private implementation directory;
- generated build-tree headers that are not installed as part of the package; or
- internal implementation types merely to make the consumer compile.

The test must not add the module's source `include/` directory manually. Doing so would mask
a broken installation layout.

### 2.2 Imported target only

The consumer project must obtain the package through
`find_package(GPlatformConfiguration ... CONFIG REQUIRED)` and link the executable to
`GPlatform::Configuration`.

The source file must not compensate for a broken package by adding raw library paths,
private compile definitions, source files from the producer, or platform libraries that
belong to the package's transitive link interface. Those requirements must be expressed by
the exported target and its package configuration.

### 2.3 Independent build directory

The consumer must configure and build in a clean directory outside the producer's build
tree. The installed prefix must be the only package-discovery prefix supplied to that
consumer. The source tree may be used only as the location of this consumer project itself;
it must not be used as an include or library search path.

A successful in-tree build is not evidence that an installed package is consumable.

## 3. Runtime behavior expected from this entry point

The program should execute a small, deterministic public-API scenario:

1. Construct a fresh `GPlatform::Configuration::ConfigurationService`.
2. Obtain a public `ConfigurationSnapshot` through `Snapshot()`.
3. Check only invariants that are guaranteed for a newly constructed service by the
   documented API contract. In particular, the initial revision must be the documented
   initial revision; the check must not depend on machine state, user profile contents,
   environment variables, wall-clock time, or a pre-existing configuration file.
4. Return `EXIT_SUCCESS` when every required invariant holds and `EXIT_FAILURE` when
   any invariant fails.
5. Avoid writing files, changing process-wide state, contacting services, reading secrets,
   or requiring elevated privileges.

The smoke program should not print success merely because construction did not throw. Its
exit code is the authoritative machine-readable result. Optional diagnostics must be concise,
must go to standard error on failure, and must never disclose configuration values, secret
material, filesystem credentials, or other sensitive data.

The consumer scenario must stay within the API guaranteed by the installed public headers.
It must not invent an expected value for an operation whose result is not specified by the
public contract.

## 4. What this test proves — and what it does not

### It proves when the complete CTest case passes

- the package was installed to the isolated test prefix;
- the package config file can be found by a clean downstream CMake configure;
- the requested package version is accepted under the requested compatibility mode;
- the exported `GPlatform::Configuration` target is present and usable;
- public headers are installed at the expected include path;
- the consumer compiles and links against the installed package rather than producer
  source files; and
- the resulting executable runs and reports success for its narrow smoke scenario.

These claims are valid only when the complete installed-package consumer CTest case passes.
Compilation of this source by an in-tree target alone does not establish them.

### It does not prove

This executable is not a substitute for dedicated tests of:

- configuration schema semantics, validation, or unknown-key policy;
- transaction atomicity, optimistic revision conflicts, or concurrent writers;
- persistence durability, unique temporary files, cross-process locking, or crash recovery;
- snapshot format compatibility, version persistence, or migration rollback;
- profile lifecycle, profile import/export, or profile authorization;
- DPAPI, Android Keystore, secret rotation, authenticated encryption, or access control;
- audit integrity, redaction, event delivery, or observer reentrancy;
- backup retention, restore previews, or selective recovery;
- platform path correctness across every supported operating-system configuration; or
- ABI compatibility across compilers, standard libraries, architectures, and build modes.

Those behaviors require their own focused tests with explicit setup, fault injection where
appropriate, and assertions against observable outcomes. Do not expand this smoke executable
into a monolithic integration suite.

## 5. Exit-status contract

| Exit status | Meaning |
|---|---|
| `EXIT_SUCCESS` (normally 0) | Every invariant explicitly checked by this consumer passed. |
| `EXIT_FAILURE` (normally non-zero) | Construction or a required public-contract invariant failed. |

The process must not return success after swallowing an exception or ignoring a failed
operation. If future scenarios introduce operations returning `ConfigurationResult`, the
consumer must inspect their success state and fail closed; it must not treat a default or
empty result as success.

## 6. CMake and package responsibilities around this source

The adjacent `CMakeLists.txt` owns downstream package discovery and executable linkage.
The adjacent `RunInstalledPackageConsumer.cmake` owns the install/configure/build/run
orchestration and incompatible-major-version rejection. This source must not duplicate
those responsibilities.

The producer package is responsible for installing:

- the public `GPlatform/Configuration` header tree;
- the `GPlatform::Configuration` imported target and its correct include interface;
- the package config and version files;
- all required transitive dependency declarations; and
- platform-specific runtime or integration assets required by the supported package contract.

The exported target must carry the usage requirements needed by an external consumer.
A downstream project should not need to know the producer's source layout or manually
reconstruct its dependency graph.

The package-consumer test should be exercised for each supported toolchain/platform
configuration. A Windows success does not establish Android package correctness, and an
Android success does not establish Windows DPAPI linkage or runtime correctness.

## 7. Determinism, isolation, and hygiene

The program must be deterministic and safe to run repeatedly:

- no dependence on the current working directory;
- no writes to the repository, installed prefix, home directory, or shared machine state;
- no reliance on an already configured producer build directory;
- no network access or external process invocation;
- no random values or time-based assertions;
- no test-order dependency;
- no assumptions about the user's existing configuration; and
- no secret values in logs, assertions, or diagnostics.

If a future package smoke scenario needs a temporary resource, it must use a uniquely owned
temporary location, clean it on every exit path, and avoid deleting anything it did not
create. Such a scenario should be added only when it verifies a real public package contract.

## 8. Failure diagnostics

A failure should identify the failed invariant without exposing implementation details or
sensitive data. Diagnostics should be actionable, for example:

- service construction failed;
- the initial snapshot violated its documented invariant; or
- a required public operation returned failure.

Do not report that the package is fully correct when only this small scenario passed.
The surrounding CTest result should be described precisely as an installed-package
consumer smoke test.

## 9. Maintenance rules

When the public API or package contract changes:

1. Re-read the installed public headers and package export configuration.
2. Confirm that the scenario still uses only supported public API.
3. Update this document if the consumer's purpose, assumptions, or acceptance criteria
   change.
4. Keep assertions tied to documented guarantees, not current implementation accidents.
5. Keep the source independent from the producer's private files.
6. Preserve a clean downstream configure/build/run path.
7. Add deeper behavior to focused tests instead of making this executable stateful or
   environment-dependent.

A change to this source is incomplete if it compiles only because the producer's source
include directory or private target is visible.

## 10. Acceptance checklist

- [ ] Only installed public headers are included.
- [ ] The consumer links only to `GPlatform::Configuration`.
- [ ] No producer source, private include path, or private library path is required.
- [ ] A clean install prefix is used.
- [ ] A clean downstream configure succeeds.
- [ ] The downstream executable builds and links.
- [ ] The executable runs and returns the expected exit status.
- [ ] Repeated runs are deterministic and do not mutate user or repository state.
- [ ] An incompatible major package version is rejected by the surrounding test.
- [ ] Results are reported only for the platform/toolchain actually tested.

## 11. Relationship to neighboring files

| File | Responsibility |
|---|---|
| `main.cpp` | Minimal downstream C++ consumer and runtime smoke assertion. |
| `CMakeLists.txt` | Finds the installed package and links the consumer to the exported target. |
| `RunInstalledPackageConsumer.cmake` | Installs the producer, configures/builds the isolated consumer, and checks version rejection. |
| `../../CMakeLists.txt` | Registers the installed-package consumer test with CTest. |
| `../../cmake/GPlatformConfigurationConfig.cmake.in` | Defines package discovery and transitive dependency loading. |
| `../../CMakeLists.txt` | Defines the library target, public include interface, install rules, and exported target. |

The governing principle is simple: **this file must behave like a real downstream customer
of the installed Configuration package, not like code that has privileged access to the
GPlatform repository.**
