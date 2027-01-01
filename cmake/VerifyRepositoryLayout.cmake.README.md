# VerifyRepositoryLayout.cmake — Repository Structure and Ownership Contract

## 1. Purpose

`VerifyRepositoryLayout.cmake` is GPlatform's repository-level architectural
boundary verifier. Its responsibility is to make the repository's physical
layout enforce the architecture rather than relying on contributor memory,
code-review convention, or documentation alone.

The verifier is intended to answer, deterministically and fail-closed:

- Are repository-root directories and files explicitly approved?
- Does product code, tests, public interfaces, documentation, and module-local
  build metadata live under an authoritative numbered Level?
- Does each system have exactly one owning Level?
- Have retired repository-root source, include, test, or configuration trees
  been reintroduced?
- Do active CMake build descriptions still refer to retired layout locations?
- Can a violation be reported with a precise path and actionable explanation?

This file is a policy enforcement component, not a repository organizer. It
must never silently move, delete, rename, rewrite, or repair files. A failed
verification must stop the relevant configure/validation operation and leave
the checkout unchanged.

## 2. Architectural position in GPlatform

GPlatform uses a numbered-Level architecture. The `Levels/` directory is the
authoritative product/system tree. A Level owns its systems; a system must not
be duplicated under another Level merely to satisfy a consumer or preserve a
legacy location.

The repository-level layout policy has several complementary concepts:

1. **Repository root** — a deliberately small set of governance, build-entry,
   package, and automation files.
2. **Levels** — the only home for product systems and their owned implementation
   assets.
3. **cmake/** — repository-wide CMake verification scripts and package-config
   templates that genuinely have repository-wide scope.
4. **.github/** — automation definitions, not product implementation.
5. **.gplatform-agent/** — explicitly approved repository-agent knowledge,
   not a second product source tree.
6. **ThirdPartyNotices/** — third-party license and legal-notice material only;
   it is not a product source tree.
7. **.git/** — version-control metadata, excluded from product-file policy.

The verifier protects these boundaries. It does not define the internal design
of every Level, nor does it replace module-specific ownership checks such as
public-interface ownership or test ownership verification.

### 2.1 Relationship to the Levels architecture

A valid Level directory follows the repository's numbered naming convention:

`Levels/Level_<number>_<descriptive_name>/`

A system is owned by its immediate Level directory. Its implementation,
headers, tests, local CMake files, test data, resources, and system-specific
documentation belong with that owner unless a separately documented
repository-wide contract explicitly establishes another location.

A Level may also have Level-level documentation directly under `Levels/`
when that document describes the architecture across Levels rather than one
system. Product code must not be placed directly in `Levels/`.

The verifier should validate structural ownership, not infer architectural
correctness from a directory name. A correctly named directory is necessary
but is not proof that its contents are complete, buildable, tested, or
correctly integrated.

## 3. Scope and non-goals

### In scope

- Root directory and root file allowlists.
- Exclusion of version-control internals from product-file enumeration.
- Placement of product files under numbered Level owners.
- Duplicate immediate-child system names across Levels.
- Explicit prohibition of retired top-level paths.
- Detection of stale build-metadata references to retired locations.
- Stable, actionable diagnostics and non-zero failure behavior.
- Safe integration into configure-time and manually invoked validation.

### Not a substitute for

- C++ compilation, linking, ABI checks, or runtime tests.
- Verification that every source file is listed in its owning target.
- Dependency-cycle analysis or target-level dependency policy.
- Public API ownership, export/install completeness, or test ownership checks.
- Asset, generated-file, package, license, or third-party dependency audits.
- Security scanning, secret detection, or source-code quality analysis.
- A complete filesystem integrity or malware scanner.

These concerns require their own focused verifiers and tests. This script may
coordinate with them, but must not claim to prove their results.

## 4. Inputs, invocation, and execution contract

### 4.1 Required input

The verifier requires:

- `REPOSITORY_ROOT`: an existing path identifying the GPlatform checkout
  whose layout is being checked.

The path may be relative or absolute at the call site, but it must be resolved
to a canonical absolute path before any repository-relative comparisons.
An unset, empty, inaccessible, or non-directory root must produce a fatal,
actionable diagnostic.

The verifier must not assume that the caller's current working directory is
the repository root.

### 4.2 Canonical invocation

The repository's top-level CMake configuration should invoke the verifier
before adding product subdirectories or creating product targets:

```cmake
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DREPOSITORY_ROOT=${PROJECT_SOURCE_DIR}"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRepositoryLayout.cmake"
    RESULT_VARIABLE _gplatform_layout_result
)

if(NOT _gplatform_layout_result EQUAL 0)
    message(FATAL_ERROR
        "GPlatform repository layout/ownership verification failed.")
endif()
```

This isolates the policy check in script mode and ensures that a failed
repository-layout check prevents configuration from proceeding into the
product build graph.

The script must remain usable directly from a terminal as well:

```powershell
cmake -DREPOSITORY_ROOT="$PWD" -P cmake/VerifyRepositoryLayout.cmake
```

```sh
cmake -DREPOSITORY_ROOT="$PWD" -P cmake/VerifyRepositoryLayout.cmake
```

The caller should use an explicit root. A script must not silently fall back
to an arbitrary current directory.

### 4.3 Side-effect policy

The verifier is read-only. It may enumerate directories, inspect metadata,
read text files, normalize paths, and print diagnostics. It must not:

- Create or remove files or directories.
- Modify tracked or untracked repository content.
- Run configure, build, test, install, package, or deployment commands.
- Invoke Git operations that change repository state.
- Download dependencies or contact external services.
- Trigger CI workflows or other automation.

## 5. Required verification model

The checks below define the intended complete contract. They describe what
this verifier should guarantee as the architecture evolves; they must not be
interpreted as a claim that every check is already implemented or tested.

### 5.1 Explicit root-directory allowlist

Every non-metadata directory directly under the repository root must have an
explicit architectural justification and appear in the approved directory
policy.

The allowlist must be centralized and readable. Avoid broad wildcard
allowlisting such as "all directories beginning with a dot" or "all folders
whose names look like build folders." A newly introduced root directory must
fail until the policy and its documentation are deliberately reviewed.

The policy must distinguish:

- Repository metadata.
- Automation metadata.
- Agent/project governance metadata.
- Repository-wide CMake infrastructure.
- The authoritative Levels tree.

An allowlisted directory does not grant unlimited permission to put arbitrary
files in it. Its contents need their own explicit policy where required. In
particular, `.github/`, `cmake/`, `.gplatform-agent/`, and `ThirdPartyNotices/`
are governed by the exact nested file entries above.

### 5.2 Exact root-file allowlist

Files directly at the root, and repository-governance files intentionally
located in special root metadata directories, must be enumerated explicitly.

The policy must answer two separate questions:

1. Is this path allowed to exist outside `Levels/`?
2. Is this file in the correct owner and correct subdirectory?

The list must be kept synchronized with the real repository in both directions:
all approved entries must exist, and every non-Level file must match an approved
entry. The current implementation explicitly enumerates root governance/build
files, the seven `.gplatform-agent/` documents, both `.github/scripts/` Python
scanners, all eight `.github/workflows/` definitions (including the manual
sequential-test workflow), the repository-wide CMake verifiers and package
templates, the Windows packaging/portable-distribution validation scripts
(`cmake/PackageWindows.ps1`, `cmake/TestWindowsDistribution.ps1`, and
`cmake/TestWindowsAcceptance.ps1`), and `ThirdPartyNotices/miniaudio-LICENSE.txt`. These nested paths are exact entries,
not directory-wide wildcards. The legal-notice directory is approved only for
the listed license file. Missing/stale entries and unlisted files are both
fatal. Package configuration templates, CMake checks, packaging scripts,
workflow definitions, and governance documents must not be accidentally
omitted or admitted through broad patterns.

A policy change should include:
- The path being added or removed.
- Its architectural owner.
- Why it cannot live under a numbered Level.
- The reviewer-visible change to this document or the governing allowlist.
- A regression test proving the intended result.

### 5.3 Recursive product-file placement

Every non-Git product file must be classified by its repository-relative path.

The intended rule is:

- Product implementation, public interfaces, tests, fixtures, resources,
  system-local build files, and system documentation belong under an
  authoritative numbered Level.
- Cross-Level architecture documents may live directly under `Levels/` only
  when explicitly permitted by policy.
- Repository-wide build/governance files may live outside Levels only when
  explicitly allowlisted.
- No unclassified file is silently accepted.

Paths must be normalized to CMake-style forward slashes before policy
comparison. Comparisons must be repository-relative, not dependent on machine
specific absolute prefixes.

The implementation should account for hidden files and directories. It must
not accidentally skip a file merely because its name begins with a dot.

### 5.4 Level directory validation

Each directory treated as an authoritative Level must satisfy the numbered
Level naming contract. Non-Level directories under `Levels/` must not
silently become alternate product roots.

The verifier should reject:
- Malformed Level directory names.
- Product files directly under `Levels/` when they are not explicitly
  approved Level-level documents.
- Nested or parallel ownership roots that bypass the immediate Level owner.
- A path whose apparent owner is ambiguous.

Validation must be based on the full relative path and exact directory
boundaries, not a loose substring match.

### 5.5 Unique system ownership

A system is the immediate child directory of one numbered Level. A system
name must have one authoritative owner across the entire repository.

For every immediate child directory of every valid Level:

1. Obtain its normalized system name.
2. Record the owning Level and full relative path.
3. Detect whether that system name has already been claimed.
4. On collision, report both owners and fail.

The diagnostic should identify the duplicated system and both complete paths.
It should not silently choose one owner, merge folders, or treat duplicate
names as harmless.

The policy must be deterministic regardless of filesystem enumeration order.
Sort candidate Level and system paths before producing diagnostics.

If the architecture later permits a deliberately shared capability, it must
be represented by a single canonical owner and explicit dependency/integration
contracts—not by copying the system directory into another Level.

### 5.6 Retired-path protection

Paths formally retired by an architectural migration must be listed explicitly
and rejected if they reappear.

The retired-path policy should cover both files and directories, and should
distinguish an exact retired path from a similarly named valid path. It must
not reject a legitimate path merely because its name contains a retired
token.

A retired path is not made valid by being empty, ignored by Git, or absent from
the current build graph. If a migration is intentionally reversed, the
architectural decision and verifier policy must be updated together.

### 5.7 Stale build-metadata reference detection

The verifier should inspect the repository's authoritative build metadata for
references to retired roots and obsolete build entry points.

At minimum, this includes:
- The root `CMakeLists.txt`.
- CMakeLists files under the repository.
- Repository-level `.cmake` scripts.
- Other CMake metadata explicitly included in the policy.

The scan must avoid treating its own negative tests, fixtures, or verifier
implementation as production references. Prefer explicit test fixtures or a
well-defined exclusion mechanism over broad filename-based exclusions.

A raw substring scan is a useful baseline but is not a complete parser for
CMake. The design should minimize false positives and false negatives:
- Match normalized, meaningful path tokens.
- Explain which metadata file contains the stale reference.
- Identify the obsolete token.
- Avoid matching comments and test-only fixtures where practical.
- Do not evaluate arbitrary CMake code as part of a static layout check.

The verifier must not rewrite stale references automatically.

### 5.8 Symlinks, junctions, and path escape

The complete contract must define how symbolic links, Windows junctions, and
other reparse points are handled.

A repository layout verifier should not allow a path inside an approved
directory to resolve outside the checkout and thereby bypass ownership rules.
It should either:
- Reject links that escape the canonical repository root; or
- Apply an explicit, documented policy for each supported link category.

Path canonicalization must be performed carefully. A missing path, broken link,
or inaccessible target must not be interpreted as a valid in-root path.

The behavior must be tested on supported Windows and non-Windows filesystems.
Where CMake cannot reliably distinguish a platform-specific link type, the
limitation must be documented rather than hidden.

### 5.9 Generated and ignored files

The verifier must define whether it checks:
- All filesystem entries.
- Tracked files only.
- Tracked plus untracked source files, excluding build output.
- A deliberately selected combination.

For repository architecture enforcement, the desired behavior is to detect
unexpected source and metadata files even when they are untracked or ignored,
while excluding only explicitly recognized version-control internals and
known generated/build-output locations.

Generated output must not become a loophole for hiding source files. Conversely,
a normal out-of-source build must not fail because it creates legitimate files
outside the source checkout.

The policy must not infer that an ignored file is architecturally safe.

## 6. Failure behavior and diagnostics

A violation is a configuration-blocking error. The verifier should use
`message(FATAL_ERROR ...)` for invalid repository state and return a non-zero
process result when executed through `cmake -P`.

Every error should be actionable and include:
- The violated rule.
- The offending repository-relative path.
- The expected owner or allowed location.
- For duplicate ownership, both conflicting paths.
- For stale references, the metadata file and exact obsolete token.
- A short indication of which policy/documentation must be reviewed.

When multiple independent violations can be collected safely, report them
together in a stable sorted order. Do not stop at the first ordinary
allowlist mismatch if a complete report can be produced without masking a
more fundamental filesystem error.

Successful execution should emit one concise status message identifying the
policy that was verified. It must not claim that compilation, tests, runtime
behavior, or every repository invariant has been proven.

## 7. Performance and determinism

The verifier runs during normal configuration and must remain predictable.

Requirements:
- Avoid repeated full-tree scans when one normalized inventory can be reused.
- Restrict file reads to the metadata required by the policy.
- Sort paths before generating reports.
- Avoid dependence on locale, current working directory, or filesystem order.
- Handle large repositories without unbounded recursion or excessive output.
- Use clear variable prefixes to avoid leaking state into caller scope.
- Keep implementation compatible with the declared minimum CMake version.
- Quote paths and arguments consistently, including paths containing spaces.
- Do not rely on shell-specific syntax or external utilities.

Performance optimizations must not weaken correctness or silently skip classes of
files. If a scan is intentionally bounded, the bound and its consequences must
be explicit.

## 8. Testing and acceptance strategy

The verifier needs dedicated automated tests. A successful run against the
current checkout is only one test case; it does not prove that the failure
conditions work.

The tests should use temporary fixture repositories with controlled directory
trees. Each test must assert both the process exit status and the important
diagnostic content. Fixtures must be isolated and cleaned up reliably.

### 8.1 Positive cases

- A minimal valid repository with the approved root entries.
- A valid numbered Level containing nested systems, tests, resources, and
  local CMake files.
- An approved Level-level architecture document.
- An approved repository-wide CMake helper.
- Hidden approved governance files.
- Paths containing spaces.
- A valid repository checked from a working directory outside the checkout.
- A valid out-of-source build directory outside the source tree.

### 8.2 Negative cases

- An unapproved root directory.
- An unapproved root file.
- Product source placed directly under the repository root.
- Product source placed directly under `Levels/`.
- A malformed Level name.
- A system duplicated under two different Levels.
- A retired directory recreated.
- A retired file recreated.
- A stale `add_subdirectory` reference.
- A stale include/source/test/config path in build metadata.
- A symlink or junction that escapes the repository root.
- A broken or inaccessible path where the platform supports constructing it.
- An unexpected hidden file.
- An ignored/untracked source file in a forbidden location.
- A missing, empty, or non-directory `REPOSITORY_ROOT`.

### 8.3 Regression and platform cases

Run the fixture suite on supported Windows and non-Windows environments.
Path separator normalization, case sensitivity, symlink behavior, and
filesystem enumeration differ between platforms and must not be assumed
identical.

The test suite should verify:
- Stable diagnostic ordering across repeated runs.
- No repository mutation after success or failure.
- Correct non-zero exit behavior.
- No false positives from comments or negative-test fixtures.
- No false negatives from nested or hidden paths.
- No dependence on the invoking current directory.

### 8.4 Repository integration acceptance

A complete acceptance run should establish separately that:

1. The verifier succeeds on a clean, valid checkout.
2. The top-level CMake configuration invokes it before product subdirectories.
3. An injected layout violation causes configuration to fail before product
   target configuration proceeds.
4. The test suite exercises each policy category.
5. The verifier does not mutate the source tree.
6. Diagnostics identify the exact violation.
7. No CI workflow is triggered as an incidental consequence of a repository
   documentation or source update.

Do not report a test as passed unless its command was actually executed and its
result observed. Static inspection is not a substitute for execution.

## 9. Maintenance and change governance

The root allowlist is an architectural decision point, not a convenience list.

When adding a root-level file or directory:

1. Decide whether it truly needs repository-wide scope.
2. Prefer placing system-specific material under its owning Level.
3. Identify the authoritative owner and consumers.
4. Update the verifier's exact allowlist.
5. Update this document and any canonical repository-layout policy document.
6. Add a fixture test for the new permitted path.
7. Add a negative test showing that nearby unapproved paths remain rejected.
8. Review whether the change introduces a duplicate system owner or revives a
   retired path.

When moving or retiring a system:
1. Establish its new single owner.
2. Move implementation, tests, resources, and local documentation together.
3. Update build references and integration points.
4. Remove obsolete copies and retired roots.
5. Update the verifier policy only after the intended new structure is clear.
6. Add regression fixtures preventing the old structure from returning.

The verifier must not become a list of historical exceptions. Every exception
must have an owner, rationale, and test.

## 10. Relationship to other repository checks

Repository layout is one layer in a larger quality system:

| Concern | Appropriate enforcement |
|---|---|
| Root and Level placement | `VerifyRepositoryLayout.cmake` |
| Public interface ownership | `VerifyDomainPublicInterfaceOwnership.cmake` |
| Test ownership | `VerifyTestOwnership.cmake` |
| Target composition and dependencies | Owning CMake targets and dedicated dependency checks |
| Compilation and linking | Actual configured build |
| Runtime correctness | Unit, integration, concurrency, stress, and recovery tests |
| Installation and package usability | Install/export/consumer-package tests |
| Repository automation | Explicitly configured manual or policy-approved workflows |

These checks complement one another. A clean layout does not prove a correct
dependency graph, and a successful build does not prove that the repository
has one authoritative owner for every system.

## 11. Current implementation boundary

This document specifies the intended architectural contract and acceptance
standard. The implementation in `VerifyRepositoryLayout.cmake` must be
evaluated independently against every requirement above.

In particular, the presence of an allowlist, a recursive file scan, a duplicate
directory-name check, retired-path checks, and a text scan of CMake metadata
does not by itself establish complete coverage of symlinks, generated files,
all CMake syntax, cross-platform path semantics, or every negative test.

Do not treat a documented requirement as implemented merely because it is
described here. Any implementation gap must be addressed in code and verified
with a real regression test before claiming full conformance.

## 12. Definition of done

The repository-layout verifier is ready for production use when all of the
following are true:

- Its input and path-normalization contract is explicit and validated.
- Root directories and files are controlled by exact, maintained policy.
- All product files have an unambiguous numbered-Level owner.
- Duplicate system ownership is rejected deterministically.
- Retired paths and stale build references are detected reliably.
- Symlink/junction and generated-file behavior is defined and tested.
- Errors are actionable, sorted, and non-zero.
- Success and failure paths are read-only.
- Positive, negative, regression, and platform tests pass.
- The root CMake configuration invokes the check before product configuration.
- Documentation, allowlists, and fixture expectations remain synchronized.
- Reports distinguish static verification from tests actually executed.

**The governing principle:** repository structure is an enforceable
architectural contract. A file must have a deliberate location, a single
owner, and an auditable reason to exist there.
