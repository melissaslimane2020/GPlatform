# LocalizationReviewWorkflow — Public API and Production Architecture Specification

> **Document type:** Normative public-header specification  
> **Owning system:** Level 10 — Studio Interface and User Experience / LocalizationEditor  
> **Public header:** \`include/GPlatform/Editor/LocalizationReviewWorkflow.hpp\`  
> **Namespace:** \`GPlatform::Editor\`  
> **Build target:** \`GPlatform::LocalizationEditor\`  
> **Language baseline:** C++20  
> **Runtime contract consumed:** Level 6 — \`GPlatform::LocalizationRuntime\`  
> **Status:** Required target contract; not an implementation-completion claim

This document defines what \`LocalizationReviewWorkflow.hpp\` and the workflow it exposes must guarantee when implemented to production quality. It is intentionally normative: it describes the required design, invariants, observable behavior, integration boundaries, failure semantics, and verification evidence. It does not treat the current header or its current tests as proof that these capabilities exist.

---

## 1. Purpose and system boundary

\`LocalizationReviewWorkflow\` is the Level 10 orchestration contract for reviewing proposed localization changes before they become eligible for publication. It coordinates proposal identity and revisions, validation, reviewer decisions, audit history, persistence, optional machine-translation suggestions, and the hand-off to the catalog publication owner.

It is a human-governed editorial workflow, not a translation engine, runtime catalog loader, general-purpose identity provider, provider SDK, UI widget, or project-wide source-control implementation.

The workflow must provide a trustworthy answer to these questions:

1. Which exact source entry and source revision is being translated?
2. Which target locale and proposal revision is under review?
3. Who or what created the proposal?
4. Which validation rules were applied, against which catalog/runtime contract?
5. Which authorized reviewer made the decision, and on which immutable revision?
6. Has the source changed since the proposal was created or reviewed?
7. Is the approved revision still the current revision?
8. Has the revision been withdrawn, superseded, or published?
9. Can the complete decision history be reconstructed after restart?
10. Can publication prove that it is consuming the exact approved and validated revision?

A workflow result must never imply that a translation is correct merely because it is non-empty, machine-generated, approved in an old revision, or present in an in-memory collection.

## 2. Ownership and dependency direction

The system boundary is mandatory:

| Responsibility | Canonical owner |
|---|---|
| Proposal lifecycle, editorial review, reviewer decisions, workflow validation orchestration, review audit | Level 10 LocalizationEditor |
| Runtime catalog parsing/loading, runtime key lookup, fallback lookup, interpolation, plural selection, text direction | Level 6 LocalizationRuntime |
| Project identity, source-document identity, asset identity, source revision acquisition | Corresponding Level 2 project/content owners |
| Reviewer authentication, identity, role and permission grants | Host application / authorization service |
| Machine-translation credentials, network transport, provider quotas, endpoint configuration | Host-supplied provider adapter |
| Durable project persistence, file transactions, project locking and source-control policy | Project/content persistence owner |
| Glyph shaping, font fallback, visual bidirectional layout | Presentation/rendering owners |

Dependency direction:

\`\`\`text
Studio host / Localization UI
          |
          v
LocalizationReviewWorkflow (Level 10)
   |          |             |
   |          |             +--> host authorization capability
   |          +----------------> project persistence / audit repository
   +---------------------------> Level 6 LocalizationRuntime public contract
   +---------------------------> injected translation provider (optional)

Published catalog
          |
          v
LocalizationRuntime (Level 6)
          |
          v
Game / packaged runtime
\`\`\`

Rules:

- Level 10 may consume Level 6's public catalog contract to validate publish candidates.
- Level 6 must never depend on Level 10, review state, reviewer identity, Studio UI, provider SDKs, or provider network access.
- Runtime consumers must not need the LocalizationEditor target or its dependencies.
- The workflow must not define a second runtime catalog model or load runtime catalogs through a private duplicate parser.
- Cross-level dependencies must use owner-exported targets and public headers. No repository-root shadow include tree or copied runtime types may be introduced.
- Provider and authorization implementations are injected by the host. The workflow must not select a provider implicitly or embed credentials.
- A provider being unavailable must not prevent local proposal editing, review, validation, or reading existing audit history.

## 3. Core domain model

The public API must use explicit domain types. A collection of positional strings and booleans is not a sufficient long-term contract for identity, revision, authorization, and failure.

### 3.1 Proposal identity

A proposal needs a stable identity that does not change when its translated text, reviewer note, state, or timestamps change.

The logical identity must distinguish at least:

- project/workspace scope;
- translation key;
- normalized target locale;
- source entry identity or stable source key;
- proposal identifier.

Proposal revision is a separate immutable version dimension. A revision must capture the exact source and target content reviewed.

The identity contract must not use a concatenated string with an undocumented delimiter as its only representation. It must avoid collisions, ambiguity, locale alias confusion, and accidental identity changes when text changes.

The workflow must distinguish:
- stable proposal identity;
- immutable proposal revision;
- source revision / source digest;
- target catalog revision;
- review decision identity;
- publication revision.

A source-text change creates a new review basis. It must not silently mutate the source snapshot associated with an existing approval.

### 3.2 Locale identity

Locale identifiers must be validated and normalized by one documented policy shared with the localization data contract. The policy must define accepted BCP 47 forms, casing, separator handling, deprecated aliases, extensions, and invalid subtags.

Normalization must not be confused with locale equivalence. The workflow must preserve the canonical locale value used by the project/catalog contract and must reject ambiguous or unsupported locale identifiers.

The current runtime normalizes underscores to hyphens and ASCII uppercase letters to lowercase. That behavior is a limited runtime implementation detail, not a complete BCP 47 implementation. The editor must not claim broader locale support until the shared locale contract and runtime agree.

Source and target locale must be distinct after canonical normalization.

### 3.3 Proposal content

A proposal revision must retain:

- stable proposal ID;
- monotonically increasing or otherwise unambiguously ordered revision;
- translation key;
- canonical source locale and target locale;
- source text snapshot;
- proposed target text;
- source revision identifier and/or cryptographic content digest;
- target catalog revision on which it was based;
- creator identity and creation time;
- last editor identity and modification time;
- provenance (human-authored, imported, or machine-suggested);
- provider/model metadata when applicable, without secrets;
- validation result and validation-rule version;
- state and transition metadata.

The exact serialized representation is an implementation decision, but every required field must be persisted or reproducibly derivable from an authoritative owner. A mutable pointer to a live source string is not a source snapshot.

### 3.4 Reviewer decision

An approval or rejection is a durable decision record, not merely a mutable enum field.

It must identify:

- proposal ID and exact proposal revision;
- source revision/digest reviewed;
- target locale and target catalog revision;
- reviewer subject ID from the host identity contract;
- authorization context/role evidence or a verifiable authorization decision reference;
- decision type;
- decision timestamp from an injected clock or authoritative timestamp service;
- reviewer note / rejection reason;
- validation report reference;
- expected prior revision or concurrency token;
- resulting workflow revision.

The system must never invent reviewer identity, use a display name as an authorization credential, or accept a caller-supplied boolean such as \`isAdmin\` as proof of authority.

## 4. Lifecycle and state machine

The workflow must model lifecycle transitions explicitly and reject invalid transitions. A state value must never be set directly by UI code or by a provider callback.

The required logical states are:

| State | Meaning |
|---|---|
| Draft | Editable proposal not yet submitted for review |
| PendingReview | Immutable revision submitted and awaiting a decision |
| Approved | Exact immutable revision approved by an authorized reviewer |
| Rejected | Exact submitted revision rejected; reason retained |
| Withdrawn | Proposal intentionally removed from active review |
| Superseded | A newer proposal/source revision replaces this revision |
| Published | Publication record confirms this approved revision was included in a published catalog |

Published status should be represented by an immutable publication record linked to the approved proposal revision. It must not erase the earlier approval decision or make publication state indistinguishable from review state.

### 4.1 Allowed transition principles

- Draft may be edited and then submitted.
- PendingReview may be approved, rejected, or withdrawn by an authorized actor.
- Approved content may be withdrawn before publication if policy permits.
- Editing an approved proposal must create a new revision that returns to Draft/PendingReview according to policy; the prior approval remains attached only to the prior immutable revision.
- Rejected content may be revised into a new revision; a rejected revision itself cannot be approved by merely changing its state.
- Source changes must invalidate the proposal's current review eligibility or mark it stale/superseded.
- Published records are immutable. A correction creates a new proposal revision and a new publication revision.
- Duplicate requests must be idempotent or return an explicit duplicate/conflict result; they must not silently overwrite another proposal.
- A reviewer decision against an old revision must fail with a stale-revision/conflict result.
- No UI-level state check may replace the authoritative transition validation performed by the workflow service.

### 4.2 Approval invariant

Approval means only that an authorized reviewer approved a specific proposal revision under a specific source and validation context. It does not mean:

- the translation is universally correct;
- the proposal can be published without revalidation;
- the source text can no longer change;
- a different proposal revision is approved;
- the target catalog can be overwritten without a transaction;
- the runtime supports every feature the editor may have displayed.

Publication must re-check approval, source freshness, validation, authorization policy, and target catalog revision at the publication boundary.

## 5. Public API responsibilities

The header must expose a narrow, self-contained contract for workflow operations. Exact class and method names may evolve, but the following responsibilities must be represented explicitly.

### 5.1 Proposal operations

The workflow API must support:

- create a local draft;
- retrieve a proposal and a specific revision;
- list/filter proposals by locale, key, state, author, reviewer, age, and validation status;
- edit a draft using an expected revision token;
- submit a revision for review;
- withdraw a proposal where policy allows;
- supersede stale proposals;
- retrieve immutable history and decision records.

Every mutation must return a structured result that identifies the resulting revision or the precise failure. A boolean cannot distinguish not-found, invalid input, stale revision, permission denial, persistence failure, and invalid state transition.

### 5.2 Review operations

The API must support:

- approve an exact submitted revision;
- reject an exact submitted revision with an optional or policy-required reason;
- record reviewer comments without changing the proposal content;
- retrieve review history;
- verify whether a reviewer is authorized for the target project/locale/scope;
- detect self-approval or separation-of-duties violations when project policy requires them.

The workflow must require an expected revision or concurrency token for decisions. It must not approve by key and locale alone if multiple proposals or revisions can exist.

### 5.3 Validation operations

Validation must be a first-class operation and result, not a hidden side effect of approval.

A validation report must include:
- overall validity;
- structured diagnostics with stable codes;
- severity (error, warning, informational);
- translation key and locale;
- source and proposal revision;
- validation rule-set/version;
- runtime catalog schema/version targeted;
- relevant expected/actual values, with sensitive text redacted where policy requires;
- whether the diagnostic blocks submission, approval, or publication.

Validation must be deterministic for the same inputs and rule-set version. Warnings must not silently become errors or vice versa without a rule-set version change.

### 5.4 Publication eligibility

The workflow must expose a read-only eligibility evaluation and a final publication authorization step. Eligibility is not publication.

The result must state:
- whether publication is currently allowed;
- which proposal revisions are included;
- which revisions are stale or unapproved;
- which validation errors block publication;
- which warnings require explicit acknowledgement;
- expected source and target catalog revisions;
- the publication transaction token or immutable candidate identity.

Only the owning publication/persistence service may commit the catalog. The workflow must not write a runtime catalog by mutating a shared map or by exposing internal proposal storage.

## 6. Machine translation provider contract

Machine translation is an optional suggestion source. Provider output is untrusted input and always enters Draft or PendingReview; it must never enter Approved or Published directly.

The provider abstraction must define:

- explicit source and target locale;
- source text and stable request/correlation ID;
- cancellation;
- bounded execution and timeout semantics;
- structured success/error result;
- provider identity and model/version metadata;
- safe diagnostics;
- output encoding expectations;
- request limits and rate-limit information where supplied by the adapter.

Provider failures must distinguish at least:
- invalid request;
- unsupported locale pair;
- unavailable provider;
- timeout;
- cancellation;
- rate limit / quota exhaustion;
- authentication or authorization failure;
- transport failure;
- malformed or empty response;
- provider internal failure.

Provider retry policy and network transport belong to the host adapter. The workflow may coordinate retry requests but must not perform unbounded retries, block the Studio UI thread, or hide a provider failure behind an empty translation.

Provider callbacks must not capture references to a destroyed workflow. Completion after cancellation, withdrawal, or supersession must be safely ignored or recorded as a stale completion; it must never overwrite a newer proposal revision.

Provider metadata may be retained for provenance and audit, but secrets, access tokens, request headers, and credential-bearing URLs must never enter proposal records, catalogs, diagnostics, or logs.

## 7. Validation against LocalizationRuntime

Level 10 must validate the exact catalog contract consumed by Level 6. It must not create a parallel catalog schema that the runtime cannot load.

The currently inspected runtime accepts a JSON object containing:
- a string \`locale\`;
- optional \`direction\` with \`ltr\` or \`rtl\`;
- an \`entries\` object;
- string entries or plural-form objects;
- an \`other\` form for each plural entry.

The current runtime also provides locale fallback, named interpolation, a limited plural-category implementation, and text-direction reporting. Its README explicitly identifies additional CLDR plural rules as future work. The editor's validation contract must therefore be versioned and must not claim full CLDR or complete BCP 47 coverage unless the runtime is upgraded and verified accordingly.

Required validation areas:

1. Valid UTF-8 and safe Unicode handling.
2. Non-empty, valid translation keys.
3. Canonical supported source and target locales.
4. Source/target locale distinction.
5. Correct catalog root, locale, direction, and entry shapes.
6. Correct plural-form types and mandatory \`other\` form.
7. Interpolation placeholder compatibility between source and target.
8. Missing/extra placeholder diagnostics, with policy for locale-specific grammatical reordering.
9. Empty target values and whitespace-only values according to project policy.
10. Duplicate keys and conflicting proposals.
11. Source revision mismatch and stale target catalog revision.
12. Runtime-supported plural and direction features.
13. Catalog size, entry count, string length, and resource limits.
14. Serialization round-trip and runtime load compatibility.
15. Project-specific glossary, terminology, forbidden-term, and style rules when supplied by an explicit validator.

Validation must not assume that string equality is a translation-quality metric. Linguistic quality scoring, glossary checks, and human review are separate concerns.

## 8. Persistence, durability, and audit

In-memory storage alone is insufficient for a production review workflow if the product promises durable review state.

The workflow must depend on an explicit repository/persistence contract rather than owning arbitrary file paths or writing ad hoc JSON directly from the public header.

The persistence contract must provide:

- durable proposal revisions;
- immutable decision history;
- stable identifiers;
- optimistic concurrency / compare-and-swap;
- atomic transaction boundaries;
- explicit not-found, conflict, permission, corruption, and I/O failures;
- schema versioning and migration;
- recovery after interrupted writes;
- deterministic ordering for history and query results;
- bounded pagination for large projects;
- retention and deletion policy;
- project isolation and access control.

A proposal revision, decision record, and audit event that logically form one transition must be committed atomically. If persistence fails, the workflow must not report success or expose an in-memory state that disagrees with durable state.

Audit history must be append-only from the workflow's perspective. Corrections are new events; prior decisions are not silently rewritten. Administrative correction/deletion, if supported by project policy or legal requirements, must itself be explicitly authorized and audited.

The audit record must capture actor, action, timestamp, target identity/revision, prior and resulting state, reason, validation context, and outcome. Avoid recording full translation text in general logs; store content in the proposal repository and reference it by immutable revision/digest.

## 9. Concurrency and consistency

The public API must declare its threading contract. It must not leave callers guessing whether methods may race.

The design must choose and document one of these approaches:
- thread-safe service with internal synchronization and defined lock ordering; or
- explicitly single-thread-affine service with all cross-thread work marshalled by the host.

If thread-safe:
- concurrent operations on unrelated proposals must not corrupt each other;
- concurrent edits to one proposal must resolve through revision checks;
- only one conflicting reviewer decision may win for a given pending revision;
- duplicate provider completions must be idempotent;
- list/query operations must return a consistent snapshot or document weaker semantics;
- shutdown/cancellation must not race with callbacks into destroyed state;
- no external provider, persistence, authorization, or observer callback should execute while an internal state lock is held.

If single-thread-affine:
- the owning executor/thread must be explicit;
- all asynchronous completions must be marshalled back to it;
- off-thread calls must fail predictably or be prohibited by contract;
- shutdown must drain or cancel outstanding operations safely.

The API must define reentrancy behavior. It must not expose references or iterators into mutable internal storage after a lock or transaction ends. Returned snapshots must have clear value/lifetime semantics.

## 10. Security, privacy, and trust boundaries

Treat imported content and machine-generated text as untrusted.

Required controls:

- authorization checks at the workflow boundary, not only in UI controls;
- project/locale/namespace isolation;
- no privilege escalation through caller-provided reviewer fields;
- no embedded credentials or secrets;
- bounded text, key, note, metadata, and batch sizes;
- safe UTF-8 validation and rejection of malformed input;
- safe serialization and deserialization limits;
- path handling delegated to the project persistence owner, with traversal and symlink/TOCTOU protections there;
- diagnostics and logs redact secrets and respect project privacy policy;
- provider responses cannot bypass validation or approval;
- stale async results cannot overwrite newer revisions;
- audit tampering must be detectable according to the persistence owner's integrity guarantees;
- deterministic behavior for duplicate, replayed, and malformed commands.

The workflow must not claim cryptographic tamper evidence unless the audit store actually implements and tests it.

## 11. Failure semantics and recovery

Every public operation must have explicit failure behavior. No operation may silently discard an error or return success-shaped defaults.

Required failure cases include:

- invalid or unsupported locale;
- empty/invalid key or malformed UTF-8;
- missing proposal or revision;
- invalid state transition;
- stale expected revision;
- unauthorized actor;
- self-review/separation-of-duties rejection;
- source text changed during review;
- target catalog changed during validation/publication;
- provider timeout, cancellation, rate limit, malformed output, or late completion;
- persistence transaction failure;
- disk full, permission denied, or unavailable storage;
- corrupt persisted record or unsupported schema version;
- duplicate request / idempotency conflict;
- shutdown while an operation is pending.

Recovery rules:

1. A failed transition must leave durable state unchanged.
2. A failed persistence commit must not be reported as a successful review decision.
3. Restart must reconstruct the last committed proposal revisions and audit history.
4. Interrupted writes must recover to the previous valid state or a clearly reported recoverable state.
5. Pending provider work must be marked cancelled/unknown or reconciled using durable request identity; it must not be fabricated as successful.
6. A stale approval must never be revived automatically.
7. A publication failure must preserve the previous valid catalog.
8. Recovery actions must themselves be observable and audited where they change workflow state.

## 12. Time, ordering, and determinism

Time must be supplied through an injectable clock or an authoritative persistence service. Tests must not depend on wall-clock sleeps.

The workflow must distinguish:
- event/decision timestamp;
- provider request start and completion;
- source revision time;
- publication commit time.

Ordering must use durable sequence/revision identifiers, not timestamp ordering alone. Clock skew must not reorder or erase decisions. Timestamps should be stored in a documented UTC representation.

Stable query ordering must be explicit (for example, creation sequence then stable proposal ID). Pagination must use stable cursors or snapshots so that concurrent updates do not silently duplicate or skip entries.

## 13. API and ABI design requirements

The public header must be self-contained and compile when included as the first project header.

Requirements:

- include every standard or project header required by declarations;
- use forward declarations only where lifetime and completeness rules are safe;
- avoid leaking UI toolkit, network, provider SDK, filesystem implementation, or persistence implementation details into public declarations without a clear need;
- use strong types for IDs, revisions, locale identifiers, actor identities, and error categories where they prevent invalid combinations;
- use structured result/error types for operations with multiple failure modes;
- document ownership, nullability, lifetime, cancellation, thread safety, and exception guarantees;
- use \`[[nodiscard]]\` on results whose omission can lose a failure or decision outcome;
- avoid exposing mutable internal containers;
- avoid returning borrowed references whose validity depends on internal mutation;
- define exception policy consistently with repository conventions;
- avoid hidden global state and implicit singleton registries;
- preserve source compatibility where promised and document deliberate API/ABI breaks;
- keep implementation details out of the public header if a compiled implementation is warranted.

The current module is built as an INTERFACE target and the current workflow is implemented inline in the public header. That is appropriate only while the complete behavior remains genuinely header-only. Durable repositories, asynchronous orchestration, audit transactions, and non-trivial implementation code should move into owned \`src/\` files and a compiled target when introduced; the CMake target type, installation rules, and export dependencies must then be updated deliberately.

## 14. Integration with Studio UI and application composition

The workflow is a domain service, not a UI state container.

The Studio UI may:
- render proposal and review snapshots;
- submit typed commands;
- display validation diagnostics and conflict information;
- request provider suggestions;
- cancel requests;
- refresh queues after committed events.

The UI must not:
- own the authoritative proposal map;
- set approval state directly;
- treat a successful button click as a committed decision;
- cache reviewer permissions as authoritative;
- publish catalog files itself;
- share mutable workflow state with unrelated editor workspaces.

All user-visible state changes must be based on confirmed workflow results or durable events. The host owns UI dispatch, progress presentation, and application shutdown ordering. Workflow shutdown must cancel or detach pending provider operations and prevent callbacks into destroyed UI/service objects.

## 15. Build, target, and package contract

The current module declares:

- \`GPlatformLocalizationEditor\` as an INTERFACE library;
- \`GPlatform::LocalizationEditor\` as its alias;
- C++20 as its public compile feature;
- the module \`include/\` directory as its build/install include root;
- a dependency on \`GPlatformLocalizationRuntime\` for build-tree use and \`GPlatform::LocalizationRuntime\` for installed use;
- the \`GPlatformRuntimeTargets\` export set.

These are the intended public target identities and must remain consistent with root build integration and package export policy.

Requirements:

1. The editor target must depend on the runtime target only in the editor-to-runtime direction.
2. Public header dependencies must be expressed as target usage requirements.
3. The installed export must resolve \`GPlatform::LocalizationRuntime\` before consumers use LocalizationEditor.
4. All public headers must be installed; private sources and tests must not be installed accidentally.
5. Installed target metadata must contain no source-tree or build-tree paths.
6. A clean downstream consumer must be able to include the workflow header and link the imported editor/runtime targets using only the install prefix and documented package dependencies.
7. Test executables must exist only when \`GPLATFORM_BUILD_TESTS\` is enabled.
8. Test-only dependencies must not leak through the production interface.
9. The root build must add the runtime owner before the editor consumer.
10. Any transition from INTERFACE to STATIC/OBJECT or another target type must update export/install rules and verify package consumption.

No CMake success is implied by this specification. Build, install, export, and consumer tests require actual execution.

## 16. Required test architecture

A test source file existing is not proof that it is registered, compiled, executed, or meaningful. Tests must link the real public target and exercise the production implementation.

### 16.1 Unit tests

- valid/invalid proposal construction;
- stable identity and locale canonicalization;
- source and target locale equality rejection;
- revision creation and immutability;
- every legal and illegal state transition;
- approval/rejection against exact revision;
- stale revision conflict;
- edit-after-approval invalidation;
- source-change supersession;
- duplicate and idempotent request behavior;
- reviewer authorization and role denial;
- self-approval policy;
- rejection reason and audit record;
- deterministic validation diagnostics;
- UTF-8 and malformed Unicode;
- placeholder compatibility;
- plural \`other\` enforcement;
- provider error mapping and output validation;
- secret redaction;
- publication eligibility and stale candidate rejection.

### 16.2 Integration tests

- workflow with the actual persistence adapter;
- proposal and audit recovery after service reconstruction;
- validator against the actual LocalizationRuntime schema;
- serialize candidate catalog, load it through LocalizationRuntime, and verify equivalent locale/entry behavior;
- approved revision to publication transaction;
- runtime loads the new catalog only after a successful commit;
- failed publication preserves the previous catalog;
- host-supplied authorization adapter;
- injected fake provider without a concrete provider dependency in the core;
- root CMake target graph and package export consumer.

### 16.3 Concurrency tests

- two reviewers deciding on the same pending revision;
- edit racing with approval;
- source update racing with review submission;
- two publication attempts for the same catalog revision;
- provider completion racing with cancellation;
- duplicate provider completion and retry;
- unrelated proposal updates under contention;
- shutdown racing with outstanding callbacks;
- reentrant observer behavior;
- race-detector run when supported by the environment.

### 16.4 Failure-recovery tests

- process interruption during proposal transaction;
- interrupted audit append;
- storage full / permission failure;
- corrupt or truncated persisted record;
- unsupported persistence schema version;
- failed migration with rollback;
- failed temporary file creation/rename/atomic replacement;
- lost provider response and late completion;
- restart with pending provider request;
- stale approval after source change;
- publication interrupted before and after candidate verification;
- recovery leaves the last valid published catalog intact.

### 16.5 Security and privacy tests

- unauthorized approve/reject/withdraw/publish attempts;
- forged reviewer identity;
- project/locale isolation;
- malformed and oversized strings/notes/catalogs;
- path traversal passed to persistence boundary;
- provider response containing hostile markup/control characters;
- secret/token redaction;
- audit immutability/integrity behavior promised by the selected store;
- no provider credentials in catalog, binary, logs, or test output.

### 16.6 Stress and performance tests

- large proposal queues and bounded pagination;
- high-volume filtering by locale/state/key;
- many concurrent proposals across locales;
- audit growth and retention behavior;
- provider request bursts under rate limits;
- memory growth during repeated refresh and service restart;
- latency measurements for proposal lookup, review transition, and validation.

Stress tests must be opt-in under repository policy and report reproducible workload, machine, compiler, build configuration, duration, and measured results. Do not invent thresholds without product requirements and measured baselines.

## 17. Required test organization and CTest evidence

Tests belong beside the owning LocalizationEditor system. Cross-level runtime compatibility tests must be explicitly labelled integration tests and link both owner targets.

At minimum, the build must provide distinct coverage for:
- unit workflow contracts;
- persistence and runtime integration;
- concurrency;
- failure recovery;
- security;
- stress/benchmark (opt-in);
- install/export/downstream package consumption.

The current \`LocalizationReviewWorkflowTests.cpp\` is a single executable with a small assertion-based happy-path test. It checks machine suggestion, pending listing, approval, rejection, and one invalid proposal. It does not currently prove persistence, reviewer identity/authorization, revision conflict behavior, runtime publication, concurrency, recovery, security, or package consumption.

The current CMake registers \`GPlatform.LocalizationReview\` when \`GPLATFORM_BUILD_TESTS\` is enabled. Keep test registration stable and unique. Add separate suites as real implementations and adapters are introduced; do not create empty test files or pretend a named suite has run.

## 18. Acceptance criteria

The public contract is ready for production use only when all applicable gates pass:

### API correctness
- [ ] Stable identity and immutable revisions are defined.
- [ ] Locale normalization/validation is consistent with shared and runtime contracts.
- [ ] All state transitions are explicit and tested.
- [ ] Approval is bound to exact proposal and source revisions.
- [ ] Structured results expose all meaningful failure categories.
- [ ] Threading, lifetime, cancellation, and exception guarantees are documented.

### Human review and audit
- [ ] Reviewer identity comes from the host authorization contract.
- [ ] Authorization is checked at the service boundary.
- [ ] Self-approval and separation-of-duties policies are enforced when configured.
- [ ] Decisions are durable, immutable, and attributable.
- [ ] Stale revisions cannot be approved or published.

### Provider boundary
- [ ] Provider is injected and optional.
- [ ] Provider calls are cancellable and bounded.
- [ ] Machine output always requires human review.
- [ ] Provider failures and late completions are explicit.
- [ ] No credentials or sensitive diagnostics leak.

### Validation and publication
- [ ] Validation matches the actual runtime catalog schema.
- [ ] Placeholder, plural, locale, direction, encoding, and size rules are tested.
- [ ] Publication rechecks approval and source freshness.
- [ ] Publication is transactional and preserves the last valid catalog on failure.
- [ ] Runtime can load the produced catalog in an integration test.

### Durability and concurrency
- [ ] Restart restores committed proposals and audit history.
- [ ] Persistence failures do not report false success.
- [ ] Conflicting writes return explicit conflict results.
- [ ] Concurrency/shutdown behavior is tested or the API is explicitly thread-affine.

### Build and evidence
- [ ] Public target and dependency direction are correct.
- [ ] Install/export package is consumed by a clean external project.
- [ ] Tests are registered under the repository's test policy.
- [ ] Relevant test commands and results are recorded.
- [ ] Documentation distinguishes implemented, integrated, tested, verified, not run, blocked, and planned behavior.

A missing gate must be reported as incomplete or blocked. A planned API, test name, or documentation statement is not evidence of implementation.

## 19. Repository-specific observations at the inspected baseline

The following are source-inspection observations from \`main\` at baseline commit \`a334964fb90933baf947b86e606133876ab21b38\` (2026-12-23). They are included to make the specification traceable, not to define the desired ceiling.

| Inspected area | Observed source contract |
|---|---|
| Workflow header | In-memory \`std::map\`, three review states, proposal fields, synchronous provider call, key/locale-based approve/reject, filtered copies |
| Editor CMake | INTERFACE target, C++20, runtime dependency, header installation, one test executable gated by \`GPLATFORM_BUILD_TESTS\` |
| Editor tests | One assertion-based happy-path executable using a fake provider |
| Runtime header/source | JSON catalog loading, locale normalization, ltr/rtl, string/plural entries, fallback, interpolation, limited plural rules |
| Runtime tests | English/Arabic sample catalogs, fallback/interpolation/plural checks, invalid locale/direction cases |
| Root CMake | LocalizationRuntime is added before LocalizationEditor; root Runtime links LocalizationRuntime |

The current header does not itself establish durable storage, immutable revision history, reviewer authorization, structured errors, cancellation, asynchronous provider execution, publication, audit persistence, or a thread-safety guarantee. These are required design capabilities, not claims about the current implementation.

The repository contains many other systems and files. This document is based on the direct LocalizationEditor module, its Level 6 runtime dependency, and the relevant repository ownership/build/test contracts; it must not be read as a claim that every file in the repository has been individually inspected.

## 20. Implementation sequencing

A safe implementation sequence is:

1. Define canonical shared proposal/locale/revision/actor/result types and settle ownership of any shared localization contracts.
2. Introduce immutable proposal revisions and an explicit transition validator.
3. Add host authorization injection and exact-revision reviewer decisions.
4. Add deterministic validation against the current runtime catalog schema.
5. Add repository/persistence interface and atomic durable decision/audit transactions.
6. Add recovery, schema migration, idempotency, and optimistic concurrency.
7. Replace synchronous provider invocation with a cancellable, bounded asynchronous adapter contract.
8. Add publication eligibility and transactional publication integration with the project/content owner.
9. Add concurrency, failure-recovery, security, stress, and runtime integration suites.
10. Upgrade CMake target type only if compiled implementation is introduced; verify install/export and a clean downstream consumer.
11. Update the module README and test inventory to match only implemented and verified behavior.

Do not introduce decorative interfaces or named subsystems without connecting them to real execution paths and tests.

---

**Final rule:** LocalizationReviewWorkflow must be the authoritative Level 10 human-review state machine for localization proposals. It must make it impossible for a machine suggestion, stale approval, unauthorized decision, failed persistence operation, or partially committed publication to masquerade as an approved and safely published translation.
