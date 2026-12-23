# LocalizationEditor — Build, Integration, Packaging, and Quality Specification

> **Ownership:** Level 10 — Studio Interface and User Experience  
> **Build entry point:** `Levels/Level_10_Studio_Interface_and_User_Experience/LocalizationEditor/CMakeLists.txt`  
> **Public C++ namespace:** `GPlatform::Editor`  
> **Canonical target:** `GPlatformLocalizationEditor`  
> **Canonical alias:** `GPlatform::LocalizationEditor`  
> **Language baseline:** C++20  
> **Runtime dependency owner:** Level 6 — `LocalizationRuntime`

This document specifies the intended production contract of the LocalizationEditor CMake module. It is normative: it describes what the module **must guarantee**, not a claim that every capability is already implemented. A feature is complete only when its implementation, build integration, tests, installation behavior, and documented evidence agree.

---

## 1. Mission and architectural boundary

LocalizationEditor is the Studio authoring and human-governance layer for localization content. It enables editors and authorized reviewers to create, inspect, revise, validate, approve, reject, and publish localization changes through controlled workflows.

It is not the runtime localization engine, a general-purpose translation service, a network client, or a second catalog loader.

The ownership boundary is mandatory:

| Responsibility | Owner |
|---|---|
| Authoring, proposal editing, review queues, reviewer decisions, publication workflow | Level 10 LocalizationEditor |
| Runtime catalog loading, key lookup, fallback, interpolation, plural selection, text direction | Level 6 LocalizationRuntime |
| Locale metadata and shared localization data contracts | The explicitly designated shared localization contract owner |
| Provider credentials, network transport, rate limiting, remote service configuration | Host application / provider integration |
| Glyph shaping, font fallback, bidirectional visual layout | Presentation and rendering layers |
| Persistence and project-level source control policy | Project/content infrastructure, integrated through explicit interfaces |

The Studio editor may depend on the runtime's public contract where needed to validate the output it intends to publish. The runtime must never depend on LocalizationEditor, Studio UI, reviewer state, provider SDKs, or network availability.

A game or packaged runtime must be able to load already-published catalogs without loading the editor module or any machine-translation provider.

## 2. CMake target contract

The module must expose one canonical target:

- Build target: `GPlatformLocalizationEditor`
- Consumer alias: `GPlatform::LocalizationEditor`
- Export name: `LocalizationEditor`
- Public language requirement: C++20
- Public include root: the module's `include/` directory while building and the package include directory after installation.

The alias is the stable consumer-facing name. Internal consumers should link the canonical namespaced target rather than reconstructing include paths or depending on source-tree locations.

The target must accurately express its usage requirements:

1. Public headers and their transitive requirements must be represented by target properties.
2. Include directories must use `BUILD_INTERFACE` and `INSTALL_INTERFACE`; no absolute source or build directory may leak into the installed package.
3. Compile features must be declared on the target that owns the public C++ interface.
4. Dependencies required by public headers must be public/interface dependencies. Implementation-only dependencies must remain private.
5. A consumer must not need to include module-private directories or manually add compiler flags to use the public API.
6. The target must not silently change the compiler, CRT, exception, RTTI, or ABI policy selected by the repository/toolchain.
7. The module must not create global include directories, global compile definitions, or directory-wide compiler options to compensate for missing target usage requirements.

If the module remains header-only, an INTERFACE library is appropriate. If non-inline implementation sources, generated sources, or compiled resources become part of the module, the target type and install/export rules must be upgraded deliberately. The target type must reflect the actual implementation rather than being retained as an accidental historical choice.

## 3. Dependency direction and target graph

The intended dependency graph is:

```text
Studio / LocalizationEditor
        |
        +----> shared localization contracts
        |
        +----> LocalizationRuntime (public contract, where required)
        |
        +----> host-supplied provider interfaces
        |
        +----> project/content persistence interfaces

Game / packaged application
        |
        +----> LocalizationRuntime
        |
        +----> published localization catalogs
```

Rules:

- LocalizationEditor may consume LocalizationRuntime; LocalizationRuntime must not link back to LocalizationEditor.
- The runtime target must not acquire dependencies on UI frameworks, editor widgets, Studio hosts, provider SDKs, HTTP clients, credentials, or reviewer workflow types.
- Provider integrations must be injected through narrow interfaces. The editor module must not instantiate a provider using embedded credentials or silently perform network requests.
- Optional integrations must remain optional at configure and link time unless a product profile explicitly requires them.
- No dependency cycle may be introduced through an umbrella target, convenience alias, or transitive public link.
- The root project must configure prerequisite owners before consumers. The root build must not compensate for an incorrectly declared module dependency by relying on incidental target creation order.
- The module must not reach into another level's private source tree. Cross-level integration must use public targets and public headers.

## 4. Public API and source layout

The public interface must be deliberate, minimal, documented, and stable. Public headers belong below:

```text
LocalizationEditor/
  CMakeLists.txt
  README.md
  include/
    GPlatform/
      Editor/
        ... public localization authoring and review contracts ...
  src/
    ... non-inline implementation, if required ...
  tests/
    ... module-owned tests ...
```

The exact header set is governed by the implemented public API. Do not add speculative headers merely to make the directory look complete.

Public contracts should cover the following capabilities when those capabilities are part of the product:

- Translation proposal identity and source/target locale metadata.
- Explicit proposal lifecycle and reviewer decision data.
- Provider abstraction and provider result/error representation.
- Validation results with actionable diagnostics.
- Catalog publication request/result contracts.
- Persistence boundaries and revision/conflict information.
- Audit metadata sufficient to establish who approved what and which source revision was reviewed.

Public API requirements:

- Use explicit, documented types instead of ambiguous positional strings where a value has a constrained meaning.
- Define stable proposal identity independently of mutable proposal text.
- Validate locale identifiers, keys, source text, and target text at trust boundaries.
- Avoid hidden global state and implicit provider selection.
- Make failure observable through structured results or documented error contracts.
- Define ownership, lifetime, thread-safety, cancellation, and exception guarantees for every provider and callback interface.
- Keep UI-framework types out of the core authoring/review API unless the module is explicitly a UI adapter.
- Preserve UTF-8 as the interchange encoding and never corrupt Unicode by byte-wise case conversion, truncation, or reversal.

## 5. Translation proposal lifecycle and human approval

Machine-generated content is untrusted draft material. It must never become publishable merely because a provider returned a successful response.

The required state model must distinguish at least:

- Draft / locally authored
- Pending review
- Approved
- Rejected
- Superseded or withdrawn
- Published (with a publication revision or immutable publication record)

The exact state names may differ, but transitions must be explicit and validated.

Mandatory invariants:

1. A machine proposal always enters a non-approved state.
2. Provider success is not reviewer approval.
3. Only an authorized human action can approve a proposal.
4. Rejected, pending, withdrawn, or superseded proposals cannot enter a published catalog.
5. Approval applies to a specific immutable proposal revision, source revision, target locale, and reviewer identity.
6. Editing an approved proposal invalidates the previous approval or creates a new revision requiring review.
7. A stale reviewer decision must not approve content that changed after review.
8. Repeated requests must not create accidental duplicate identities or silently overwrite a reviewed revision.
9. Every transition must produce an auditable result, including rejection reason and validation failures where applicable.
10. Publication must re-check approval and validation at the publication boundary; it must not trust a UI button's earlier checks.

The workflow must define behavior for concurrent reviewers, duplicate proposals, source text changes, provider retries, provider timeouts, and publication conflicts.

## 6. Provider integration and operational safety

Translation providers are host-supplied adapters. The editor core defines the contract; the host owns credentials, endpoint selection, transport, retries, quotas, and provider lifecycle.

Required behavior:

- No API key, token, password, or provider secret may be stored in a catalog, proposal, source file, test fixture, log, or generated package.
- Provider calls must support cancellation and bounded execution time.
- Failures must be distinguishable: invalid request, unavailable provider, timeout, rate limit, authentication/authorization failure, malformed response, and cancellation.
- Provider output must pass the same validation and review gate as any other proposal.
- Provider output must not overwrite approved content automatically.
- Provider calls must not block the Studio UI thread.
- Retry behavior must be bounded and must respect provider rate-limit responses.
- Diagnostics must redact secrets and avoid logging full sensitive source strings unless explicitly authorized by project policy.
- Offline operation must remain possible for all authoring, review, and runtime use cases that do not require a remote provider.

The module must not require an internet connection at configure, compile, link, install, or runtime merely to use local authoring/review functionality.

## 7. Catalog validation and publication contract

Before publication, the editor must validate the candidate catalog against the runtime's actual consumption contract.

Validation must cover, as applicable:

- Valid UTF-8 and well-formed serialization.
- Required locale metadata and supported text direction values.
- Unique and valid translation keys.
- Correct entry value types.
- Required plural `other` form and valid plural structure.
- Valid named interpolation parameters and parameter consistency with source entries.
- Missing, empty, malformed, or unsupported values.
- Fallback locale and fallback-chain consistency.
- Locale-specific metadata and supported plural-rule declarations.
- Duplicate/conflicting entries and stale source revisions.
- Catalog size and resource limits.
- Publication policy and reviewer authorization.

Publication must be transactional:

1. Build and validate a complete candidate artifact.
2. Verify the approval record matches the exact candidate revision.
3. Write to a unique temporary destination in the same storage domain where atomic replacement is supported.
4. Flush/close and verify the candidate according to the persistence contract.
5. Atomically replace or commit the published artifact.
6. Preserve the previous valid publication if any step fails.
7. Return a structured result identifying the published revision or the failure stage.

A partially written catalog must never replace a previously valid catalog. The runtime must continue to load the last valid published version when a new publication is invalid or interrupted.

The published format must be versioned and documented. Schema evolution must define compatibility, migration, and rejection behavior. Editor-only review metadata must not leak into runtime catalogs unless the runtime schema explicitly requires a safe subset.

## 8. CMake configuration behavior

The module must obey repository-wide build policy.

- Test executables and test-only dependencies must be created only when `GPLATFORM_BUILD_TESTS` is enabled.
- Tests must register with CTest using unique, stable names.
- Production consumers must not inherit test-only include paths, libraries, compile definitions, or source files.
- Configuration must fail clearly when a required dependency is genuinely unavailable; optional integrations must not be marked REQUIRED.
- All options must have documented defaults and precise effects.
- The module must not redefine the repository's global test switch or introduce a competing test policy.
- The module must not enable testing globally as a side effect when the root build owns that policy.
- CMake minimum-version and policy requirements must be compatible with the repository's declared baseline.
- Build output must remain out-of-source.
- Paths must be quoted and robust to spaces and non-ASCII characters.
- Generator expressions must be used only where they are valid for the relevant target property.
- Platform-specific flags must be guarded by the appropriate compiler/platform condition.
- Warning options should be target-scoped and consistent with repository policy; warnings-as-errors must follow the repository-level option rather than being forced locally.
- Sanitizer, CRT, architecture, and configuration policy must be inherited from the repository/toolchain and not contradicted by the module.

## 9. Installation, export, and downstream consumption

Installation is part of the module's public contract, not an optional afterthought.

The module must:

1. Install every public header required by its target and no private test/source implementation.
2. Install or export the canonical target through the repository's designated export set.
3. Use the repository's GNUInstallDirs conventions for include and library destinations.
4. Ensure all referenced exported dependencies are also exported or discoverable by the downstream package.
5. Preserve the namespaced consumer target `GPlatform::LocalizationEditor` after package import.
6. Ensure the exported interface contains no source-tree or build-tree paths.
7. Avoid installing unrelated headers by recursively copying a broad shared include tree unless that is an intentional, documented ownership contract.
8. Avoid collisions when multiple GPlatform modules install into the shared `include/GPlatform` namespace.
9. Define package dependency discovery so a downstream consumer can resolve the runtime and other public dependencies.
10. Support installation to a custom prefix and relocation of that prefix where the repository's package model promises relocatability.

The export set must not contain an unresolved reference to an unexported target. If LocalizationEditor links publicly to LocalizationRuntime, a clean downstream configure must be able to resolve the runtime target before it imports or links the editor target.

A required packaging verification must configure a separate minimal consumer project using only the installed package. It must not use the repository source tree as an accidental include or link fallback.

## 10. Test architecture and required evidence

Tests must exercise the real public target and real production implementation. A test file existing in the tree is not proof that it is built, registered, executed, or meaningful.

### 10.1 Unit tests

At minimum:

- Proposal construction and validation.
- Stable identity and duplicate handling.
- Every legal and illegal lifecycle transition.
- Approval/rejection authorization boundaries.
- Editing after approval and approval invalidation.
- Locale and UTF-8 validation.
- Placeholder/interpolation consistency.
- Plural catalog validation.
- Provider success, empty result, malformed result, exception, timeout, cancellation, and rate limiting.
- Structured diagnostics and secret redaction.
- Publication eligibility rules.

### 10.2 Integration tests

- Editor validation against the actual LocalizationRuntime catalog contract.
- Approved proposal to catalog publication.
- Published catalog loaded by LocalizationRuntime.
- Fallback and locale metadata preserved across publication.
- Provider adapter injection without a concrete provider dependency in the editor core.
- Persistence adapter integration and revision conflict handling.
- Clean offline workflow using local catalogs and a fake provider only where the test explicitly exercises the provider boundary.

### 10.3 Concurrency and isolation tests

- Concurrent reviewer decisions against the same proposal revision.
- Concurrent edits and publication attempts.
- Duplicate provider completion and retry races.
- No UI-thread blocking in asynchronous host integration.
- No data races in shared workflow services when the API claims thread safety.
- Cancellation racing with provider completion.
- No shared mutable editor state leaking into runtime consumers.

### 10.4 Failure-recovery tests

- Process interruption during candidate publication.
- Disk-full and permission failures.
- Temporary-file creation and replacement failures.
- Invalid candidate after a previously valid publication.
- Provider timeout, disconnection, and malformed response.
- Stale approval and source-revision conflict.
- Recovery must preserve the last valid published catalog and must never promote an unapproved proposal.

### 10.5 Security tests

- Secrets absent from logs, catalogs, package artifacts, and diagnostics.
- Malformed and oversized catalog inputs rejected safely.
- Path traversal and unsafe output-path attempts rejected by the persistence boundary.
- Untrusted provider output cannot bypass validation or approval.
- Unauthorized reviewer actions rejected.
- Unicode and serialization edge cases handled without truncation or corruption.

### 10.6 CMake and packaging tests

- Configure with tests disabled.
- Configure with tests enabled.
- Build the canonical target.
- Verify the test target is absent when tests are disabled.
- Verify expected CTest registration when enabled.
- Install to a clean temporary prefix.
- Configure and link a minimal downstream consumer from that prefix.
- Verify exported targets and public headers are complete.
- Verify no build/source path leaks into installed export files.
- Verify no dependency cycle or unintended runtime-to-editor dependency.

Stress and performance tests may be opt-in under the repository's established policy. They must measure real operations and report reproducible inputs, environment, and results.

## 11. CTest naming, labels, and test quality

CTest names must be stable and unique across the repository. Labels should identify the module and test class, for example:

- `localization`
- `studio`
- `unit`
- `integration`
- `concurrency`
- `failure-recovery`
- `security`
- `cmake`
- `packaging`

Assertions must remain active in every supported configuration. Test targets must not rely on side effects inside assertions, because release configurations may disable standard `assert`. Prefer the repository's established test framework or explicit always-active checks.

Each test must fail when the behavior under test is broken. Fake providers are valid for deterministic boundary tests, but they must not be represented as real external-provider verification.

## 12. Build and verification commands

The following commands describe expected verification workflows. They are specifications, not claims that they have been executed.

Configure with tests disabled:

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=OFF
```

Configure with tests enabled:

```powershell
cmake -S . -B build-tests -DGPLATFORM_BUILD_TESTS=ON
```

Build the module target:

```powershell
cmake --build build-tests --config Debug --target GPlatformLocalizationEditor
```

Run localization tests:

```powershell
ctest --test-dir build-tests -C Debug -L localization --output-on-failure
```

Install to an isolated prefix:

```powershell
cmake --install build-tests --config Debug --prefix install-localization
```

A separate downstream-consumer configure/build must then use the installed package only. Exact package-discovery commands depend on the repository's authoritative package configuration and must be documented when that package contract is finalized.

## 13. Diagnostics and maintainability

CMake configuration errors must identify:

- The missing target or dependency.
- The module and configuration option involved.
- The expected remediation.
- Whether the dependency is mandatory or optional.

The build must not silently skip a required source, test, export, or dependency. It must not report successful packaging when the exported target cannot be consumed.

Keep the CMake file declarative. Move complex verification logic into focused CMake scripts or dedicated test projects rather than embedding opaque shell commands or brittle path parsing in the module.

Avoid duplicated target definitions, duplicate aliases, repeated installation of unrelated files, and module-specific workarounds for repository-wide policies.

## 14. Completion gates

LocalizationEditor is production-ready only when all applicable gates are proven:

| Gate | Required proof |
|---|---|
| Ownership | Level 10 owns authoring/review; Level 6 owns runtime behavior |
| Dependency direction | No runtime-to-editor or provider-to-runtime coupling |
| Public target | Canonical target and alias work for in-tree consumers |
| API contract | Public headers and usage requirements are complete |
| Workflow integrity | Only explicit human approval permits publication |
| Revision safety | Stale approvals and concurrent edits cannot publish wrong content |
| Catalog compatibility | Runtime accepts published artifacts and rejects malformed ones |
| Failure safety | Failed publication preserves the last valid artifact |
| Provider isolation | Credentials and network transport remain host-owned |
| Tests | Unit, integration, concurrency, recovery, and security claims have executable evidence |
| CMake policy | Test gating, platform policy, and repository options are respected |
| Installation | Headers and exported targets install correctly |
| Downstream use | A clean external consumer configures, compiles, and links |
| Documentation | Claims match actual code, tests, and verified build results |

A gate must be marked **not verified** until its evidence exists. Planned behavior, a source file, a test name, or a successful configure alone is not proof of production readiness.

## 15. Explicit non-goals

LocalizationEditor must not:

- Become a second localization runtime.
- Make runtime catalog loading depend on Studio.
- Embed third-party provider credentials.
- Perform unreviewed machine translation publication.
- Reverse Unicode strings to simulate RTL support.
- Own font shaping or renderer layout.
- Introduce a hidden network dependency into ordinary local editing.
- Export test utilities as production public API.
- Duplicate shared localization contracts owned by another level.
- Claim test, package, platform, or provider support without executable verification.

---

## 16. Change-control rule

Any change to this module's CMake target, public headers, dependency graph, install/export behavior, test registration, or supported build profile must update this specification when the contract changes.

Before declaring a change complete, report separately:

1. Files actually changed.
2. Targets actually configured and built.
3. Tests actually executed and their results.
4. Installation and downstream-consumer verification.
5. Platform/toolchain limitations.
6. Remaining unverified requirements.

Never equate documentation of a requirement with implementation of that requirement.
