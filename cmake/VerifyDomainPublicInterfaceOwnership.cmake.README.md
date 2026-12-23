# VerifyDomainPublicInterfaceOwnership.cmake — Engineering Specification

**Document type:** Normative design specification  
**Owner:** Repository-level build governance (`cmake/`)  
**Applies to:** GPlatform domain public interfaces and their single-owner boundaries  
**Minimum CMake version:** 3.25  
**Canonical implementation:** `cmake/VerifyDomainPublicInterfaceOwnership.cmake`  
**Repository architecture contract:** `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`

> This document specifies the behavior the verifier is required to provide. It is not a claim that every requirement below is already implemented or that a passing static check proves the complete build/runtime architecture.

---

## 1. Mission

`VerifyDomainPublicInterfaceOwnership.cmake` is a deterministic repository-integrity gate. Its job is to prevent a public C/C++ interface from becoming detached from the system that owns its domain, and to prevent a second authoritative publication surface from appearing elsewhere in the repository.

The verifier must answer, with actionable evidence:

1. Is every canonical domain interface present at its approved owner path?
2. Are public/header files physically located under a numbered `Levels/Level_<n>_<owner>/` tree?
3. Has a retired repository-root include tree or another forbidden publication surface reappeared?
4. Do CMake build descriptions still refer to retired repository-root include roots?
5. Have canonical owner paths drifted, been copied, or been replaced by an unapproved location?
6. Are the ownership invariants for the explicitly governed application/runtime boundaries still represented by the repository's canonical ownership contract?

The verifier is a guardrail around ownership. It is not a substitute for code review, C++ compilation, target-graph inspection, package-consumer tests, or runtime integration tests.

## 2. Normative architecture principles

### 2.1 One authoritative owner

Every domain has exactly one canonical owner for its data model, public API, state transitions, and lifecycle. Consumers may depend on an owner's interface, adapt it, or hold its references. They must not publish a competing type, header tree, registry, state machine, or lifecycle for the same responsibility.

A stable include spelling is not permission to maintain duplicate header copies. Consumers must obtain public include roots through the owning CMake target or an explicitly documented owner-provided interface.

### 2.2 Level placement

Product code, public interfaces, tests, and system-local build metadata belong beneath the numbered Level and system that owns them:

`Levels/Level_<number>_<level-name>/<System>/...`

Repository-wide build governance remains in `cmake/`; the root `CMakeLists.txt` coordinates the build but does not become the owner of domain APIs.

A repository-root `include/` or `include/GPlatform/` tree is not an acceptable publication location.

### 2.3 Ownership is not the same as consumption

A target may expose an owner-provided include directory to a downstream consumer without becoming the owner of the headers in that directory. The verifier and its documentation must preserve this distinction. Ownership is determined by the canonical system contract and physical source location, not by whichever target happens to link the interface.

### 2.4 Dependency direction

Cross-Level use must follow the dependency and ownership boundaries documented in `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`. A consumer must not move, redefine, or silently fork an upstream domain contract to make its own build convenient.

## 3. Canonical ownership boundaries

The verifier's canonical-interface registry must explicitly identify the interfaces whose locations are architectural invariants. The registry is expected to cover, at minimum, the following contracts (paths below are repository-relative):

| Domain contract | Canonical owner | Canonical public interface |
|---|---|---|
| Asset identity / AssetReference | Level 2 — AssetRegistry | `Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include/GPlatform/Project/AssetReference.hpp` |
| World / ECS | Level 3 — ECSWorld | `Levels/Level_3_3D_World_and_Scenes/ECSWorld/include/GPlatform/Scene/World.hpp` |
| Scene model | Level 3 — SceneManager | `Levels/Level_3_3D_World_and_Scenes/SceneManager/include/GPlatform/Scene/Scene.hpp` |
| Input state and actions | Level 6 — RuntimeExecution | `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Input/InputSystem.hpp` |
| Fixed-step timing | Level 6 — RuntimeExecution | `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FixedTimestepLoop.hpp` |
| Frame phase execution | Level 6 — RuntimeExecution | `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FrameExecutionPipeline.hpp` |
| Game host facade | Level 6 — RuntimeExecution | `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/Internal/GameRuntime.hpp` |
| Play-session lifecycle | Level 6 — GameSessionController | `Levels/Level_6_Game_Runtime_and_Execution/GameSessionController/include/GPlatform/Runtime/GameSessionController.hpp` |
| Engine subsystem lifecycle | Level 6 — EngineRuntime/CoreEngineRuntime | `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/CoreEngineRuntime/Public/Engine/Runtime/Engine.hpp` |
| Application composition | Level 10 — ApplicationComposition | `Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/include/GPlatform/Editor/ApplicationCompositionRoot.hpp` |
| Windows editor host | Level 10 — WindowsEditorHost | `Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/include/GPlatform/Editor/WindowsEditorHost.hpp` |

The registry must be treated as an explicit architecture manifest, not as a list inferred from whatever files happen to exist. Each entry should be reviewable and should carry enough metadata to explain the owner and intended public include identity. Adding, moving, or retiring an entry requires a corresponding ownership-contract update and review of all consumers.

The table is a minimum governed set, not a claim that these are the repository's only public interfaces. All other public interfaces still require a single owner beneath their Level/system.

## 4. Required verification responsibilities

### 4.1 Repository root and legacy publication paths

The verifier must:

- Resolve `REPOSITORY_ROOT` to an existing, canonical directory before constructing paths.
- Fail immediately when `REPOSITORY_ROOT` is missing, empty, or does not identify a usable checkout.
- Reject the retired repository-root `include/` publication tree, including a recreated `include/GPlatform/` subtree.
- Report the exact offending path and the ownership rule it violates.
- Avoid changing the source tree, generating files, creating directories, or modifying CMake cache state.

The repository-root layout allowlist is a separate but complementary gate. A new documentation file under `cmake/` must be admitted by that allowlist; documentation must not be hidden in an untracked or unvalidated exception.

### 4.2 Canonical interface existence and placement

For every manifest entry, verify that:

- The path exists and resolves inside the repository root.
- The path is a regular file, not a directory or dangling symbolic link.
- The path remains under the declared owner Level/system.
- The same logical public include path is not declared by two owners.
- A move or rename cannot silently pass merely because another file with a similar basename exists.

Diagnostics must name the logical contract, expected owner, expected path, and observed failure. Do not silently auto-correct paths or select a substitute header.

### 4.3 Repository-wide header placement

Inspect the repository's source-controlled header surface, not merely the canonical list. At minimum, account for the C/C++ header extensions used by this repository (`.h`, `.hh`, `.hpp`, `.hxx`); extend the set deliberately when new public-header forms are adopted.

Header-like files that are not under a numbered Level owner must be reported unless they belong to a narrowly documented repository-tooling exception. Exceptions must be explicit, path-scoped, justified, and tested; a broad exemption for an entire unrelated directory is not acceptable.

The check must distinguish source-controlled repository content from generated build output. It must not accidentally inspect an external binary tree as if it were part of the source repository. Symlink handling must be deliberate: a link must not be allowed to make an out-of-owner file appear to be safely owned.

### 4.4 Legacy include-root references in CMake metadata

Inspect the root and nested CMake build descriptions for references to retired repository-root include roots, including variable-expanded spellings such as:

- `${PROJECT_SOURCE_DIR}/include`
- `${CMAKE_SOURCE_DIR}/include`

The check must cover multiline target declarations and nested CMake files, not only the root `CMakeLists.txt`. It must normalize path separators where appropriate and produce the relative path of each offending build-description file.

The verifier must not rely on an unexplained whole-file exclusion. If a verifier script must mention a forbidden token in order to test for its absence, that self-reference must be handled by a narrow, documented rule. Other files must not be exempted merely because they share a directory or filename pattern.

A raw text scan is a conservative guard, not a complete CMake parser. It must be documented as such, avoid claiming that it understands every computed variable or generator expression, and be paired with target-property/build-graph checks where actual include propagation must be proven.

### 4.5 Owner-specific lifecycle boundaries

The ownership contract includes important Level 6 and Level 10 distinctions:

- Level 6 EngineRuntime owns engine subsystem lifecycle.
- Level 6 GameRuntime is the application-facing game host facade; it is not a second frame pipeline.
- GameSessionController owns the disposable play-session lifecycle.
- FrameExecutionPipeline owns the canonical frame phase order.
- InputSystem owns canonical input state/action semantics; a platform host owns the native window/message pump and forwards events.
- Level 10 ApplicationComposition owns application startup ordering, partial-initialization rollback, and reverse-order shutdown.
- The process entry point remains thin; the Windows host owns the message loop and delegates application lifecycle to ApplicationComposition.

These are architectural ownership facts. The verifier may validate stable, explicit source/target ownership declarations, but brittle keyword searches inside implementation bodies must not be treated as proof of correct lifecycle behavior. Behavioral guarantees belong in focused unit/integration tests and code review.

### 4.6 Diagnostics and exit behavior

The verifier must have a strict, predictable result contract:

- **PASS:** all enabled ownership invariants were checked and satisfied.
- **FAIL:** at least one required invariant is violated, or a required input cannot be inspected reliably.
- **No silent success:** missing required files, unreadable metadata, invalid root arguments, and incomplete scans must not be converted into success.
- **Actionable failure:** every failure identifies the offending path/contract, the expected ownership rule, and the corrective direction.
- **Deterministic output:** stable ordering for lists of findings; no dependence on filesystem enumeration order.

Warnings may be used only for explicitly non-blocking observations. A violation of a normative ownership invariant is a fatal error.

## 5. Interface to the build system

### 5.1 Invocation contract

The script is a CMake script-mode verifier and must be runnable without configuring or building product targets:

```powershell
cmake -DREPOSITORY_ROOT="C:/path/to/GPlatform" -P cmake/VerifyDomainPublicInterfaceOwnership.cmake
```

The root build registers the corresponding CTest gate when `GPLATFORM_BUILD_TESTS` is enabled:

```text
GPlatform.DomainPublicInterfaceOwnership
```

The test must pass the canonical source root explicitly. It must not depend on the caller's current working directory, a developer-specific absolute path, a pre-existing build cache, or an implicit environment variable.

### 5.2 Version and portability

- The implementation must respect the repository's declared CMake 3.25 minimum.
- Use CMake-language facilities available at that minimum; do not introduce a newer command/policy without raising and documenting the repository minimum.
- Use forward-slash repository-relative paths in diagnostics and manifest entries.
- Quote path arguments and handle spaces in checkout paths.
- Avoid shell commands, Python dependencies, network access, or platform-specific path assumptions.
- Preserve compatibility with the supported Windows/MSVC and Android NDK configure paths.

### 5.3 Relationship to other repository checks

This verifier has a narrow responsibility and complements, rather than replaces:

| Check | Primary responsibility |
|---|---|
| `VerifyRepositoryLayout.cmake` | Root allowlist, numbered-Level placement, duplicate system-directory names, and retired root trees |
| `VerifyTestOwnership.cmake` | Test source placement and test ownership rules |
| CMake target graph | Actual target ownership, include propagation, compile definitions, and dependency direction |
| Install/consumer tests | Exported include paths, imported targets, and transitive package dependency closure |
| Owner-level tests | API behavior, lifecycle, concurrency, failure handling, and cross-system integration |

The domain-interface verifier must not claim that a header is correctly exported merely because its file exists in the expected directory. Build-tree and install-tree target interfaces must be verified independently.

## 6. Required regression test matrix

The verifier must have isolated, disposable fixture repositories or equivalent CMake script tests. Tests must exercise both success and failure paths without mutating the real GPlatform checkout.

| Area | Positive case | Negative case |
|---|---|---|
| Input validation | Existing canonical repository root | Missing, empty, nonexistent, or non-directory root |
| Root publication | No root include tree | Recreated root `include/` or `include/GPlatform/` |
| Canonical manifest | Every required interface exists | Each canonical header removed or moved in turn |
| Header placement | Headers under numbered Level owners | Header introduced at repository root or another unowned directory |
| Duplicate ownership | One canonical include identity | Same logical public include path under two owners |
| CMake references | Owner include roots only | Legacy root include reference in root or nested CMake file |
| Multiline metadata | Legacy token split across declaration lines | Multiline `target_include_directories` exposing retired root |
| Paths | Checkout path containing spaces | Separator/case/path normalization edge cases |
| Symlinks | In-owner regular file | Dangling link or link escaping the repository/owner boundary |
| Determinism | Repeated run produces same result | Findings discovered in different filesystem enumeration order |
| Failure reporting | Clear path and owner in diagnostic | Unreadable or incomplete scan must not pass |
| Integration | CTest invokes script with explicit root | Missing/wrong test argument or wrong script path |

At minimum, the test suite must assert the process exit code and the diagnostic content for each negative case. Tests must not pass merely because any arbitrary failure occurred; they must prove that the intended invariant caused the failure.

## 7. Security, correctness, and reliability requirements

- Treat repository paths and file contents as input, not as trusted instructions.
- Canonicalize the repository root once and ensure inspected paths cannot escape it through symlinks.
- Never delete, rewrite, relocate, or generate source files during verification.
- Do not silently follow external symlinks or scan arbitrary directories outside the checkout.
- Avoid broad allowlists and broad exclusions. Every exception needs an owner, rationale, scope, and regression test.
- Do not use substring checks as proof of semantic CMake behavior.
- Do not report a successful ownership check if any required scan was skipped or truncated.
- Keep diagnostics suitable for CI logs and local PowerShell use.

## 8. Explicit non-goals

This script is not responsible for:

- Parsing C++ declarations to prove semantic type uniqueness across all translation units.
- Proving that every public header is included in an install/export set.
- Proving that consumers link the correct target or that target dependency edges are acyclic.
- Proving ABI compatibility, symbol visibility, binary packaging, or runtime behavior.
- Replacing unit, integration, concurrency, security, stress, or failure-recovery tests.
- Inferring ownership from namespaces, filenames, directory names, or CMake target names alone.
- Automatically moving files or repairing architecture violations.

Those guarantees require dedicated tooling and tests at the appropriate layer.

## 9. Change-management rules

Any change to the verifier or its canonical interface manifest must include:

1. A clear reason tied to the ownership contract.
2. An update to this specification if externally visible behavior or scope changes.
3. A corresponding update to `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` when an ownership boundary changes.
4. Positive and negative regression fixtures for the changed rule.
5. Confirmation that the root CTest registration still invokes the intended script with the correct source root.
6. Review of affected consumers and owner CMake targets.
7. A truthful validation report distinguishing static inspection, CMake script tests, full configure/build, CTest, install-consumer tests, and runtime tests.

Never weaken a failing invariant by adding a broad exclusion or deleting a canonical entry without an explicit architecture decision.

## 10. Acceptance criteria

The verifier is fit for purpose only when all of the following are true:

- The canonical ownership manifest is explicit, complete for the governed contracts, and consistent with the normative domain-ownership document.
- Every required canonical header is present at its owner path.
- Repository-wide header placement is checked without treating generated build output as source.
- Retired root include publication and stale CMake include references are rejected.
- Symlink, duplicate-identity, path-normalization, and incomplete-scan cases have defined behavior.
- Findings are deterministic and actionable.
- Positive and negative fixtures prove the checks rather than merely exercising the script.
- The root CTest gate is correctly wired and is run in a supported environment.
- Build-tree/install-tree target ownership and package closure are separately validated.
- Reports state only what was actually tested.

A PASS from this script means only that the static ownership invariants implemented by this verifier passed for the inspected checkout. It must never be presented as proof that the entire GPlatform build, package graph, or runtime is correct.
