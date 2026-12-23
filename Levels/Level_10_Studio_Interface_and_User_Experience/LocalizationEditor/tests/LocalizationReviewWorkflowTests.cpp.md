# LocalizationReviewWorkflowTests — Test Specification

> **Document type:** Normative test-file specification  
> **Owner:** Level 10 — Studio Interface and User Experience / LocalizationEditor  
> **Test source:** `tests/LocalizationReviewWorkflowTests.cpp`  
> **Public API:** `GPlatform/Editor/LocalizationReviewWorkflow.hpp`  
> **Namespace:** `GPlatform::Editor`  
> **Language:** C++20  
> **Build target:** `GPlatformLocalizationReviewTests`  
> **CTest name:** `GPlatform.LocalizationReview`  
> **Gate:** `GPLATFORM_BUILD_TESTS`  
> **Runtime contract:** Level 6 — `LocalizationRuntime`

This document specifies what this test file and its associated test architecture **must guarantee**. It is normative and forward-looking. It describes the required test behavior, not a claim that the current implementation, test suite, build, or integrations already satisfy it.

The suite must exercise the real production workflow and public contracts. A method-call smoke test, a fake-only scenario, or the existence of a test source file is not evidence of production correctness.

---

## 1. Mission and ownership

This file owns executable verification of the Level 10 localization proposal and human-review workflow. It must establish that:

1. Proposal identity is stable and revisions are explicit and immutable.
2. Lifecycle transitions obey a well-defined state machine.
3. Machine-generated text remains untrusted and cannot become approved or published automatically.
4. Reviewer decisions are authorized, attributable, durable, and bound to the exact revision reviewed.
5. Stale source data, stale decisions, and concurrent modifications cannot silently overwrite newer work.
6. Validation agrees with the catalog contract consumed by Level 6 LocalizationRuntime.
7. Persistence failures, restarts, cancellation, and recovery never create false success.
8. Publication includes only validated, currently approved revisions and preserves the last valid catalog on failure.
9. Failure modes are explicit, diagnosable, and testable.
10. CMake/CTest registration and package boundaries expose the tests without leaking test-only dependencies into production.

### Ownership boundaries

| Concern | Required owner / test boundary |
|---|---|
| Proposal lifecycle, review decisions, revision checks | Level 10 LocalizationEditor production API |
| Reviewer identity and authorization | Host authorization contract, injected in tests |
| Machine translation | Injected provider interface; deterministic fake for boundary tests |
| Durable proposal and audit state | Production persistence adapter in integration tests |
| Catalog validation and runtime loading | Actual Level 6 LocalizationRuntime public contract |
| Atomic catalog publication | Owning publication/persistence adapter |
| Widgets, rendering, keyboard navigation | Separate Studio UI tests |
| CMake registration and install/export | Dedicated build/package verification |

LocalizationEditor may consume Level 6 public contracts. Level 6 must never depend on LocalizationEditor, reviewer state, Studio UI, provider SDKs, or network availability.

## 2. Relationship to the production contract

The suite must remain aligned with:

- `include/GPlatform/Editor/LocalizationReviewWorkflow.hpp`
- `include/GPlatform/Editor/LocalizationReviewWorkflow.hpp.md`
- `LocalizationEditor/README.md`
- Level 6 LocalizationRuntime's public catalog contract and tests.

The intended workflow contract must distinguish at least:

- stable proposal ID;
- immutable proposal revision;
- source-entry identity and source revision/digest;
- canonical source and target locale;
- target catalog revision;
- creator and reviewer identities;
- provider provenance;
- validation report and rule-set version;
- immutable review decision;
- publication revision/record;
- structured operation result and error category.

Tests must use public types and observable behavior. They must not inspect private maps, depend on implementation-specific container ordering, or recreate the production state machine inside test code.

## 3. Test engineering rules

### 3.1 Real production path

- Link the real `GPlatform::LocalizationEditor` target.
- Exercise the production workflow implementation.
- Use production persistence/runtime/publication adapters for integration claims.
- Use fakes only at explicit boundaries such as provider, clock, authorization, executor, or fault injection.
- A fake provider is not evidence that a real external translation service works.
- Do not mock the workflow itself in tests that claim to verify workflow behavior.

### 3.2 Assertions must always execute

**Never place an operation with side effects inside standard `assert(...)`.** When `NDEBUG` is defined, standard assertions can be removed, taking the operation itself out of the test.

For example, do not write:

```cpp
assert(workflow.Approve(id, revision));
```

Instead, execute the operation first, retain its result, and pass that result to the repository's always-active test assertion/check facility.

The test framework or helper must:
- evaluate checks in every build configuration;
- report the failed condition, file, and line;
- return a non-zero process exit code on failure;
- not rely solely on compiler-specific undefinition of `NDEBUG`.

This is a correctness requirement, not a style preference.

### 3.3 Determinism and isolation

- No test depends on real network access.
- No test depends on wall-clock sleeps.
- Use an injectable clock for timestamps, expiry, and deadlines.
- Use barriers, latches, promises, controlled executors, or equivalent synchronization for concurrency tests.
- Use isolated temporary directories and unique test records.
- Tests must be independent of execution order and external project files.
- Every asynchronous test must have bounded completion and deterministic cleanup.
- Avoid global mutable fixtures and hidden cross-test state.

### 3.4 Verify outcomes

Check returned results, state before/after, revision values, audit records, diagnostics, durable side effects, and recovery behavior. A call count or a single boolean is insufficient when the contract promises more.

## 4. Required fixtures and test doubles

### 4.1 Workflow fixture

Provide reusable setup for the real workflow and its declared dependencies. Helpers should create valid source entries, canonical locales, proposals, pending revisions, and publication candidates through public APIs. The fixture should support snapshot retrieval, audit inspection, and workflow reconstruction over the same repository.

The fixture must not mutate private workflow storage or bypass validation.

### 4.2 Deterministic translation provider

The fake provider must be able to produce controlled outcomes:

- valid translation;
- empty or absent result;
- malformed UTF-8;
- unsupported locale pair;
- structured provider failure;
- rate limit;
- timeout;
- cancellation;
- late completion after cancellation;
- duplicate completion;
- exception, if the provider interface permits it.

Capture safe request metadata for assertions. Never use real credentials or claim to test translation quality.

### 4.3 Authorization adapter

Support authorized and unauthorized actors, read-only actors, revoked permissions, wrong project scope, wrong locale/namespace scope, self-review policy violations, and role changes between request and commit.

The workflow must obtain actor identity and authorization from its injected contract. A caller-provided display name or boolean must never be treated as proof of authority.

### 4.4 Persistence and fault injection

Where supported by the production persistence contract, inject:

- write and commit failures;
- flush failure;
- disk-full and permission-denied conditions;
- interrupted transactions;
- corrupt or truncated records;
- unsupported schema versions;
- migration failure;
- atomic replacement failure;
- restart before and after commit.

Use fakes for precise unit fault tests, but include integration tests against the real persistence adapter.

### 4.5 Clock and executor

Use an injected clock and controlled executor wherever the API supports them. Tests must be able to advance time and decide exactly when provider or observer work executes.

## 5. Unit-test requirements

Each behavior below should be independently diagnosable. Avoid one long scenario where an early failure hides unrelated contract failures.

### 5.1 Proposal input, locale, and identity

Verify:

- valid proposal construction;
- rejection of empty or invalid required fields;
- malformed UTF-8 rejection;
- locale validation and canonicalization according to the shared locale policy;
- rejection when source and target locales are equal after canonicalization;
- stable identity when mutable text, note, state, or timestamps change;
- distinct identities for different project scopes, keys, target locales, and proposal IDs as defined by contract;
- no identity collision from delimiters or unusual Unicode;
- duplicate requests are idempotent or return an explicit conflict;
- revisions are ordered unambiguously;
- creating a new revision never mutates an old revision.

Do not prescribe an implementation-specific identity encoding. Test public identity semantics.

### 5.2 Lifecycle state machine

Test every legal and illegal transition across Draft, PendingReview, Approved, Rejected, Withdrawn, Superseded, and Published (or the contract's equivalent states).

At minimum verify:

- draft submission creates the intended pending revision;
- pending revision may be approved or rejected only through authorized decisions;
- withdrawal follows the configured policy;
- editing approved content creates a new revision and does not transfer approval;
- rejected content can be revised only as a new revision;
- source changes invalidate or supersede the previous review basis;
- published records are immutable;
- invalid transitions return structured errors and leave state unchanged;
- repeated commands do not create duplicate decisions or corrupt history.

For every transition, check both the result and the authoritative state afterward.

### 5.3 Human review and authorization

Verify:

- authorized reviewer can decide on the exact pending revision;
- unauthorized reviewer cannot approve, reject, withdraw, or publish;
- authorization is enforced at the workflow service boundary, not merely in UI controls;
- forged actor IDs/display names cannot grant authority;
- permission revocation is observed according to the authorization contract;
- self-approval and separation-of-duties rules are enforced when configured;
- rejection reasons are retained;
- reviewer comments do not mutate immutable proposal content;
- decision records contain reviewer identity, timestamp, proposal revision, source revision, and validation context;
- approval of revision N does not approve revision N+1;
- stale expected revision returns a conflict and leaves current state unchanged.

### 5.4 Machine-translation boundary

Verify:

- successful provider result creates only Draft or PendingReview content;
- provider success never creates Approved or Published content;
- empty/missing results are explicit failures;
- malformed output is rejected before becoming a valid proposal;
- provider exceptions and structured failures are mapped without false success;
- unsupported locale pairs, timeout, cancellation, and rate limits remain distinguishable;
- late or duplicate completion cannot overwrite a newer revision;
- safe provider/model provenance may be retained;
- credentials, tokens, headers, and secret-bearing URLs are never persisted or logged.

### 5.5 Validation and diagnostics

Verify deterministic validation of:

- key validity and uniqueness;
- canonical locale and supported direction metadata;
- UTF-8 and serialization constraints;
- required catalog fields;
- string and plural entry forms supported by the runtime;
- required plural `other` form;
- interpolation placeholder compatibility;
- missing, extra, malformed, or unsupported parameters;
- empty and oversized values;
- stale source revision;
- unsupported catalog schema/version;
- duplicate/conflicting entries;
- diagnostics with stable codes, severity, affected key/locale, and rule-set version;
- blocking versus non-blocking diagnostics;
- redaction where privacy policy requires it.

Use the actual runtime catalog contract. Do not duplicate a test-only schema and label it runtime compatibility.

### 5.6 Queries and snapshots

Verify filtering by locale, key, state, author, reviewer, and validation status where exposed; stable ordering; pagination without omissions/duplicates under the documented snapshot model; immutable returned snapshots; safe snapshot lifetime after later mutations; and clear distinction between an empty result and query failure.

## 6. Integration-test requirements

Unit tests cannot prove that editor, runtime, persistence, and publication owners are connected. Integration tests must use their real public targets and adapters.

### 6.1 Runtime catalog compatibility

A complete integration scenario must:

1. Create/load a source catalog through the authoritative localization contract.
2. Create a target proposal through the real LocalizationEditor workflow.
3. Validate it against the actual runtime catalog contract.
4. Approve the exact immutable revision through the authorization boundary.
5. Produce a publication candidate through the owning publication service.
6. Commit using the production persistence/publication adapter.
7. Load the resulting catalog through the real Level 6 LocalizationRuntime loader.
8. Verify locale, direction, keys, string/plural entries, fallback, and interpolation behavior relevant to the candidate.
9. Verify the runtime has no dependency on LocalizationEditor or translation-provider integrations.

The test must fail if the editor produces an artifact the runtime cannot load or interprets differently from the validated candidate.

### 6.2 Durable review and audit history

Verify proposal creation, revisions, decisions, rejection reasons, and audit metadata survive workflow reconstruction. Verify committed decisions remain committed after later failures, uncommitted decisions are not reported as committed, corrupt records are rejected/quarantined according to policy, migrations preserve identity and audit meaning, and unsupported future schemas fail safely without destructive rewriting.

### 6.3 Transactional publication

Verify only current approved/validated revisions are eligible; source/catalog revision changes invalidate stale candidates; approval is rechecked at commit; candidate output is prepared before replacement; success creates an immutable publication record; failure preserves the last known-good catalog; temporary artifacts are cleaned or recoverable; runtime sees the new catalog only after commit; and retries do not duplicate publication or break audit continuity.

## 7. Concurrency and isolation tests

Use deterministic synchronization, not timing guesses.

Required scenarios:

- two reviewers decide on the same pending revision;
- edit races with approval;
- source revision changes during review;
- two publication attempts target the same catalog revision;
- independent proposals update concurrently;
- provider completion races with cancellation;
- duplicate provider completions race;
- permission revocation races with a review command;
- shutdown races with outstanding callbacks;
- observer reentrancy where supported;
- list/query snapshots run concurrently with updates.

Assert that:
- at most one conflicting decision wins for the same expected revision;
- no lost update occurs where optimistic concurrency is promised;
- stale approval never becomes current;
- callbacks cannot access destroyed workflow/UI objects;
- partially committed state is never visible;
- documented thread-safe operations have no data races;
- lock ordering and callbacks do not deadlock;
- external provider, persistence, authorization, and observer callbacks are not executed while internal locks are held unless the contract explicitly guarantees safe behavior.

If the API is thread-affine instead of thread-safe, verify its executor/thread contract and deterministic rejection or marshaling of off-thread calls. Never imply thread safety that is not promised.

## 8. Failure-recovery tests

Test state before, during, and after each injected failure.

Required cases include persistence unavailable during creation; storage failure during reviewer decision; interrupted audit append; disk-full/permission failures; temporary-file or replacement failure; process interruption before commit and after commit but before acknowledgement; truncated/corrupt records; unsupported schema; failed migration and rollback; provider timeout/cancellation/lost response/late completion; restart with provider work pending; stale approval after source modification; and publication interruption before/after candidate verification.

Invariants:

1. Failed operations never return success-shaped results.
2. Failed durable transitions do not appear in authoritative state.
3. A committed transition remains recoverable even if its acknowledgement is lost.
4. Restart reconstructs the last committed state and audit history.
5. Recovery never approves or publishes an unapproved revision.
6. Failed publication preserves the previous valid catalog.
7. Recovery actions are observable and audited when they change durable state.

## 9. Security and privacy tests

Verify authorization on privileged operations; project and locale/namespace isolation; forged reviewer identity rejection; provider output cannot bypass validation or approval; malformed UTF-8 and hostile control characters are handled safely; text/key/note/metadata/batch limits are enforced; malformed serialization is rejected; secrets are absent from logs, diagnostics, catalogs, audit records, and test output; unsafe output paths are rejected by the persistence boundary; and hostile provider metadata cannot inject executable markup into UI-facing diagnostics.

Do not claim cryptographic audit protection or tamper evidence unless the real store implements and tests it.

## 10. Stress and performance tests

Stress tests may be separate opt-in targets according to repository policy. They must exercise real operations and report reproducible evidence.

Workloads should include large queues across locales, repeated filtering/pagination, high-volume proposal revisions, many concurrent reviewers, long audit histories, provider completion bursts, repeated workflow reconstruction/shutdown, and realistic catalog validation sizes.

Measure throughput, latency distribution, memory growth, and conflict/failure rates where relevant. Record workload, machine, compiler, build configuration, and duration. Do not invent thresholds; derive them from product requirements and measured baselines.

## 11. Test organization

The file may use the repository's selected framework and grouped suites. Recommended logical groups:

| Group | Coverage |
|---|---|
| Proposal identity | Input, locale, identity, duplicate and revision semantics |
| Lifecycle | Valid/invalid state transitions |
| Review authorization | Identity, permissions, decisions, audit |
| Machine proposals | Provider outcomes, cancellation, provenance |
| Validation | Runtime-compatible catalog and placeholder rules |
| Persistence | Durable state and restart |
| Publication | Approved candidate to runtime-loadable catalog |
| Concurrency | Conflicts, races, shutdown, isolation |
| Recovery | Fault injection and crash boundaries |
| Security | Authorization, input bounds, secret redaction |
| Stress | Large queues and sustained workloads |

Keep focused unit tests in this file. When integration, concurrency, recovery, security, or stress coverage requires separate dependencies or becomes too large, split it into dedicated source files and CMake/CTest targets. Do not turn this file into an unmaintainable monolith. Do not add empty suites merely to increase apparent coverage.

CTest names must be stable and unique. Labels should accurately identify existing coverage, for example `localization`, `studio`, `review`, `unit`, `integration`, `concurrency`, `failure-recovery`, `security`, and `stress`.

## 12. CMake and CTest contract

The inspected module CMake currently creates `GPlatformLocalizationReviewTests` and registers `GPlatform.LocalizationReview` only when `GPLATFORM_BUILD_TESTS` is enabled. The executable links `GPlatform::LocalizationEditor`.

Preserve repository policy:

- test targets and test-only dependencies exist only when `GPLATFORM_BUILD_TESTS` is enabled;
- production consumers do not inherit test-only includes, libraries, definitions, or sources;
- tests link the real public LocalizationEditor target;
- runtime integration tests link the real LocalizationRuntime target through declared dependencies;
- test names are unique and labels reflect actual coverage;
- any failed check returns a non-zero process status;
- checks remain active in Debug and Release;
- no module-local global test policy overrides the root project;
- no workflow is triggered automatically by a source-control push.

The suite must not depend on a developer's existing build directory or on side effects hidden inside `assert`.

## 13. Verification commands

These commands describe expected local verification. They are not claims that they have been executed.

Configure with tests enabled:

```powershell
cmake -S . -B build-tests -DGPLATFORM_BUILD_TESTS=ON
```

Build the review test target:

```powershell
cmake --build build-tests --config Debug --target GPlatformLocalizationReviewTests
```

Run the registered test:

```powershell
ctest --test-dir build-tests -C Debug -R "^GPlatform\\.LocalizationReview$" --output-on-failure
```

Run localization-labelled tests:

```powershell
ctest --test-dir build-tests -C Debug -L localization --output-on-failure
```

Repeat in Release to prove checks remain active:

```powershell
cmake --build build-tests --config Release --target GPlatformLocalizationReviewTests
ctest --test-dir build-tests -C Release -R "^GPlatform\\.LocalizationReview$" --output-on-failure
```

Add exact commands for separate suites only when their targets exist. A command in documentation is a usage instruction, not evidence of execution.

## 14. Evidence and reporting

For every verification run, record exact commit SHA, OS/architecture, compiler/version, CMake version/generator, build configuration, exact commands, test names executed, pass/fail/skip/not-run counts, logs, and environmental limitations.

Distinguish these statuses:

- **Implemented:** production behavior exists in code.
- **Integrated:** real owning components are connected.
- **Built:** the relevant target compiled.
- **Tested:** the named test actually executed.
- **Verified:** expected behavior was observed and recorded.
- **Not run:** no execution evidence exists.
- **Blocked:** execution was prevented by a stated constraint.
- **Planned:** requirement exists only as a future contract.

A source file, assertion, test name, successful configure, or README statement is not proof that a test passed.

## 15. Inspected baseline — gaps, not the target

At the inspected `main` baseline, this test source is a short standalone program that:

- defines a synchronous fake provider returning a prefixed source string;
- requests one machine proposal;
- checks one pending proposal and no approved proposals;
- approves by key and locale;
- checks pending/approved counts;
- rejects the same key/locale and checks the approved list becomes empty;
- rejects one proposal with empty required fields.

The module CMake registers one executable/test under `GPLATFORM_BUILD_TESTS`.

This is a narrow smoke scenario. It does not prove immutable revisions, collision-safe identity, exact-revision decisions, reviewer authorization, durable audit, persistence/restart, source freshness, asynchronous provider behavior, cancellation, runtime validation, transactional publication, concurrency, failure recovery, security, stress, or package consumption.

**Critical test-correctness risk:** the current test places side-effecting calls such as proposal creation, approval, and rejection inside standard `assert(...)` expressions. When `NDEBUG` is defined, those expressions may be compiled out and the test can skip the operations it claims to verify. The current CMake adds `/UNDEBUG` in the MSVC branch, but the non-MSVC branch does not establish the same behavior. The correct solution is to execute operations outside assertions and use always-active checks, not to rely on that compiler-option asymmetry.

These observations describe the inspected test source and module CMake only. They are not an exhaustive audit of every repository file and do not claim the whole LocalizationEditor system has been built or run.

## 16. Completion gates

### Test correctness
- [ ] No side-effecting operation is embedded in standard `assert`.
- [ ] Checks remain active in Debug and Release.
- [ ] Failures provide actionable diagnostics and a non-zero exit code.
- [ ] Tests are deterministic, isolated, and order-independent.

### Workflow semantics
- [ ] Proposal identity and immutable revisions are tested.
- [ ] Every legal and illegal lifecycle transition is tested.
- [ ] Decisions bind to exact proposal/source revisions.
- [ ] Reviewer identity and authorization are enforced.
- [ ] Machine proposals cannot bypass human approval.
- [ ] Structured failures and validation diagnostics are tested.

### Integration and durability
- [ ] Actual runtime catalog compatibility is tested.
- [ ] Actual persistence and restart recovery are tested.
- [ ] Publication is transactional and preserves the last valid catalog.
- [ ] Concurrency and stale-revision conflicts are tested.
- [ ] Failure-recovery and security cases have executable coverage.

### Build and evidence
- [ ] CMake gates tests correctly.
- [ ] CTest names and labels are accurate and unique.
- [ ] Test-only dependencies do not leak into production.
- [ ] Relevant targets build in declared configurations.
- [ ] Test results come from actual execution.
- [ ] Unrun suites and environmental limitations are reported honestly.

A gate remains unchecked until implementation and evidence exist. A planned test or documented scenario does not satisfy it.

## 17. Change-control rules

Update this specification whenever the workflow API, lifecycle, persistence contract, runtime catalog schema, provider boundary, test framework, CMake target, CTest registration, or verification policy changes.

Before changing this test source:
1. Read the current public workflow header and its normative specification.
2. Read the LocalizationEditor CMake file and module README.
3. Read the Level 6 LocalizationRuntime public contract and relevant tests when catalog compatibility is affected.
4. Align tests with actual owner contracts and public interfaces.
5. Add no placeholder suite or fake subsystem to inflate coverage.
6. Report tests as passed only when they were executed.
7. Preserve direct-to-`main` repository workflow and do not trigger GitHub Actions after a push.

---

**Final rule:** this file must become executable evidence that localization review protects proposal identity, human authority, revision integrity, durable audit history, runtime compatibility, and safe publication. It must never turn a fake provider, skipped assertion, unexecuted test, or planned integration into a success claim.
