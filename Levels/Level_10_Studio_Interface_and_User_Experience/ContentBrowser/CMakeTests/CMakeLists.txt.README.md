# CMakeTests/CMakeLists.txt — ContentBrowser Test Build Contract

> **Document type:** Normative architecture, build-system, test-ownership, and quality contract  
> **Owner:** Level 10 — Studio Interface and User Experience / ContentBrowser  
> **Applies to:** `Levels/Level_10_Studio_Interface_and_User_Experience/ContentBrowser/CMakeTests/CMakeLists.txt`  
> **Repository:** `melissaslimane2020/GPlatform`  
> **Status:** Target-state specification. This document defines what the CMake file must guarantee; it is not a claim that every described test suite or capability already exists.

---

## 1. Purpose and authority

This file is the ContentBrowser-owned test-target declaration unit. Its responsibility is to translate the test sources owned by ContentBrowser into correctly configured, independently executable CMake targets and CTest registrations.

It is not production-library configuration, application composition, test implementation, a test runner, or a second repository-wide test framework. It must remain small, explicit, deterministic, and auditable.

This specification describes the required end state rather than treating the current file as the design ceiling. A capability described here is a requirement for the appropriate implementation phase, not evidence that the capability currently exists.

The governing repository-wide policy remains authoritative:

- `Levels/TEST_OWNERSHIP.md` defines test ownership and suite boundaries.
- `cmake/VerifyTestOwnership.cmake` enforces repository-level ownership invariants.
- The root `CMakeLists.txt` owns the global test opt-in and includes this directory from the repository test configuration.
- The ContentBrowser production target is configured by the parent `ContentBrowser/CMakeLists.txt`, not by this test-only file.

If this contract conflicts with a higher-level repository rule, the repository rule takes precedence and this document must be updated.

## 2. Architectural position

The intended configuration flow is:

1. The repository root defines the project, toolchain policy, production targets, and global options.
2. The root enables CTest only when `GPLATFORM_BUILD_TESTS` is enabled.
3. The root includes `ContentBrowser/CMakeTests` exactly once inside that test-enabled configuration.
4. The ContentBrowser production directory contributes its production source and public include interface to the owning production target.
5. This directory declares only ContentBrowser test executables, their target-specific configuration, their dependency links, and their CTest registrations.
6. CTest executes the registered tests from the generated build tree.

The expected dependency direction is:

```text
Repository root test configuration
              |
              v
ContentBrowser/CMakeTests/CMakeLists.txt
              |
              +---- ContentBrowser test sources
              |
              +---- GPlatformRuntime (exported production contracts)
              |
              v
         CTest registrations
```

The test build must consume the real production interfaces. It must not compile private copies of production implementation files to make a test pass.

## 3. Single responsibility

### 3.1 Responsibilities owned here

This file must:

- Declare one executable target for each independently meaningful ContentBrowser test executable.
- Associate each target with the exact test source files it owns.
- Link each executable to the production targets that provide the public APIs under test.
- Apply the repository's supported C++ language requirement where it is not already inherited from linked targets or project policy.
- Apply compiler-specific warnings, conformance options, and test assertion configuration conditionally and portably.
- Register each executable with CTest using a stable, unique test name.
- Apply meaningful labels, timeouts, resource constraints, and skip/opt-in policy to tests where justified.
- Preserve the global `GPLATFORM_BUILD_TESTS` opt-in boundary.
- Keep target names, test names, source ownership, and dependency declarations unambiguous.
- Make configuration failures actionable rather than silently omitting required tests.

### 3.2 Responsibilities explicitly excluded

This file must not:

- Add production sources to `GPlatformRuntime` or another production library.
- Define a second AssetRegistry, MediaLibraryService, or MediaProcessingService library.
- Add application or editor executable targets.
- Implement tests or embed test logic in CMake scripts.
- Duplicate production source compilation inside test executables.
- Re-declare global options, call `project()`, or reset global compiler/toolchain policy.
- Call `enable_testing()` as a substitute for the repository root's test configuration.
- Download dependencies, access the network, or mutate the source tree during configuration.
- Run tests, launch executables, or trigger CI workflows at configure or build time.
- Use broad source globs that silently change the test suite when files are added.
- Add unrelated Level 10 tests or tests owned by another level.
- Hide missing production targets behind fake interface libraries, empty targets, or conditional success paths.

## 4. Ownership boundaries and dependency contracts

ContentBrowser is a Level 10 user-facing system. Its tests may exercise behavior that is implemented by lower-level systems, but test ownership remains with the system whose contract is being verified or with the orchestration boundary responsible for the cross-system behavior.

The expected production dependency relationships include:

- **AssetRegistry:** owns asset identity, registry records, metadata, queries, and registry-level invariants.
- **MediaLibraryService:** owns project-scoped import, rename, move, copy, trash, and restore operations through its production contract.
- **MediaProcessingService:** owns media-analysis and derived-artifact processing contracts.
- **GPlatformRuntime:** provides the currently exported runtime contracts consumed by ContentBrowser.

The test CMake file must link the real exported target that supplies the public API. It must not assume that a header being reachable implies that the corresponding implementation is linked.

### 4.1 Dependency discipline

For each executable:

- Link only the targets required by the test's actual production dependencies.
- Prefer namespaced public targets when the owning module exports them.
- Use the established runtime target when the production contract is intentionally aggregated there.
- Do not link arbitrary system libraries to compensate for a missing dependency declaration in the production target.
- Do not add private include directories merely to bypass an incomplete public interface. Such a defect belongs to the owning production CMake configuration.
- Do not link a test executable to another test executable.
- Share test support through a dedicated support library only when multiple tests genuinely need the same compiled support implementation.

The desired dependency graph is acyclic and follows the production architecture. A test target may depend on production targets; production targets must never depend on test targets.

## 5. Test suite taxonomy

The test source layout and CTest registrations must preserve the repository's suite taxonomy.

| Suite | Purpose | Execution policy |
|---|---|---|
| Unit | Deterministic contracts of an individual ContentBrowser-owned unit | Normal test suite |
| Integration | Real interactions between ContentBrowser and its production dependencies | Normal or explicitly environment-gated |
| Concurrency | Race, ordering, cancellation, and synchronization behavior | Normal when deterministic and bounded |
| FailureRecovery | Partial failures, rollback, restart, and recovery guarantees | Normal when deterministic |
| Stress / Soak | Sustained workloads, large libraries, resource pressure, and long-running behavior | Explicit opt-in; never silently part of ordinary unit tests |
| Security | Path containment, untrusted input, traversal, symlink/reparse-point boundaries, and safe file operations | Normal deterministic security regression suite |
| Performance | Measurements and benchmarks, not correctness assertions | Separate benchmark option and benchmark directory |

A test must be classified by what it proves, not by its filename alone. An integration test must not be labelled a unit test merely to make it run in a faster preset.

The CMake file must register only suites whose source files and production behavior actually exist. It must not create empty executables, placeholder tests, or success-shaped tests for future work.

## 6. Required target design

Every executable must have:

- A stable, repository-unique target name prefixed consistently with `GPlatformContentBrowser`.
- An explicit list of source files.
- A direct link to the production target(s) required by those sources.
- The correct language standard or inherited compile feature.
- Warning and conformance settings appropriate to the active compiler.
- Debug assertion behavior consistent with the repository test policy.
- A stable CTest name prefixed with `GPlatform.ContentBrowser`.
- Labels describing its suite and subsystem.
- A finite timeout for tests that can block or wait on asynchronous work.
- No dependence on the current working directory unless the test explicitly establishes and documents it.

Names must distinguish unit, integration, concurrency, recovery, security, and stress executables where separate binaries provide useful isolation. A single executable may host several logically related test cases only when their fixtures, runtime, and failure isolation make that arrangement appropriate.

### 6.1 Target properties and compile options

Compiler flags must be guarded by compiler identity:

- MSVC options belong inside an `if(MSVC)` block.
- GCC/Clang options must be selected only when supported by the active compiler.
- Platform-specific definitions such as `WIN32_LEAN_AND_MEAN` and `NOMINMAX` must be applied only where appropriate, or through a documented platform interface target.
- The test assertion configuration must not rely on an MSVC-only switch being passed to every compiler.
- Warnings should be enabled without turning unrelated third-party headers into uncontrolled warning sources.
- The test target must use the same ABI, runtime-library, architecture, and configuration assumptions as the production targets it consumes.

Prefer target-scoped properties. Avoid directory-wide or global compiler mutations from this file.

### 6.2 C++ language level

The test executable must compile against the language level required by the public production API. The language level must be consistent with the owning production target; it must not independently lower the standard or silently select a newer, incompatible dialect.

Use `target_compile_features` or the repository's established target policy. Do not duplicate language-standard settings without a reason.

## 7. Source registration and test discovery

Source lists must be explicit. Each source file must have one clear owner and must be registered once in the relevant executable or support library.

The file must not use `file(GLOB ...)` or `GLOB_RECURSE` to auto-discover test sources. Explicit registration makes code review, ownership verification, and test-suite changes deterministic.

When a new test source is introduced, the change must include:

1. The source under the correct ContentBrowser-owned test directory.
2. A meaningful test implementation that exercises a real contract.
3. Explicit registration in this file or the owning suite's designated CMake file.
4. The required production dependency links.
5. A stable CTest registration and appropriate labels.
6. A corresponding update to documentation if the suite's responsibility or execution policy changes.

A source file must never be registered twice under different targets to work around target composition. If multiple test executables need shared implementation, compile that implementation once in an owning test-support target and link the support target.

## 8. CTest registration contract

Each test executable must be registered with `add_test(NAME ... COMMAND ...)` using the target name rather than a manually constructed executable path. This preserves generator- and configuration-aware executable resolution.

CTest names must be unique across the repository. Use a stable namespace such as:

- `GPlatform.ContentBrowser.Unit`
- `GPlatform.ContentBrowser.Integration`
- `GPlatform.ContentBrowser.Concurrency`
- `GPlatform.ContentBrowser.FailureRecovery`
- `GPlatform.ContentBrowser.Security`
- `GPlatform.ContentBrowser.Stress`

Only register a name when its corresponding executable exists.

### 8.1 Labels

Use labels to support targeted execution and reporting. Labels should include the owning system and the test class, for example `content-browser;integration` or `content-browser;security`.

Labels must be factual. Do not mark an ordinary deterministic test as stress, hardware, or performance work merely to exclude it from a default test preset.

### 8.2 Timeouts and asynchronous tests

Tests that wait for workers, media processing, filesystem operations, or external resources must have a finite timeout. The timeout must be generous enough for supported CI and developer machines but short enough to prevent indefinite hangs.

An asynchronous test must use a bounded deadline and fail with a diagnostic that identifies the incomplete operation. A timeout is a safety boundary, not a substitute for deterministic synchronization.

### 8.3 Working directories and fixtures

Tests must create their own isolated temporary project roots. They must not depend on a developer's existing project, repository working tree, or machine-specific absolute path.

If a test requires a working directory, declare it explicitly through CTest properties. Test fixtures must clean up after success and failure, and must not delete a path they did not create.

## 9. ContentBrowser test coverage expected from the build graph

The CMake file does not prove the behaviors below. It must make it possible to build and execute the real tests that prove them.

### 9.1 Registry and query integration

The suite should cover, through the public production interfaces:

- Asset discovery and registry refresh.
- Stable asset identity across registry persistence and migration.
- Metadata preservation and schema evolution.
- Case-aware or case-insensitive query behavior according to the documented contract.
- Sorting and filtering determinism.
- Duplicate detection based on verified content identity.
- Missing, moved, or externally modified assets.
- Empty, large, and partially unavailable libraries.

### 9.2 Media library operations

The suite should cover:

- Import from valid external files.
- Rejection of directories, missing files, and invalid sources.
- Rename, move, and copy within the project asset boundary.
- Collision handling without silent overwrite.
- Trash and restore across service reconstruction or application restart.
- Registry refresh after successful operations.
- Rollback and cleanup after injected failures.
- Preservation of asset identity where the product contract requires it.
- Accurate error reporting for partial failures.

### 9.3 Media processing integration

Where the real processing service is part of the tested contract, cover:

- Queue acceptance and rejection.
- State transitions and completion.
- Cancellation and shutdown behavior.
- Invalid, truncated, unsupported, and oversized media.
- Waveform or other derived output validation against its documented format.
- Corrupt or interrupted output handling.
- Reprocessing and cache invalidation.
- Resource limits and bounded worker behavior.

A test must validate the produced artifact's structure and values, not merely that a path exists or that a job reports `Completed`.

### 9.4 Security and filesystem boundaries

The suite must verify:

- Canonical path containment under the project asset root.
- Rejection of traversal and absolute-path escapes.
- Symlink and Windows reparse-point behavior according to the supported platform contract.
- No-overwrite semantics and collision races.
- Malformed persisted manifests and hostile metadata.
- Safe handling of invalid identifiers and filenames.
- No deletion outside the owned project boundary.
- Recovery behavior when filesystem operations fail between steps.

Security tests must use isolated temporary roots and must not access unrelated user files.

### 9.5 Concurrency and lifecycle

Where concurrent access is supported, cover:

- Multiple simultaneous queries and updates.
- Registry refresh while readers are active.
- Duplicate import or destination-collision races.
- Cancellation during queued and running processing.
- Shutdown while jobs are pending.
- Repeated start/stop cycles.
- No deadlocks, data races, use-after-free, or stale snapshots.

If the production contract does not promise concurrent mutation, tests must verify safe rejection or serialization rather than assume unsupported thread safety.

### 9.6 Failure recovery and durability

Where persistence is promised, cover:

- Process restart after successful operations.
- Interruption between filesystem mutation and registry refresh.
- Failed manifest writes and corrupt records.
- Rollback failure reporting.
- Recovery from partially completed trash, restore, import, move, and copy operations.
- No false success when durable state could not be committed.

Failure injection must target real seams in production code. Tests must not simulate recovery by directly rewriting internal state in a way that bypasses the operation being verified.

### 9.7 Stress and performance

Stress suites should exercise large libraries, many metadata records, repeated queries, concurrent processing, and sustained lifecycle transitions. They must be opt-in and bounded.

Performance benchmarks must be kept separate from correctness tests. Do not encode fragile machine-specific timing thresholds as ordinary CTest pass/fail conditions. Benchmark output must report workload, environment, sample count, and measurement units.

## 10. Test quality and observability

A registered test must have meaningful assertions and actionable failure messages.

The test design should prefer:

- Deterministic fixtures and synthetic media generated by the test.
- Temporary directories unique to the test process or invocation.
- Explicit cleanup with error-aware handling.
- Bounded waits instead of unbounded sleeps.
- Assertions on identity, contents, metadata, and state transitions.
- Verification of both successful and rejected operations.
- Failure injection at real production boundaries.
- No dependence on network access or non-hermetic external services for ordinary tests.
- No reliance on a test's execution order relative to another test.

A process exit code of zero is necessary but not sufficient evidence of broad product correctness. CMake registration is not proof that a test was built, executed, or passed.

## 11. Platform and configuration matrix

The test build must respect the supported project configurations.

At minimum, configuration should be evaluated across the supported combinations of:

- Windows/MSVC configurations used by the project.
- Debug and Release configurations.
- The repository's supported architecture targets.
- Sanitizer-enabled configurations where supported by the toolchain.
- Test-enabled and test-disabled configurations.

Platform-specific integration tests must be clearly marked and gated by explicit options or environment prerequisites. Missing hardware, devices, codecs, or operating-system capabilities must produce an explicit skip or a clearly documented unavailable state; they must not produce fabricated success.

The test CMake file must not force a platform or toolchain choice. It must not introduce compiler flags that make configuration fail on a supported non-MSVC toolchain.

## 12. Global options and opt-in behavior

The repository root owns `GPLATFORM_BUILD_TESTS`. This file must assume it is included only from the root's test-enabled branch and must not redefine the option.

Expensive suites may use narrowly scoped options only when the repository has an established naming and policy convention. Such options must default safely, be documented, and never silently disable ordinary correctness tests.

Stress, soak, benchmark, hardware, and destructive integration work must not be mixed into the default fast unit-test path.

With `GPLATFORM_BUILD_TESTS=OFF`, no ContentBrowser test executable or CTest entry should be introduced by this directory. Production ContentBrowser configuration must continue to work independently.

## 13. Configuration correctness and diagnostics

CMake configuration must fail clearly when a required production target is missing or when a required test source is absent. It must not silently skip required tests through broad `if(TARGET ...)` guards.

Conditional registration is appropriate only for a genuinely optional platform capability or an explicitly optional suite. The reason must be documented in the CMake file or the suite contract.

Use quoted paths and target-based commands. Prefer `${CMAKE_CURRENT_SOURCE_DIR}` for paths owned by this directory and `${PROJECT_SOURCE_DIR}` only for deliberate repository-root references. Avoid dependence on the caller's current source directory.

The file must not mutate source files, generate checked-in artifacts, or write persistent test data during configure.

## 14. Relationship to neighboring CMake files

### Parent `ContentBrowser/CMakeLists.txt`

The parent owns production composition: production sources, public include directories, and the production target integration. It must not duplicate test executable declarations that belong here.

### Repository root `CMakeLists.txt`

The root owns global options, dependency ordering, CTest enablement, and the single inclusion point for this directory. This file must not add itself to the build a second time.

### `Levels/TEST_OWNERSHIP.md`

This file is the local implementation of the repository's ownership policy. Any suite reclassification or movement must update the ownership document and its verification expectations as part of the same change.

### `cmake/VerifyTestOwnership.cmake`

The verifier's current invariants include rejecting active system tests in retired root `tests/Core`, rejecting CMake references to that retired path, and detecting duplicate C++ source registrations in the repository root test build. ContentBrowser changes must preserve these invariants.

### ContentBrowser production and test sources

The tests must compile against the public headers and production implementations owned by ContentBrowser and its dependencies. CMake must not compensate for missing production API or implementation by compiling an alternative copy.

## 15. Required invariants

The following are release-blocking invariants for this file:

1. The test directory is included only when the repository test option is enabled.
2. The directory is included exactly once.
3. Every executable has an explicit and valid source list.
4. Every executable links the real production target(s) that implement the exercised contract.
5. No production implementation source is duplicated in a test executable.
6. Every registered CTest name is unique and maps to a real executable.
7. Compiler options are guarded by compiler capability and platform.
8. All potentially blocking tests have finite timeouts.
9. Test data is isolated from the repository and user projects.
10. Stress, benchmark, and hardware-dependent tests follow explicit opt-in policy.
11. Test ownership remains within ContentBrowser unless the orchestration boundary is explicitly different.
12. No fake target, placeholder test, silent omission, or configure-time execution is used to create an appearance of coverage.
13. Test-disabled production builds remain unaffected.
14. CMake configuration is deterministic and does not require network access.
15. A passing CMake configure is never reported as proof that the tests passed.

## 16. Verification strategy

The following checks define how the CMake contract should be validated. They are verification requirements, not claims that they have been executed by this documentation change.

### Configure checks

- Configure with `GPLATFORM_BUILD_TESTS=OFF` and verify that production configuration does not create ContentBrowser test targets.
- Configure with `GPLATFORM_BUILD_TESTS=ON` and verify that every required ContentBrowser test target is generated.
- Configure supported generators and toolchains to detect unguarded compiler-specific flags.
- Verify that missing required targets or sources fail with actionable diagnostics.

### Build checks

- Build each ContentBrowser test target independently.
- Build the aggregate test configuration.
- Build the production target without tests.
- Build supported Debug and Release configurations.
- Build supported sanitizer configurations where available.

### CTest checks

- List tests and verify stable names, labels, and registration count.
- Run the ContentBrowser unit suite independently.
- Run integration, security, concurrency, and recovery suites independently.
- Confirm stress and hardware-dependent suites are excluded unless explicitly enabled.
- Confirm every potentially blocking test has a finite timeout.
- Preserve test output and failure diagnostics in the normal CTest report.

### Ownership checks

- Run the repository's `GPlatform.TestOwnershipContracts` test through the user's chosen manual test process.
- Confirm no source is compiled twice by competing ContentBrowser targets.
- Confirm no ContentBrowser test source has migrated into retired repository-root test locations.
- Confirm this directory remains the only owner of its test-target declarations.

### Evidence discipline

A reviewer must report separately:

- CMake configuration result.
- Build result per target/configuration.
- CTest discovery result.
- Test execution result and passed/failed/skipped counts.
- Sanitizer result, if actually run.
- Platform and toolchain used.

Do not infer test success from target existence, successful configuration, a source file's presence, or a CI workflow definition.

## 17. Recommended implementation shape

The exact target inventory must follow the real source inventory and the repository's current target names. The following is a structural illustration, not a command block to copy blindly and not a claim that all named test sources already exist:

```cmake
# Included by the repository root only when GPLATFORM_BUILD_TESTS is enabled.
# ContentBrowser owns these test targets; production targets are configured by
# the parent module and must already be available.

add_executable(GPlatformContentBrowserUnitTests
    "${PROJECT_SOURCE_DIR}/Levels/Level_10_Studio_Interface_and_User_Experience/ContentBrowser/tests/Unit/..."
)

target_link_libraries(GPlatformContentBrowserUnitTests
    PRIVATE
        GPlatformRuntime
)

target_compile_features(GPlatformContentBrowserUnitTests PRIVATE cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformContentBrowserUnitTests PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
    )
endif()

add_test(
    NAME GPlatform.ContentBrowser.Unit
    COMMAND GPlatformContentBrowserUnitTests
)

set_tests_properties(GPlatform.ContentBrowser.Unit PROPERTIES
    LABELS "content-browser;unit"
    TIMEOUT 30
)
```

The ellipsis above is deliberately illustrative. A real CMake file must contain concrete, existing source paths. Do not commit this illustration as an executable target or invent test files to match it.

For the current source organization, the implementation may retain one consolidated test executable until there is a real need and real source coverage to split it. Suite separation must improve isolation and diagnosis, not merely increase target count.

## 18. Change-management rules

Any change to this file must be reviewed for:

- Ownership correctness.
- Target and CTest name uniqueness.
- Source registration uniqueness.
- Correct production dependency linkage.
- Compiler and platform portability.
- Test-enabled and test-disabled behavior.
- Test classification and opt-in policy.
- Runtime cost and timeout selection.
- Consistency with the parent module, root CMake configuration, and `Levels/TEST_OWNERSHIP.md`.

When a production target is renamed or moved, update the dependency reference in the same change and verify the actual target exists. When a test source is moved, update the explicit source path and ownership documentation. When a suite is added, include real test behavior rather than an empty target.

Do not weaken a test or remove its registration solely to make a build pass. Diagnose the production contract, fixture, or toolchain issue and document any justified platform limitation.

## 19. Current repository observation (baseline, not target-state approval)

At the time this document was prepared from the repository's `main` tree:

- The ContentBrowser test CMake file declares `GPlatformContentBrowserTests`.
- It registers `ContentBrowserTests.cpp` as `GPlatform.ContentBrowser`.
- The executable links `GPlatformRuntime`.
- The root test configuration includes this directory under `GPLATFORM_BUILD_TESTS`.
- The parent ContentBrowser CMake file contributes the production implementation and public include directory to `GPlatformRuntime`, and explicitly leaves test target creation to this directory.
- The repository has a central test ownership document and a CMake ownership verifier.

The baseline is intentionally separated from the target-state requirements above. In particular, the existence of one executable does not establish that all unit, integration, concurrency, failure-recovery, security, and stress requirements are covered. The current test source's assertions are evidence only for the scenarios it actually exercises.

This section must be refreshed when the build graph changes. It must never be used as a reason to preserve an architectural limitation.

## 20. Definition of done

This file is ready for production use only when:

- Its inclusion boundary and single-owner role are correct.
- All required test targets are concrete, explicit, and linked to real production interfaces.
- Test registration is unique, deterministic, and discoverable by CTest.
- Compiler-specific configuration is portable across supported toolchains.
- Test-disabled builds remain free of test targets.
- Suite classification, opt-in rules, labels, and timeouts are correct.
- Ownership verification passes in the manually executed test process.
- Each claimed behavior is backed by a real test that exercises the production contract.
- Build and execution evidence is recorded without exaggeration.

**Final principle:** this CMake file is the enforceable build-graph boundary for ContentBrowser tests. It must make real tests buildable and discoverable, preserve ownership and dependency integrity, and expose missing coverage honestly. It must never manufacture the appearance of quality through target names, empty executables, duplicated code, or unexecuted test registrations.
