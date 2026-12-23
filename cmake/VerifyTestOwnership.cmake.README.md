# VerifyTestOwnership.cmake — Test Ownership and Registration Governance Specification

**Document type:** Normative engineering specification  
**Canonical verifier:** \`cmake/VerifyTestOwnership.cmake\`  
**Canonical ownership policy:** \`Levels/TEST_OWNERSHIP.md\`  
**Build entry point:** repository-root \`CMakeLists.txt\`  
**CTest contract:** \`GPlatform.TestOwnershipContracts\`  
**Minimum CMake version:** 3.25 (must remain compatible with the repository's declared minimum)  
**Scope:** repository-wide source, target, registration, and ownership invariants for automated tests

> This document defines the required architectural contract and the intended quality bar for the verifier. It is not a claim that the current CMake script already implements every control described here. A static ownership check is not proof that tests compile, execute, pass, provide meaningful assertions, or cover production behavior.

---

## 1. Mission

\`VerifyTestOwnership.cmake\` is GPlatform's repository-level test-governance verifier. It must ensure that every active test has one explainable architectural owner, is located within that owner's approved Level/system boundary, is built by the intended CMake target, and is registered with the appropriate test runner when its build profile enables it.

The verifier exists to prevent test code from becoming an unowned repository-wide collection, being compiled repeatedly by unrelated targets, bypassing the module that owns the behavior, or being counted as coverage merely because a source file exists.

It must provide deterministic, fail-closed evidence for these questions:

1. Is every active test source located under its declared owning Level/system?
2. Does each test have exactly one authoritative owner?
3. Is each test executable or test-support target declared by the owning system's CMake configuration, except for explicitly declared repository-level integration tests?
4. Does each test target link the owner target(s) whose behavior it verifies?
5. Is each active test registered with CTest, or explicitly classified as a non-CTest artifact such as a benchmark, fuzzer, fixture, helper executable, or manually invoked platform test?
6. Are test source files, test-support sources, and production implementation sources compiled with intentional, non-duplicated ownership?
7. Have retired test locations or stale build references to them reappeared?
8. Are suite classifications, opt-in policies, labels, timeouts, and platform constraints consistent with the ownership policy?
9. Can every violation be reported with the exact path, target/test identity, violated rule, and corrective direction?

The verifier is a repository-integrity guardrail. It is not a test framework, a C++ compiler, a CTest runner, a coverage engine, a test-quality judge, or a replacement for code review.

## 2. Architectural position

### 2.1 One behavior, one owner

Every production behavior belongs to one authoritative system. Tests of that behavior belong beside that system and must exercise its public or intentionally exposed test interface.

A test does not become owned by a module merely because its filename mentions the module, because its executable links a broad application target, or because it is stored in a directory named \`tests\`. Ownership must be explicit and consistent across:

- physical source location;
- owning system and Level;
- CMake declaration location;
- target linkage;
- CTest registration and suite classification;
- the ownership policy in \`Levels/TEST_OWNERSHIP.md\`.

### 2.2 Level placement is authoritative

Product systems and their tests live below a numbered Level:

\`\`\`text
Levels/
  Level_<number>_<level-name>/
    <OwningSystem>/
      CMakeLists.txt
      tests/ or Tests/
        Unit/
        Integration/
        Concurrency/
        Stress/
        FailureRecovery/
        Security/
        ...
\`\`\`

The exact case and suite layout may vary where an established system contract requires it. The important invariant is that the test remains inside the actual owning system. A repository-root \`tests/Core/\` directory is retired and must not be recreated as a general home for system behavior tests.

Repository-wide build governance remains in \`cmake/\`. A repository-level test is allowed only when its subject is genuinely repository-wide and its ownership is explicit; it must not be used as a shortcut for moving ordinary system tests out of their owner.

### 2.3 Ownership is different from orchestration

A cross-system test verifies a contract at an orchestration boundary. Its owner is the system responsible for coordinating that behavior, not an arbitrary participant and not a global catch-all test directory.

Such a test must:
- live under the orchestration owner's Level/system;
- declare every participating production target;
- state the cross-system behavior it protects;
- avoid recompiling another system's implementation source;
- be classified as Integration or another justified suite;
- document required platform, device, service, or environment prerequisites.

A test that only checks one module's contract must remain with that module even if other modules consume the same API.

## 3. Normative suite taxonomy

Every active test must have one primary classification. Additional CTest labels may describe secondary properties, but must not obscure the primary suite.

| Suite | Purpose | Typical location | Default execution policy |
|---|---|---|---|
| Unit | Deterministic behavior of one module or contract | \`tests/Unit\` or \`Tests/Unit\` | Normal test profile |
| Integration | Interaction among components at an owning orchestration boundary | \`tests/Integration\` | Normal unless environment-dependent |
| Concurrency | Ordering, synchronization, race and thread-safety contracts | \`tests/Concurrency\` | Normal when bounded and deterministic |
| Stress / Soak | Sustained load, capacity, long-running lifecycle and degradation | \`tests/Stress\` | Explicit opt-in |
| FailureRecovery | Fault injection, interruption, restart, rollback and recovery | \`tests/FailureRecovery\` or owner-defined equivalent | Normal when deterministic; expensive scenarios may be opt-in |
| Security | Authorization, isolation, malformed input, secret handling and security invariants | \`tests/Security\` | Normal where safe and deterministic |
| Compatibility | Backward compatibility, schema migration and stable API behavior | \`tests/Compatibility\` | Normal |
| Packaging / Consumer | Installed-package, exported-target and downstream consumer validation | Owner's \`tests/Package*\` or \`tests/Packaging\` | Explicit package-validation profile or normal CI profile |
| Fuzz | Property-based mutation and fuzz harnesses | \`tests/Fuzz\` or owner-defined location | Toolchain/profile dependent; generally opt-in |
| Benchmark | Measurement, profiling and performance baselines | \`benchmarks/\` or \`Tests/Benchmarks\` | Separate benchmark option; never silently treated as correctness CTest |
| Fixture / Support | Test data, helper programs, plugins and reusable test support | Owner-defined test support directory | Not automatically a standalone correctness test |

A source file's directory name is not enough to prove its semantics. The owner remains responsible for classifying the test honestly. The verifier may enforce declared classifications and location conventions, but it must not claim to understand test intent from a filename alone.

### 3.1 Opt-in rules

- Stress, soak, hardware, device, benchmark, fuzz, and destructive tests must have explicit enablement conditions.
- Opt-in tests must not be accidentally registered in the ordinary fast suite.
- An opt-in test must not silently disappear from all validation: its existence, owner, enablement option, and invocation instructions must remain discoverable.
- The root \`GPLATFORM_BUILD_TESTS\` policy is the repository-wide default for ordinary tests. A subsystem-specific option may narrow or extend a profile only when documented and consistent with the root policy.
- A subsystem must not default its ordinary tests to ON when the repository-wide test switch is OFF unless the independent profile is explicitly intended and documented.
- Hardware or platform prerequisites must be expressed as conditions, not hidden by unconditional test registration.

## 4. Ownership contract and canonical source of truth

### 4.1 Policy document

\`Levels/TEST_OWNERSHIP.md\` is the human-readable architectural policy. It defines the rules for placement, suite boundaries, reassignments, and regression gates.

The verifier must enforce stable, machine-checkable parts of that policy. It must not become a second independently maintained prose policy. If a rule changes, update the policy and the verifier's corresponding checks together.

### 4.2 Ownership manifest

The long-term design should use a small, explicit, reviewable ownership manifest or equivalent structured declarations. It should describe, at minimum:

- owner Level and system;
- repository-relative test source root(s);
- owner CMake entry point;
- canonical production target(s);
- allowed test target(s) or target naming pattern where justified;
- primary suite classification;
- CTest registration expectation;
- opt-in option/profile, if any;
- platform or environment constraints;
- approved exceptions and their rationale.

The manifest must be authoritative and must not be generated from filenames, current directory contents, or whichever CMake target happens to exist. Discovery can find candidates; only an explicit ownership declaration can establish ownership.

Avoid an unnecessarily large handwritten list of every test source when a stable owner-root declaration plus an explicit exception list can express the same invariant. Conversely, do not use broad wildcard ownership that allows a new test to drift into an unrelated system unnoticed.

### 4.3 Exceptions

Every exception must be:
- narrowly scoped to a path, target, test, or profile;
- justified by an architectural reason;
- assigned to a named owner;
- documented in the policy or manifest;
- covered by a regression test where feasible;
- removable when the exceptional condition ends.

No blanket exemption for a whole Level, all files named \`*Test*\`, every CMake file, or all repository-root files is acceptable.

Archived/legacy tests are not active tests. They must be explicitly excluded from active registration and must not be compiled into current test targets. Their history and replacement mapping belong in owner documentation. An archived source must never be treated as current coverage.

## 5. Required verification responsibilities

### 5.1 Input and repository-root validation

The script is a CMake script-mode program. Its required input is:

\`\`\`cmake
-DGPLATFORM_SOURCE_ROOT=<absolute-or-resolvable-checkout-root>
\`\`\`

It must:

- fail immediately if \`GPLATFORM_SOURCE_ROOT\` is missing or empty;
- resolve it to a canonical absolute path with CMake facilities supported by the repository minimum;
- verify that it is an existing directory and that expected repository anchors are present;
- normalize repository-relative paths to forward slashes for stable diagnostics;
- quote all path arguments and support checkout paths containing spaces;
- never depend on the caller's current working directory;
- never assume a developer-specific drive, home directory, environment variable, or build location;
- never write into or mutate the source tree.

An invalid or unreadable input is a failure, not a successful empty scan.

### 5.2 Retired locations

The verifier must reject active test sources under retired repository-root test locations, especially:

- \`tests/Core/\`;
- any other explicitly retired root-level system-test directory;
- duplicate legacy test trees that conflict with a numbered-Level owner.

The retired-path policy must be explicit. Do not forbid every directory named \`tests\`: owner-local test directories are expected and valid.

A scan must distinguish the source checkout from the binary tree and generated build output. Build artifacts, generated files, package staging directories, and external dependencies must not be mistaken for source-controlled tests.

### 5.3 Test source discovery and ownership

The verifier should discover candidate test sources using the repository's supported source extensions and owner-defined test roots. At minimum, C and C++ test source extensions must be considered deliberately (\`.c\`, \`.cc\`, \`.cpp\`, \`.cxx\`); additional languages must be added explicitly when adopted.

For each active candidate, verify:

- it is under exactly one declared owner;
- its owner path belongs to a numbered Level;
- it is not under a retired or archived-only path;
- it is not claimed by multiple owner declarations;
- its suite location/classification is valid;
- its owner has an appropriate CMake registration path or an explicit non-CTest classification.

A file name containing \`Test\`, \`Tests\`, \`Spec\`, or \`Benchmark\` is a discovery hint, not a reliable classifier. CMake source lists and explicit ownership declarations are authoritative. The verifier must document any limits of filesystem-based discovery.

### 5.4 CMake ownership and target declaration

The owner system's CMake configuration must declare its own test executables, support libraries, and registrations. The root CMake file should coordinate global options and add owner directories; it should not become the permanent registry of every module's private unit tests.

The verifier should establish, as far as practical with CMake-language inspection:

- the owning CMake entry point exists;
- test targets are declared within the owner boundary or an explicitly approved owner test subdirectory;
- a repository-root test target is limited to a genuinely repository-wide contract;
- a test target does not compile another system's production implementation source directly;
- shared test-support implementation is compiled once into an owner-controlled support target and linked by consumers;
- target names are unique;
- target dependencies refer to existing targets at generation time;
- the test links its owner target and all required participant targets for integration tests;
- the owner target is not replaced by a broad application executable merely to make private implementation details visible.

A raw text scan is not a complete CMake interpreter. The verifier must not claim to resolve arbitrary variable expansion, function/macro execution, generator expressions, conditional branches, aliases, or target properties unless it actually evaluates them. Prefer small explicit declarations and CMake-generated target metadata over brittle regex guesses.

### 5.5 CTest registration

For each test expected to be runnable through CTest, verify the existence of a corresponding \`add_test\` registration in the configuration where that test is enabled.

The registration contract should check:

- a stable, unique CTest name;
- an executable or supported test command that exists in the active configuration;
- the correct owner namespace/prefix where the repository adopts one;
- the primary suite label and relevant secondary labels;
- a bounded timeout for tests that can hang;
- correct opt-in gating;
- platform/environment conditions matching the test's real prerequisites;
- no accidental registration of archived sources or helper/fixture executables as correctness tests.

CTest registration proves discoverability by CTest, not successful execution. Only an actual CTest run can prove that a registered test started and passed in a particular build environment.

### 5.6 Duplicate compilation and source ownership

A production implementation source file must not be compiled independently into multiple test executables merely to avoid creating a reusable library.

The preferred model is:

\`\`\`text
Owning production implementation
          |
          v
   Owner production target
          |
          +------> Unit test executable
          |
          +------> Integration test executable
          |
          +------> Consumer/package test
\`\`\`

Where a source is intentionally test-only support, it must belong to one named support target. Multiple test executables may link that support target; they must not each compile the same support implementation source.

The verifier must distinguish:
- production source compiled by its owner library;
- test source compiled by its test executable;
- shared test-support source compiled by its support library;
- fixture source used as data or a plugin;
- generated source;
- benchmark/fuzzer source.

Duplicate source detection must use normalized repository-relative paths and must not report harmless repeated references to the same target as multiple compilation unless the build graph proves that duplication. The strongest check uses generated target/source metadata or a CMake registration API rather than parsing only the root \`CMakeLists.txt\`.

### 5.7 Suite labels, timeouts, and test properties

The owner should assign consistent CTest properties:

- labels identifying the owner/system and primary suite;
- \`TIMEOUT\` for tests that can block, wait on processes, or perform network/device work;
- \`RUN_SERIAL\` only when shared external state genuinely requires serialization;
- resource locks for tests that share a device, port, file, or external service;
- skip return codes only when a skip is semantically valid and reported distinctly;
- working directory and environment explicitly where required.

Do not use labels as a substitute for ownership. A label such as \`unit\` does not make a root-level test an owner-local unit test.

### 5.8 Platform and environment gating

The verifier must allow legitimate platform-specific tests while ensuring their conditions are explicit.

Examples include:
- Windows-only tests requiring MSVC, Win32 APIs, Direct3D, or Media Foundation;
- Android NDK or emulator/device tests;
- non-Windows transport tests;
- hardware audio/capture integration tests;
- tests requiring Python, external tools, a device, or a service.

A test excluded on the current platform must remain visible as an intentionally gated test in the ownership model. A platform condition must not be used to conceal an invalid owner path or a missing registration in platforms where the test should exist.

### 5.9 Archived and legacy tests

Archived tests are retained for audit/history, not as active test coverage.

The verifier must:
- exclude owner-designated archive paths from active test discovery;
- reject active CMake references to archived implementation/test sources unless explicitly approved for a migration test;
- prevent archived files from being silently counted as registered coverage;
- preserve replacement mappings in the owning system's archive README;
- avoid requiring obsolete headers or deleted implementations to compile.

Compatibility tests that intentionally exercise legacy formats are not automatically archives. They remain active tests when they verify a supported migration/compatibility contract and are registered by the current owner.

### 5.10 Failure diagnostics

Every failure must be actionable and deterministic. Diagnostics should include:

- verifier name and violated invariant;
- offending repository-relative path;
- owning Level/system expected;
- observed owner/target/test, if known;
- the reason the configuration is invalid;
- a concise corrective direction.

Sort discovered paths and findings before reporting. Do not depend on filesystem enumeration order.

The result contract is strict:

- **PASS:** every enabled mandatory invariant was inspected and satisfied.
- **FAIL:** one or more invariants are violated, or required data could not be inspected reliably.
- **No silent success:** missing inputs, unreadable CMake files, incomplete required scans, and ambiguous ownership are failures.
- **No automatic repair:** the verifier reports; it does not move, delete, rename, rewrite, or auto-register tests.

## 6. Build-system integration

### 6.1 Root CMake responsibility

The repository root owns the global test switch and the repository-wide contract test. Owner systems own their local test targets and CTest cases.

The root registration is expected to follow this shape:

\`\`\`cmake
if(GPLATFORM_BUILD_TESTS)
    enable_testing()
    add_test(
        NAME GPlatform.TestOwnershipContracts
        COMMAND \${CMAKE_COMMAND}
            "-DGPLATFORM_SOURCE_ROOT=\${PROJECT_SOURCE_DIR}"
            -P "\${PROJECT_SOURCE_DIR}/cmake/VerifyTestOwnership.cmake"
    )
endif()
\`\`\`

The verifier must not require the product to be compiled before it can inspect repository ownership. It must run in CMake script mode and be suitable for CTest after configuration.

### 6.2 Invocation

From any working directory:

\`\`\`powershell
cmake -D GPLATFORM_SOURCE_ROOT="C:/path/to/GPlatform" -P "C:/path/to/GPlatform/cmake/VerifyTestOwnership.cmake"
\`\`\`

Or from the repository root:

\`\`\`powershell
cmake -D GPLATFORM_SOURCE_ROOT="$PWD" -P cmake/VerifyTestOwnership.cmake
\`\`\`

The exact spelling accepted by CMake may use the conventional compact \`-DNAME=value\` form. Paths must be quoted when they contain spaces.

### 6.3 CTest execution

After a successful configure with tests enabled, the contract can be selected by name:

\`\`\`powershell
ctest --test-dir <binary-directory> -R "^GPlatform\\.TestOwnershipContracts$" --output-on-failure
\`\`\`

This executes the verifier test only. Running the verifier does not build or execute the product test suite.

### 6.4 CMake version and portability

- Maintain compatibility with CMake 3.25.
- Do not introduce newer CMake commands or policies without an explicit repository-wide minimum-version change.
- Use CMake-native file/path/list/string operations.
- Do not require Python, PowerShell, Bash, Git CLI, network access, or a platform-specific utility.
- Quote paths and handle spaces.
- Normalize diagnostics to repository-relative forward-slash paths.
- Avoid modifying cache variables or global build state from script mode.
- Ensure Windows/MSVC, Android NDK configuration, and Audio-only configuration are not broken by verifier assumptions.

## 7. Relationship to neighboring governance systems

This verifier has a narrow responsibility. It complements the following systems rather than duplicating them:

| Component | Responsibility | What it does not prove |
|---|---|---|
| \`Levels/TEST_OWNERSHIP.md\` | Human-readable test ownership and suite policy | That the policy is enforced |
| \`cmake/VerifyTestOwnership.cmake\` | Static repository test ownership and registration invariants | Compilation or runtime correctness |
| \`cmake/VerifyRepositoryLayout.cmake\` | Root allowlist, Level placement, single system directory owner, retired root trees | Test target linkage or test quality |
| \`cmake/VerifyDomainPublicInterfaceOwnership.cmake\` | Public interface placement and domain ownership | Test source ownership |
| Owner \`CMakeLists.txt\` files | Real targets, source lists, dependencies, and test registration | That the test passes |
| CMake configure/generate | Validity of the configured target graph | Successful compilation or runtime behavior |
| Compiler/linker | Translation and linkage for a selected configuration | Correct behavior for all inputs |
| CTest | Execution and reported result of registered tests | Adequacy of assertions or complete coverage |
| Coverage tools | Executed code coverage under a specific instrumented run | Correctness or completeness of the test oracle |
| Package consumer tests | Exported targets and downstream package usability | Full application runtime behavior |

The verifier must not duplicate the repository layout allowlist or become a second domain-interface verifier. It may rely on the separate gates being registered and executed, but it must report only what it itself checked.

## 8. Required test strategy for the verifier itself

A repository policy verifier must have its own regression coverage. The preferred approach is a CMake script-mode fixture suite that creates isolated temporary repository layouts, invokes the verifier, and checks exit status and diagnostics.

At minimum, cover the following cases:

| Scenario | Expected result |
|---|---|
| Valid owner-local unit test and CTest registration | PASS |
| Valid owner-local integration test with two declared owner targets | PASS |
| Valid owner-local concurrency test | PASS |
| Explicitly gated hardware test | PASS when policy is satisfied |
| Valid benchmark excluded from correctness CTest | PASS |
| Test under retired root \`tests/Core\` | FAIL |
| Test outside every numbered Level owner | FAIL |
| Test claimed by two owners | FAIL |
| Missing owner CMake entry point | FAIL |
| Active test with no required CTest registration | FAIL |
| Test target missing the required owner link | FAIL |
| Test target compiling another owner's production source directly | FAIL |
| Duplicate production source compiled by multiple test targets | FAIL |
| Archived source registered as an active test | FAIL |
| Duplicate CTest name | FAIL |
| Stress test accidentally included in default suite | FAIL |
| Missing or empty source-root argument | FAIL |
| Nonexistent source root | FAIL |
| Unreadable required metadata | FAIL |
| Checkout path containing spaces | PASS |
| Windows-style and normalized path spellings | Deterministic result |
| Empty test inventory in a repository expected to contain tests | Must not silently PASS |

The verifier's own regression tests must assert both the exit code and the useful diagnostic content. A test that only checks that the process failed is insufficient if the message cannot identify the offending path and rule.

Test fixtures must be isolated in a temporary binary directory. They must not write into the real GPlatform checkout.

## 9. Security, safety, and determinism

The verifier must be read-only with respect to the source checkout. It must not:
- execute repository-provided binaries or arbitrary test commands;
- download dependencies or access the network;
- invoke shell commands to infer ownership;
- delete, move, rename, or rewrite files;
- follow symlinks outside the repository as if the target were owned locally;
- scan the build directory as source;
- accept a malformed or incomplete scan as success.

Symlink behavior must be explicit. A symlink must not allow an external file or a file owned by another system to masquerade as an owner-local test. If the supported CMake version cannot reliably establish a required property, the verifier must state the limitation and fail or delegate that proof to a stronger build-graph check rather than claim certainty.

Output must be stable across repeated runs on the same source snapshot. The verifier must not embed timestamps, machine-specific absolute paths, random identifiers, or filesystem-order-dependent findings in its normal success output.

## 10. Performance and maintainability

The verifier may scan a large repository, so it should:

- enumerate only relevant source and CMake metadata;
- avoid repeatedly scanning the same directory tree;
- normalize and deduplicate paths once;
- use explicit extension sets and owner roots;
- avoid unbounded regexes over entire large source files;
- separate discovery, normalization, policy evaluation, and reporting;
- keep helper functions narrowly scoped and side-effect free;
- make the ownership registry readable and reviewable;
- provide actionable output without dumping the entire repository inventory on success.

The verifier must remain understandable to a maintainer who knows CMake but has not authored the script. Clever regex-based pseudo-parsing is not a substitute for a clear ownership declaration.

## 11. Recommended internal design

A maintainable implementation should be divided conceptually into these stages:

1. **Input validation:** validate and canonicalize \`GPLATFORM_SOURCE_ROOT\`.
2. **Policy loading:** load the explicit owner/suite/exception declarations.
3. **Repository inventory:** enumerate relevant source and CMake files while excluding generated and external trees.
4. **Candidate discovery:** identify test sources, test CMake files, support sources, benchmarks, fuzzers, and archives.
5. **Ownership resolution:** map each active candidate to exactly one owner.
6. **Registration inspection:** associate owner CMake declarations, targets, source lists, links, and CTest registrations.
7. **Invariant evaluation:** evaluate path, ownership, target, duplicate-source, suite, opt-in, and legacy-path rules.
8. **Finding aggregation:** collect all findings where safe to continue; do not stop at the first ordinary policy violation if a complete report is possible.
9. **Deterministic reporting:** sort and render findings with stable repository-relative paths.
10. **Exit decision:** return nonzero for every required invariant violation or incomplete required inspection.

A future implementation may use a small helper module or machine-readable manifest, but it must not turn a simple policy check into a second build system. Prefer explicit CMake declarations and CMake-generated metadata when they can prove the property directly.

## 12. Known limits and evidence boundaries

The following distinctions are mandatory in all reports and documentation:

- **File exists** does not mean the file is an active test.
- **Test source is discovered** does not mean it is owned correctly.
- **CMake target exists** does not mean it is registered with CTest.
- **CTest registration exists** does not mean the executable was built.
- **Executable was built** does not mean the test ran.
- **CTest reports PASS** does not prove the assertions are meaningful or the behavior is fully covered.
- **A source-level duplicate scan** does not prove the final compiler invocation contains no duplicate object compilation.
- **A regex scan of CMake files** does not fully interpret CMake conditionals, functions, macros, aliases, variables, or generator expressions.
- **A test directory taxonomy** does not prove that the test's semantics match its label.

Where a stronger guarantee is required, use configure/generate checks, target-property inspection, build-system metadata, compiler/linker evidence, CTest execution, coverage reports, or dedicated integration tests. The verifier must report its actual evidence level and never promote a static scan into a runtime claim.

## 13. Current implementation boundary (baseline observed on 2026-12-23)

The current \`cmake/VerifyTestOwnership.cmake\` is a compact static verifier. Its observed behavior is:

1. Requires \`GPLATFORM_SOURCE_ROOT\` and resolves it with \`file(REAL_PATH)\`.
2. Recursively searches for C++ source files under repository-root \`tests/Core/\` and fails if any remain.
3. Scans selected CMake metadata for the literal retired token \`tests/Core/\`.
4. Reads the root \`CMakeLists.txt\` and checks repeated \`.cpp\` source tokens within that one file.
5. Prints a success status when those checks pass.

The root \`CMakeLists.txt\` registers it as \`GPlatform.TestOwnershipContracts\` when \`GPLATFORM_BUILD_TESTS\` is enabled. The ownership policy is separately described in \`Levels/TEST_OWNERSHIP.md\`.

The observed script does **not**, by itself, establish all of the following:
- a complete explicit owner registry for every system;
- ownership of every discovered test source;
- whether every test source is registered by its owner;
- whether each test target links its owner target;
- duplicate target definitions across all nested CMake scopes;
- duplicate compilation of production sources across nested test targets;
- whether every CTest registration has correct labels, timeout, or opt-in behavior;
- whether a test compiles, runs, passes, or provides adequate assertions.

These are design requirements and potential future enforcement areas, not claims about existing implementation. The verifier's current success message must be interpreted only as success of the checks actually implemented.

## 14. Repository-specific integration facts

The following repository contracts are relevant to this verifier:

- The root build exposes \`GPLATFORM_BUILD_TESTS\` as the repository-wide test switch and keeps \`BUILD_TESTING\` as a compatibility alias.
- The root CMake file registers \`GPlatform.TestOwnershipContracts\` under the global test-enabled condition.
- Owner-local test CMake files already exist in multiple systems, including EventBus, Configuration, JobSystem, LoggingDiagnostics, MemoryResources, DependencyGraph, Rendering, Runtime, Audio, and Video.
- \`Levels/TEST_OWNERSHIP.md\` declares that active tests live beside the Level/system whose behavior they verify.
- Cross-system behavior belongs to the orchestration boundary and must explicitly link participating owner targets.
- Benchmarks are separate from correctness tests and should use a dedicated option.
- Stress/soak tests are opt-in rather than silently promoted to ordinary unit tests.
- Shared implementation used by multiple tests belongs in a support library and must be compiled once.
- Archived tests are retained for audit/history and must not be treated as active coverage.
- The repository uses CMake 3.25 as its declared minimum.

These facts should be revalidated against the current \`main\` snapshot whenever the policy or build graph changes.

## 15. Change-control requirements

Any change to this verifier or its ownership contract must:

1. update \`Levels/TEST_OWNERSHIP.md\` if the human-facing policy changes;
2. update this specification if required behavior or evidence boundaries change;
3. preserve the root test switch and the \`GPlatform.TestOwnershipContracts\` registration contract;
4. preserve compatibility with CMake 3.25 unless the repository minimum is intentionally raised;
5. add or update verifier regression fixtures for each new enforced invariant;
6. avoid silently changing test classification, opt-in behavior, or owner assignments;
7. keep repository-root test governance in \`cmake/\` and product tests under their numbered Level owners;
8. update \`cmake/VerifyRepositoryLayout.cmake\` whenever a new repository-root governance document is added to the explicit allowlist;
9. report exactly which static checks, configure checks, builds, and test executions were actually performed.

A documentation-only change does not prove the verifier's implementation has acquired the requirements described here. Implementation and enforcement changes must be separate, reviewable engineering work.

---

## 16. Definition of done

The long-term verifier is ready when all of the following are true:

- [ ] Every active test source maps to exactly one declared owner.
- [ ] Every owner-local test is stored beneath its owning Level/system.
- [ ] Cross-system tests have an explicit orchestration owner and participant links.
- [ ] Every active correctness test is registered with CTest under the correct enablement conditions.
- [ ] Every test target links its owner target(s).
- [ ] Production and shared test-support implementation sources have intentional single compilation ownership.
- [ ] Duplicate targets and duplicate CTest names are rejected.
- [ ] Archived sources cannot become active tests accidentally.
- [ ] Suite classifications, labels, timeouts, and opt-in rules are enforced where declared.
- [ ] Platform and hardware prerequisites are explicit and testable.
- [ ] Invalid roots, unreadable metadata, and incomplete required scans fail closed.
- [ ] Diagnostics are deterministic and actionable.
- [ ] Regression fixtures cover both valid and invalid repository layouts.
- [ ] The verifier runs in script mode with CMake 3.25 and does not mutate the checkout.
- [ ] The root CTest contract remains discoverable when \`GPLATFORM_BUILD_TESTS=ON\`.
- [ ] Reports distinguish static verification from configure, build, execution, and coverage evidence.

**Final principle:** every test must have a clear owner, every owner must control its test build description, and every claimed test result must be backed by the corresponding level of evidence. The verifier enforces the repository's test-ownership architecture; it must never pretend that ownership checks alone prove software correctness.
