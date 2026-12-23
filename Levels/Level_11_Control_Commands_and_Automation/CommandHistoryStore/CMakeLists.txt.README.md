# CMakeLists.txt — CommandHistoryStore Build Contract

> **Document type:** Normative build-system specification  
> **Owning system:** Level 11 — Control, Commands and Automation  
> **Scope:** The CMake contract for the `CommandHistoryStore` module  
> **Canonical build entry point:** Repository-root `CMakeLists.txt`  
> **Language baseline:** C++20  
>
> This document defines the build behavior that this module is required to provide. It is a target-state contract, not a report of the current implementation and not evidence that every capability described here has already been implemented.

## 1. Purpose and authority

The module-level `CMakeLists.txt` is the authoritative declaration of how `CommandHistoryStore` participates in the GPlatform build graph. It must make the module independently understandable to CMake, its consumers, test tooling, package/install tooling, and maintainers.

Its responsibilities are deliberately limited to build composition:

- Declare the module's public build target and its supported consumer-facing name.
- Publish the canonical public include directory and language requirements.
- Declare only genuine build dependencies of the module.
- Define the module-owned test executable(s), their dependencies, and their CTest registration.
- Apply compiler options only to the targets that own them.
- Integrate with the repository-wide test, configuration, sanitizer, and installation policies.
- Preserve the dependency direction and ownership boundaries of Level 11.

The file must not implement storage behavior, choose runtime history paths, define data schemas, execute commands, grant permissions, or own application lifecycle. Those concerns belong to the C++ API and the systems that own them.

The module README describes the product and data contract. This document describes the build contract. Neither document substitutes for executable implementation or tests.

## 2. Architectural placement and dependency direction

`CommandHistoryStore` belongs to:

`Levels/Level_11_Control_Commands_and_Automation/CommandHistoryStore/`

It is a persistence-facing component of Level 11's command-control domain. It records trustworthy command lifecycle facts supplied by the systems that own command validation and execution. It is not the source of truth for the state of a scene, asset, project, runtime, or other domain object.

The intended dependency direction is:

```text
Level 11 command lifecycle owners
  (command processing / transaction / scheduling / automation)
                         |
                         | publish confirmed, typed history facts
                         v
              CommandHistoryStore
                         |
                         | C++ standard library and filesystem facilities
                         v
                  C++20 runtime
```

The history store must not acquire dependencies on:

- Scene or World mutation implementations.
- Command execution engines or command processors.
- Command authorization or policy engines.
- Dependency-graph planners or command schedulers.
- UI, editor, renderer, audio, video, or platform-window targets.
- Runtime hosts or application composition targets.
- A second logging, audit, or undo/redo implementation.

A consumer may link both the history target and the domain target that produces history events. That does not make the history store a dependency owner for the producer.

The build graph must remain acyclic. The store must never link back to a consumer that reports events to it.

## 3. Public target contract

### 3.1 Canonical target

The module must expose one stable build target:

- Build target: `GPlatformCommandHistoryStore`
- Namespaced consumer alias: `GPlatform::CommandHistoryStore`
- Public include root: `${CMAKE_CURRENT_SOURCE_DIR}/include`
- Public header include spelling: `GPlatform/Scene/CommandHistoryStore.hpp`
- Required language feature: `cxx_std_20`

The namespaced alias is the preferred spelling for new consumers. The unnamespaced target remains the concrete target used by the repository build.

### 3.2 Header-only target semantics

The public implementation is currently supplied by a header and uses standard-library facilities. While that remains true, an `INTERFACE` library is the correct target type:

- It publishes include directories, compile features, and any genuine interface requirements.
- It does not invent a binary artifact or compile an empty library.
- It does not force consumers to link unrelated implementation targets.
- It allows the public header to remain usable by independent consumers.

The module must not change to `STATIC`, `SHARED`, or `OBJECT` merely to make the target appear more substantial.

If non-inline implementation sources are introduced in a future architectural change, the build target must be converted deliberately to a compiled library. That change must preserve the canonical target and alias, define symbol/export behavior where needed, add the real source files, update install/export rules, and verify downstream linking. The CMake file must never list source files that do not exist or manufacture placeholder translation units.

### 3.3 Include propagation

The module's own public include directory is a public usage requirement. It must be expressed through target properties rather than global `include_directories()`.

For a relocatable package, the target should distinguish build-tree and install-tree include paths:

- Build tree: the module's local `include` directory.
- Install tree: the canonical include destination selected through `GNUInstallDirs`.

No repository-root shadow include tree, absolute developer-machine path, generated working-directory path, or unrelated module's private include directory may be published as part of this target.

A consumer must obtain the public header by linking the target, not by copying include paths from this module's internal directory layout.

### 3.4 Language and compile requirements

C++20 is a public requirement and must be expressed using `target_compile_features(... INTERFACE cxx_std_20)` for the header-only target.

The module must not globally set `CMAKE_CXX_STANDARD`, alter the compiler toolchain, override the repository's CRT selection, or weaken the language standard for other modules.

The root project remains responsible for selecting the platform toolchain, architecture, global C++ policy, CRT, and sanitizer profile. The module consumes those policies.

## 4. Dependency declaration

The history store should have no non-standard runtime dependency unless a concrete, reviewed requirement justifies one.

The current public API uses C++ standard-library facilities for paths, streams, synchronization, strings, containers, and time. Those requirements are supplied by the selected C++20 toolchain and must not be represented as artificial GPlatform target dependencies.

If a future implementation adopts an external persistence backend, the CMake contract must:

1. Identify the dependency and the exact feature that requires it.
2. Make the dependency explicit and reproducible through the repository's dependency-management policy.
3. Link it at the narrowest correct visibility.
4. Avoid leaking private backend headers or compile definitions into the public interface.
5. Define supported platforms and package-discovery behavior.
6. Test configuration failure when a required dependency is absent.
7. Preserve a documented backend-neutral public API where the architecture requires it.

A dependency must never be added merely because another Level 11 module uses it.

## 5. Test build contract

### 5.1 Opt-in policy

The module's tests are controlled by the repository-wide `GPLATFORM_BUILD_TESTS` option. Tests must not be built by default when that option is disabled.

The module must not introduce a competing test switch, silently force tests on, or change the user's cache selection.

CTest must be enabled by the owning top-level configuration before test registration is evaluated, or enabled by the module in a way that is consistent with the repository's single test policy. The module must not rely on accidental directory ordering for test discovery.

### 5.2 Test target

The module owns the test executable:

`GPlatformCommandHistoryStoreTests`

The test executable must:

- Compile the module's real test source files.
- Link the public `GPlatformCommandHistoryStore` target.
- Receive its public include path and C++20 requirement through target usage requirements.
- Avoid linking the editor, renderer, runtime host, or command execution targets unless a separately named integration test genuinely requires them.
- Use only dependencies required by the tests themselves.
- Be built only when `GPLATFORM_BUILD_TESTS` is enabled.

A unit test for the store must exercise the public store API. It must not replace the store with a fake implementation and then claim to test persistence.

### 5.3 Compiler diagnostics for tests

Test-only compiler options must be applied to the test executable, not globally.

For MSVC, the test target should use the repository's established strict diagnostics and language-conformance settings, including:

- `/W4`
- `/permissive-`
- `/Zc:__cplusplus`
- `/utf-8`

For non-MSVC compilers, use the corresponding supported warning set, such as `-Wall`, `-Wextra`, and `-Wpedantic`.

Assertions or the selected test framework's checks must remain active in test configurations. If the test source uses the C assertion facility, the test target must explicitly prevent `NDEBUG` from disabling those checks in configurations where it would otherwise be defined. Compiler-specific switches must be guarded by compiler identity; MSVC flags must never be passed to GCC or Clang.

The module must not override the global MSVC runtime policy. Test and production targets must inherit the same CRT selection made by the root project, including the repository's AddressSanitizer configuration where supported.

### 5.4 CTest registration

The unit suite must be registered with a stable, namespaced test name:

`GPlatform.CommandHistoryStore`

The registration must include meaningful labels for filtering and reporting, at minimum the command-history and persistence domains. A bounded timeout must prevent a stuck test from blocking the entire suite indefinitely.

The timeout must be generous enough for supported CI and developer environments but finite. It must not be used to conceal deadlocks or slow tests.

The module must not start, dispatch, or otherwise trigger GitHub Actions. CI execution policy belongs to the repository owner and its explicitly controlled workflows.

## 6. Required verification coverage

CMake is responsible for making the real test suite buildable and discoverable. The test source files are responsible for proving behavior. A target or CTest entry is not proof that the behavior is correct.

The module's unit-test suite should be expanded to cover the following contract areas as implementation becomes available.

### 6.1 Record model and validation

- Valid and invalid record fields.
- Stable, unique record identifiers.
- Supported outcome values and rejection of unknown values.
- Timestamp boundaries and deterministic injected timestamps where applicable.
- Empty strings, maximum supported strings, oversized fields, and oversized records.
- Diagnostic-count and diagnostic-size boundaries.
- Unicode, UTF-8, Arabic, and embedded newline preservation.
- Invalid or inconsistent record data rejected without partial persistence.

### 6.2 Persistence and restart

- Append followed by read from the same store.
- Reopen from a new store instance and recover committed records.
- Multiple sequential appends with stable ordering.
- Empty and newly created stores.
- Missing parent directory and directory-creation failures.
- Read-only paths, permission failures, and unavailable storage.
- Short writes, interrupted writes, and flush failures where failure injection is supported.
- Preservation of previously committed records when a later append fails.
- Explicit and documented durability guarantees; a stream flush alone must not be described as a hardware-stable commit unless the implementation provides and verifies that guarantee.

### 6.3 Corruption and recovery

- Invalid file header and unsupported format version.
- Truncated frame header and truncated final payload.
- Invalid frame lengths and configured size-limit enforcement.
- Malformed fields, invalid enum values, and trailing frame data.
- Corruption in an earlier committed frame.
- Recovery behavior that distinguishes a recoverable incomplete tail from corruption in committed history.
- Preservation and reporting of valid records before a damaged region.
- No silent conversion of corruption into an empty successful history.

### 6.4 Concurrency and process boundaries

- Concurrent append attempts from multiple threads.
- Concurrent readers and writers under the documented consistency model.
- Multiple store instances addressing the same file.
- Stable identifiers under concurrent writes.
- Lock lifetime and deadlock resistance.
- Cross-process coordination if the product claims multi-process writer support.
- Explicit rejection or documented limitations where cross-process safety is not provided.

A process-local mutex must never be documented as a cross-process lock.

### 6.5 Query behavior

- Empty and non-empty search expressions.
- Case behavior and documented Unicode search semantics.
- Matching and non-matching command, target, summary, and other indexed fields.
- Stable result order.
- Bounded/paged reads for long histories as the query API evolves.
- Distinguishing a valid empty result from an I/O or corruption error.

### 6.6 Clear, retention, and privacy

- Clear behavior and failure reporting.
- Safe behavior when a reader or writer is active.
- Explicit distinction between clearing user history, retention expiry, archival, and audit-log deletion.
- Sensitive-data redaction before persistence.
- No secret leakage through error messages or test diagnostics.
- Project/session scope isolation where the record model supports it.
- Export and backup behavior must preserve privacy and record integrity.

### 6.7 Compatibility and integration

- Format-version recognition and migration tests.
- Backward compatibility fixtures for every supported persisted format.
- Unknown future versions rejected safely.
- Integration with the command lifecycle producer through its public contract.
- Recording only confirmed execution facts, not inferring success from request acceptance.
- Relationship preservation for retries, transactions, rollback, compensation, and recovery events.
- No command execution as a side effect of reading, searching, exporting, or importing history.

Integration suites should be named and labelled separately from the isolated store unit suite. Their CMake linkage must reflect real integration dependencies rather than making the core store depend on all Level 11 modules.

## 7. Installation and package contract

The public header is part of the module's supported public interface. Installation must preserve its canonical include spelling:

`GPlatform/Scene/CommandHistoryStore.hpp`

The build must not install tests, temporary data, build products, private implementation files, or repository-only documentation as public headers.

When GPlatform's package/export mechanism is applied to this target, it must:

- Export the namespaced target consistently as `GPlatform::CommandHistoryStore`.
- Publish only relocatable install include paths.
- Preserve the C++20 usage requirement.
- Avoid exporting source-tree absolute paths.
- Include every real transitive public dependency and no private test dependency.
- Be consumable from a clean external build directory after installation.

If the repository does not yet provide a package/export flow for this target, the module must not claim that installation or downstream package consumption has been verified. The CMake contract should remain ready for integration with the repository's canonical packaging policy rather than inventing a separate package format.

## 8. Build configuration and platform behavior

The module must remain portable within the platforms supported by the owning GPlatform product and its selected C++20 standard library.

The CMake file must not:

- Hard-code a developer's local filesystem paths.
- Write generated files into the source tree.
- Depend on the current working directory for header discovery or test data.
- Assume Windows-only APIs for a standard-library-only store.
- Introduce platform-specific compiler options without guarded conditions.
- Change global warning, sanitizer, CRT, or language settings.
- Require the Windows editor merely to build the isolated store unit tests.
- Create a hidden dependency on another level's private source directory.

Tests must use unique temporary paths, deterministic cleanup, and controlled fixtures. They must not overwrite a developer's real command history or share a fixed temporary filename across concurrently running test processes.

If platform-specific persistence guarantees differ, those differences must be represented explicitly in implementation and test configuration. CMake must not imply a stronger durability guarantee on a platform than the implementation can provide.

## 9. Configuration and failure behavior

Configuration should fail early and clearly when a required source file, public include directory, or mandatory dependency is missing.

The build must not silently omit the test executable when tests are enabled, silently downgrade C++20, or continue with an incomplete public target.

Optional features may be disabled only when their absence is explicit and does not weaken the core store contract. The unit test target is optional under the repository test switch; the public library target is not optional in a normal desktop GPlatform build that includes Level 11.

CMake diagnostics should identify the failing module or dependency and provide actionable context. They should not expose secrets or machine-specific sensitive information.

## 10. Expected module layout

The build contract is designed around this logical layout:

```text
CommandHistoryStore/
├── CMakeLists.txt
├── CMakeLists.txt.README.md
├── README.md
├── include/
│   └── GPlatform/
│       └── Scene/
│           └── CommandHistoryStore.hpp
└── tests/
    └── CommandHistoryStoreTests.cpp
```

The layout may evolve when real implementation or test suites are added. CMake must list only files that actually exist and must not require every future test category to be placed in one source file.

As the test suite grows, it may be split into focused sources or subdirectories for unit, persistence, concurrency, failure-recovery, security, and integration coverage. Each executable must have a clear ownership boundary and a meaningful CTest name/label set.

## 11. Relationship with the repository root

The repository-root `CMakeLists.txt` owns global configuration and decides when this module enters the build graph.

The root build is responsible for:

- Selecting the toolchain, platform, architecture, C++ standard policy, and MSVC runtime.
- Defining `GPLATFORM_BUILD_TESTS` and the compatibility relationship with `BUILD_TESTING`.
- Selecting supported sanitizer and build profiles.
- Establishing CTest availability before module tests are registered.
- Adding the module once at its canonical path.
- Applying repository-wide package, installation, and verification policy.

The module-level file is responsible for:

- Declaring the module target.
- Publishing its own usage requirements.
- Declaring its test target and CTest registration.
- Applying module-local compiler options and test labels.
- Declaring its own installation contribution when the repository package policy calls for it.

Neither file should duplicate the other's ownership. The root must not re-declare the module's tests or public include directories, and the module must not redefine global project policy.

## 12. Developer usage

A consumer inside the GPlatform build should link the canonical target:

```cmake
target_link_libraries(MyConsumer
    PRIVATE
        GPlatform::CommandHistoryStore
)
```

The consumer should include the public API using its stable include spelling:

```cpp
#include <GPlatform/Scene/CommandHistoryStore.hpp>
```

To configure a test-enabled build, use the repository's top-level test option:

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON
cmake --build build --config Debug --target GPlatformCommandHistoryStoreTests
ctest --test-dir build -C Debug -R "^GPlatform\\.CommandHistoryStore$" --output-on-failure
```

These commands describe the intended developer workflow. They are not a claim that configuration, compilation, or tests have been run successfully in a particular environment.

## 13. Definition of done

The module's CMake integration is complete only when all applicable conditions are demonstrably satisfied:

1. One canonical target represents the store.
2. A stable namespaced alias is available to consumers.
3. The public include path is propagated through target usage requirements.
4. C++20 is declared as a target feature.
5. The target type accurately reflects the implementation model.
6. No unrelated domain, UI, runtime, or editor dependency is introduced.
7. The repository-wide test switch controls test construction.
8. The test executable links the real public target.
9. Compiler options are scoped and compiler-appropriate.
10. The CTest test is discoverable, labelled, and time-bounded.
11. CTest enablement order is correct and deterministic.
12. Tests use isolated temporary data and cannot overwrite real user history.
13. Persistence, corruption, concurrency, recovery, privacy, and compatibility behavior have meaningful test coverage as those capabilities are implemented.
14. Installation/export rules, when provided by the repository, are relocatable and preserve the public API.
15. Clean out-of-source configuration does not create source-tree artifacts.
16. The module configures and builds under each claimed supported toolchain.
17. No build or test result is claimed without an actual run and captured evidence.

A successful CMake configure proves only that the build graph could be generated. A successful compile proves only that the selected targets compiled. A passing CTest run proves only the assertions exercised by those tests. None of these alone proves production durability, crash consistency, cross-process safety, privacy, or complete integration.

## 14. Maintenance rules

- Keep this document synchronized with the actual module CMake contract.
- Keep product/data guarantees in `README.md`; do not duplicate the entire product specification here.
- Update the owning Level 11 documentation when target names, public interfaces, or dependency boundaries change.
- Review root-level and module-level CMake changes together whenever test or package policy changes.
- Do not add placeholder targets, empty source files, fake tests, or fabricated dependency declarations.
- Do not make a test pass by disabling the check that is meant to prove behavior.
- Do not claim a target is installed, exported, independently buildable, or platform-portable until the corresponding build/package verification has been performed.
- Preserve the single-owner rule: CommandHistoryStore persists command-history facts; command systems own command interpretation, authorization, execution, scheduling, transactions, and domain effects.

**Governing principle:** CMake must make the real CommandHistoryStore contract explicit, minimal, testable, and consumable. It must not conceal missing implementation behind target declarations or make build success appear to prove runtime guarantees.
