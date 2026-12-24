# CoreEngineRuntime CMake Build Contract

> **Document type:** Normative build-system specification  
> **Scope:** `Levels/Level_1_Foundation/CoreEngineRuntime/CMakeLists.txt`  
> **System:** GPlatform — Level 1 Foundation  
> **Language baseline:** C++20  
> **Build-system baseline:** CMake 3.25 (inherited from the repository root)  
> **Status:** Architectural requirements and verification contract; this document does not claim that every requirement is already implemented.

---

## 1. Purpose

The CoreEngineRuntime CMake file is the authoritative build description for the Level 1 application/platform lifecycle host. It must define one coherent, consumable CMake target for the runtime boundary, express its real compile and link requirements, expose only supported public headers, register focused tests when testing is enabled, and participate safely in the repository's installation and package-export model.

It is not the repository's top-level build orchestrator. It must not configure unrelated levels, choose the user's compiler/toolchain, silently enable tests, or duplicate the responsibilities of FoundationComposition, FoundationHealth, or Level 6 EngineRuntime.

The build description must be reproducible, relocatable, generator-independent where the platform permits, explicit about ownership, and fail early when a required dependency or source is missing.

## 2. Architectural ownership

CoreEngineRuntime belongs to **Level 1 — Foundation**. Its responsibility is the application/platform lifecycle boundary that registers and coordinates Foundation services.

Its build target must preserve these boundaries:

- **CoreEngineRuntime:** public lifecycle-host API, lifecycle state integration, runtime snapshot surface, health integration, and the implementation that composes those facilities.
- **FoundationComposition:** service registration, dependency planning, service lifecycle orchestration, rollback, service snapshots, diagnostics, and metrics. CoreEngineRuntime consumes this implementation; it must not compile a second copy or recreate its state machine.
- **FoundationHealth:** health registry and health-report contracts. CoreEngineRuntime integrates its own lifecycle probe and exposes health evaluation; it does not replace the health subsystem.
- **FoundationContracts / Subsystems:** shared identifiers, results, descriptors, dependency contracts, and other lower-level public types.
- **Level 6 EngineRuntime:** game/simulation execution, frame scheduling, worlds, rendering, and gameplay. These are not CoreEngineRuntime source ownership and must not be pulled into this target merely to make a link succeed.
- **FoundationSDK and product hosts:** downstream consumers of the supported Foundation interface. They should consume exported targets rather than source paths or private implementation details.

The CMake dependency direction must remain acyclic: CoreEngineRuntime may depend on lower-level Foundation targets; lower-level Foundation targets must never depend back on CoreEngineRuntime.

## 3. Target contract

The module must expose one real compiled library target. Its canonical downstream target name should be:

```cmake
GPlatform::CoreEngineRuntime
```

The implementation target should have a stable internal name and an explicit `EXPORT_NAME` so that build-tree and installed-package consumers see the same canonical name.

If repository compatibility requires existing names such as `GPlatform::Level1CoreEngineRuntime` or `GPlatform::Level1::CoreEngineRuntime`, they may remain as documented aliases to the same implementation target. They must never create additional libraries, duplicate compilation, or divergent public interfaces.

The target contract must specify:

1. A single implementation target with a stable logical identity.
2. C++20 as a public compile-feature requirement.
3. Public include directories through separate build and install interfaces.
4. Explicit public link dependencies for types or symbols required by consumers.
5. Private link dependencies for implementation-only details.
6. Stable export metadata and a package namespace.
7. Position-independent code when required by the repository's shared-library/package policy.
8. No global compiler flags or directory-wide include paths that leak into unrelated targets.

Consumers must not need to know the module's source-tree location to use its public API.

## 4. Source and header ownership

The source list must be explicit and reviewed. Every compiled translation unit must have one owning CMake target.

The lifecycle implementation belongs to this module. FoundationComposition and FoundationHealth implementations remain owned by their respective modules and are consumed through targets.

Public headers must be installed under the documented include prefix, preserving their directory structure. Private implementation headers, tests, fixtures, generated files, and internal build scripts must not leak into the public include tree.

The build must fail during configuration or generation when a required source or public header is absent. It must not silently omit a required implementation file, use broad source-tree globbing as an implicit ownership mechanism, or compile another module's source file directly to bypass its target.

When new source files are added, the change must update the owning target's source list and the relevant tests in the same change.

## 5. Dependency declaration and link semantics

Dependencies must be expressed through CMake targets, not guessed library names, manually copied include paths, or assumptions about build order.

The intended dependency surface is:

| Dependency | Expected relationship | Reason |
|---|---|---|
| Foundation contracts / Subsystems | Public when exposed by public headers | Public API types must be usable by consumers |
| FoundationComposition | Public when its types or symbols are part of the public API; otherwise private | Lifecycle orchestration implementation |
| FoundationHealth | Public when health types are exposed in public headers | Runtime health reports and registry integration |
| Threads / platform libraries | Private unless public API requires them | Implementation-level platform support |
| Level 6 EngineRuntime | Not a dependency of this target | Separate ownership and higher-level execution |

The exact visibility must be derived from actual header inclusion and symbol usage. A dependency must not be made public merely to hide a missing direct include or an incomplete target contract.

The module must not reach into another module's private include directory. If a required contract is not publicly available, that contract must be corrected in its owning module.

CMake target dependencies must provide the necessary build ordering automatically. Manual target-order workarounds are not a substitute for correct `target_link_libraries` declarations.

## 6. Compiler and platform policy

The repository root owns the selected toolchain, platform configuration, architecture policy, C++ standard policy, runtime-library selection, and sanitizer profile. This module must respect those decisions.

The module may apply narrowly scoped warning options to its own implementation target:

- MSVC: `/W4`, `/permissive-`, and `/Zc:__cplusplus`.
- GCC/Clang-compatible compilers: `-Wall`, `-Wextra`, and `-Wpedantic`.

Warning-as-error and sanitizer behavior must follow repository-level policy rather than introducing conflicting local switches.

The module must not force a compiler, generator, architecture, CRT selection, or platform toolchain. Platform-specific source selection and libraries must be guarded by explicit platform conditions and must not contaminate consumers on other supported platforms.

The build contract must distinguish the platforms on which the repository supports the complete application from platforms on which an individual Foundation library can be built independently. A portable C++ interface must not be documented as proof that every product host is portable.

## 7. Test integration

Tests must be opt-in through the repository's established `GPLATFORM_BUILD_TESTS` policy. The module must not turn testing on globally or create test executables in a production-only build.

When tests are enabled, the module should register focused CTest cases covering the actual public contract, including:

- lifecycle initialization and startup ordering;
- pause and resume semantics;
- reverse-order stop and shutdown behavior as provided by the orchestrator;
- idempotent terminal shutdown;
- registration rejection after initialization begins;
- missing and invalid dependencies;
- initialization, start, stop, and shutdown failure propagation;
- rollback and cleanup behavior delegated to FoundationComposition;
- runtime snapshots and service snapshots;
- health probe state transitions and aggregation;
- concurrent access and lifecycle serialization;
- repeated construction/destruction and failure-recovery paths.

Tests must be deterministic, isolated, and bounded by explicit timeouts. Test labels should describe what is genuinely exercised, not aspirational coverage. Concurrency tests must use synchronization primitives rather than timing assumptions. Failure tests should inject failures at defined boundaries and verify observable state and cleanup.

Assertions must remain active in test configurations. Test targets must link the production target, not compile a private copy of its source files. Test-only dependencies must not become transitive requirements of the production library.

A CTest registration proves only that a test is discoverable. It does not prove that the test was built or executed, that it passed, or that the runtime behavior is correct.

## 8. Installation, exports, and package consumption

The module must install its library artifacts and only its supported public headers using GNUInstallDirs variables. It must participate in the repository's agreed export set without creating duplicate export ownership.

The package contract must guarantee:

- a stable imported target name matching the build-tree target;
- correct include paths after installation to an arbitrary prefix;
- all required transitive dependencies discoverable by downstream consumers;
- no source-tree or build-tree absolute paths in installed interfaces;
- correct handling of static and shared library configurations supported by the repository;
- no installation of tests, fixtures, private headers, or transient generated files;
- compatibility between Debug/Release and the selected toolchain runtime policy.

The owning package layer must install the export set and package configuration exactly once. If this module contributes to a shared export set, it must not independently install a competing export file with overlapping target ownership.

A package-consumer verification must install to a clean temporary prefix, configure a separate consumer project using `find_package`, include the public header, link only the exported target, and build that consumer. An in-tree build alone is not evidence of installability.

## 9. Configuration inputs and behavior

The module should have as few options as possible. Repository-wide test, sanitizer, warning, runtime, and platform policies are inputs owned by the root project.

Any module-specific option must:

- have a precise documented meaning and safe default;
- be declared at the narrowest valid scope;
- avoid changing unrelated targets;
- be tested in both enabled and disabled configurations;
- fail with a clear diagnostic for unsupported combinations.

The module must not silently infer product behavior from the presence of arbitrary files or environment variables. Configuration failures must identify the missing target, unsupported platform, or invalid option that caused the failure.

## 10. Build graph and configuration invariants

A correct configuration must preserve all of the following invariants:

1. One CoreEngineRuntime implementation target exists.
2. Public aliases resolve to that same target.
3. Every source file has one owner.
4. Every linked target exists before it is consumed, through proper CMake directory and target relationships.
5. No dependency cycle is introduced among Foundation targets.
6. No Level 6, rendering, editor, player, or unrelated product implementation is compiled into this library.
7. Test targets exist only when the repository test option is enabled.
8. Production consumers do not inherit test-only libraries or flags.
9. Build and install include interfaces are distinct and relocatable.
10. The install/export graph is complete and has no duplicate target exports.
11. Configuration does not write generated artifacts into the source tree.
12. Reconfiguring the same build directory is safe and does not accumulate duplicate targets or test registrations.

## 11. Expected validation matrix

The module's verification record should report each configuration separately. A result in one configuration must not be generalized to all toolchains or platforms.

| Configuration | Required evidence |
|---|---|
| Tests OFF | Configure and build the production target without test executables |
| Tests ON | Configure, build, discover, and execute the module's CTest cases |
| Debug | Build and execute tests with assertions enabled |
| Release | Build production and test targets under the selected release policy |
| Install | Install to a clean prefix and inspect installed headers and libraries |
| Package consumer | Configure and link a separate consumer against the installed target |
| Sanitizer profile | Build and run the supported tests with the repository-selected sanitizer |
| Reconfigure | Configure twice in the same out-of-source build directory |
| Dependency failure | Verify a missing required target produces a clear configuration error |
| Source ownership | Verify no duplicate compilation or cross-module source inclusion |

Illustrative Windows commands, to be run in a developer's configured environment:

```powershell
cmake -S . -B build/core-runtime -A x64 -DGPLATFORM_BUILD_TESTS=ON
cmake --build build/core-runtime --config Debug --target GPlatformLevel1CoreEngineRuntime
ctest --test-dir build/core-runtime -C Debug -R CoreEngineRuntime --output-on-failure
cmake --install build/core-runtime --config Debug --prefix build/core-runtime-install
```

The target argument above must be adjusted to the implementation target's actual stable name. These commands are examples, not evidence that configuration, compilation, tests, or installation have succeeded.

## 12. Failure handling and diagnostics

CMake errors should be actionable and local to the violated contract. Missing required dependencies, unsupported compiler/platform combinations, invalid option values, or incomplete package prerequisites must stop configuration with a clear message.

The module must not suppress errors with broad `if(TARGET ...)` fallbacks when the dependency is mandatory. Optional integrations may be conditional only when their absence is an explicitly supported configuration.

Warnings caused by this module must be fixed at their source. The module must not globally disable warnings, weaken repository policies, or add compiler-specific flags to unrelated targets.

## 13. Security and supply-chain considerations

The build file must not download or execute arbitrary scripts during ordinary configuration. External dependencies must be declared and resolved through the repository's approved dependency mechanism with pinned or otherwise controlled versions.

Build and install paths must not expose credentials, tokens, private filesystem locations, or sensitive environment values in generated package metadata or logs.

Install rules must not copy arbitrary directories wholesale. Only reviewed public headers and intended library artifacts may be installed.

Generated files must remain in the binary tree. The module must not overwrite tracked source files or create configuration directories in the repository root.

## 14. Change-control requirements

A change to this CMake file must be reviewed for its impact on:

- target names and downstream consumers;
- public/private dependency visibility;
- source and header ownership;
- platform and compiler behavior;
- test discovery and test gating;
- install/export compatibility;
- Foundation dependency direction;
- build reproducibility and source-tree cleanliness.

Changes to public target names, exported include paths, or package dependencies are compatibility changes and must be coordinated with FoundationSDK and its consumers.

Do not add placeholder targets, empty libraries, fake tests, or conditional branches that make an incomplete implementation appear successful.

## 15. Definition of done

The CMake build contract is complete only when all applicable requirements below have evidence:

- [ ] One canonical compiled target and stable aliases are defined.
- [ ] The target contains the complete, explicitly owned implementation source set.
- [ ] Public headers and transitive dependencies are correctly declared.
- [ ] FoundationComposition and FoundationHealth are consumed through their owning targets.
- [ ] No Level 6 or product-host implementation is pulled into the Foundation runtime target.
- [ ] Compiler options are target-scoped and respect root policy.
- [ ] Tests are opt-in, linked to the production target, and accurately labeled.
- [ ] Lifecycle, dependency, failure, recovery, health, and concurrency behaviors have real tests where applicable.
- [ ] Install rules preserve the public include layout.
- [ ] Exported targets work from a clean external consumer project.
- [ ] Supported configurations have been configured, built, and tested with recorded results.
- [ ] No claim of success exceeds the evidence actually collected.

## 16. Relationship to adjacent documentation

This document specifies the **build-system contract** only.

- `README.md` describes the module's purpose, public API, lifecycle semantics, and user-facing integration.
- `ARCHITECTURE.md` (when present) describes runtime structure, ownership, state transitions, and component interactions.
- Test documentation describes test fixtures, scenarios, expected observations, and execution commands.
- The root build documentation describes repository-wide toolchain and build profiles.

These documents must agree on target names, public include paths, dependency direction, and test policy. If implementation changes, update the contract and its verification evidence rather than rewriting the specification to conceal a gap.

---

**Evidence boundary:** This specification describes the required end state. It is not a build log, test report, package-validation report, or assertion that all listed capabilities are currently implemented.
