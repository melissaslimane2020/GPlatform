# GraphIngestion.cpp — Production Architecture, Behavioral and Verification Specification

> **Document type:** normative target-state engineering specification for a source translation unit.  
> **Target source:** `Levels/Level_1_Foundation/DependencyGraph/Subsystems/src/GraphIngestion.cpp`  
> **Public contract:** `Subsystems/include/GPlatform/DependencyGraph/GraphIngestion.hpp`  
> **Core model:** `Graph.hpp`, `SourceReference.hpp`, and `SourceTrust.hpp`  
> **System:** Level 1 Foundation — DependencyGraph  
> **Status:** target-state specification. Requirements describe the behavior this component must guarantee; they are not a claim that every requirement is implemented or tested by the current source.

---

## 1. Mission

`GraphIngestion.cpp` is the controlled boundary through which externally owned dependency information enters the authoritative DependencyGraph model.

Its job is to transform a batch of domain facts into a validated, normalized, provenance-preserving graph update. It must establish which source produced each node and relationship, determine whether the caller is authorized to ingest that source, resolve external references without guessing, reconcile explicitly replaced source partitions, and publish one coherent graph snapshot or no graph change at all.

The component must make the following questions answerable for every ingestion attempt:

- Which source system and source record produced each accepted node and edge?
- Which source revision, fingerprint, capture time, and entity reference identify the ingested fact?
- Which principal requested the ingestion, and which permissions and trust policy authorized it?
- Which input values were normalized, rejected, or found to collide after normalization?
- Which external references resolved uniquely, remained unresolved, or matched multiple graph nodes?
- Which source partitions were replaced, and which prior facts became inactive or were removed?
- Which graph revision was committed, and what exact report describes the outcome?
- If any fatal validation, authorization, storage, or concurrency failure occurred, can the caller prove that no partial graph update became visible?

Ingestion is not dependency solving. It does not choose packages, install plugins, load scenes, allocate resources, execute build steps, or make a higher-level subsystem operational. It records and reconciles dependency facts supplied by their owning systems.

## 2. Architectural ownership and boundaries

### 2.1 Responsibilities owned here

The implementation owns:

1. Input-batch structural validation and bounded normalization.
2. Canonicalization of source identities, graph identifiers, references, and context values.
3. Validation of node and edge provenance before mutation.
4. Principal and source-trust authorization at the ingestion boundary.
5. Resolution of direct graph-node references and external source-record references.
6. Explicit reporting of unresolved, ambiguous, and invalid references.
7. Deterministic reconciliation of source-scoped replacement requests.
8. Staging of all accepted changes in one `SnapshotStore` transaction.
9. Commit-or-abort behavior and construction of a report tied to the committed snapshot.
10. Safe diagnostics and ingestion metrics that do not expose secrets or unauthorized source data.

### 2.2 Responsibilities owned elsewhere

| Component | Ownership |
|---|---|
| Domain systems and adapters | Truth of their domain records, source revisions, and domain-specific extraction |
| `SourceReference` | Canonical source identity, revision, fingerprint, capture time, entity URI, trust and status |
| `GraphPrincipal` / authorization authority | Authenticated principal identity and permission decisions |
| `SourceTrustPolicy` | Minimum source trust and source-specific read/ingest/modify/approve/export policy |
| `GraphIngestion` | Translation, normalization, reference resolution, reconciliation, and transaction orchestration |
| `SnapshotStore` / transaction | Graph invariants, revision conflict detection, snapshot identity, and atomic publication |
| `GraphEvents` | Notification of a committed graph transition |
| `GraphAudit` | Attributable record of the accepted transition and its authorization evidence |
| `SnapshotRepository` | Persistence, loading, listing, and retention of graph snapshots |
| `IncrementalAnalyzer` | Recalculation of derived analysis after a graph revision changes |
| Domain adapters | Mapping from Scene, Resource, Renderer, Platform, Plugin, Audio, and other domain contracts into ingestion batches |

The ingestion layer must not become a second graph store, a domain registry, an authorization authority, or an execution engine.

### 2.3 Dependency direction

This source belongs to Level 1 Foundation. It may depend on DependencyGraph public contracts and the C++ standard library. It must not depend on higher-level systems such as Editor, Player, Runtime, Renderer, Audio, Cooker, Scene UI, or project-specific application composition.

Domain adapters may depend on their owning systems and translate their data into this API. The direction must not be reversed: DependencyGraph must not include domain-private headers to discover what a scene, asset, renderer, or plugin means.

---

## 3. Public contract

The public API is declared in `GraphIngestion.hpp`. Its semantic contract must remain explicit even if implementation details are refactored.

### 3.1 `ExternalReference`

An external reference identifies a record in a source system:

- `system`: stable, canonical source-system identifier.
- `record_id`: stable identifier within that source system.

The pair is the lookup identity. It must be compared as a structured, length-delimited pair, never as an ambiguous delimiter-concatenated string.

An external reference is valid only when both fields are present and pass the canonical identifier rules. A partially populated reference is invalid; it must not silently fall back to a different resolution strategy.

### 3.2 `IngestionEdge`

An ingestion edge carries:

- the edge's own graph identity and metadata;
- either direct graph node IDs or external references for its source and destination;
- the edge's source provenance and constraints.

A direct graph ID and an external reference are alternative endpoint descriptions. The contract must define precedence and reject contradictory simultaneous representations rather than silently choosing whichever happens to be checked first.

If both forms are supplied, they must resolve to the same unique node or the item must be rejected with a diagnostic identifying the conflict. A direct ID must never be treated as valid merely because a node with that ID existed in a stale pre-transaction snapshot.

### 3.3 `IngestionBatch`

A batch contains node records, edge records, an optional graph context, and explicit source-replacement declarations.

The batch is one logical ingestion unit. It must have configured upper bounds for:
- number of nodes and edges;
- total input bytes and individual string lengths;
- constraints and properties per graph element;
- features, capabilities, and context properties;
- number of source systems and replacement partitions;
- number of unresolved/ambiguous diagnostics retained in memory.

Exceeding a limit must fail predictably before unbounded allocation or partial publication.

An absent context means “do not change the current context.” A present context means “replace the context with this normalized value.” An empty context is therefore not interchangeable with an absent context.

### 3.4 `IngestionReport`

A successful report must identify the exact committed snapshot and provide deterministic counts and item-level outcomes. At minimum it must preserve:

- committed snapshot pointer/ID/revision;
- accepted node and edge counts;
- unresolved, ambiguous, and invalid reference counts;
- per-edge issue identity, state, source-system/record identity, safe message, and candidate IDs;
- replacement/reconciliation summary;
- warnings and skipped records, if the contract permits non-fatal skips;
- correlation ID and ingestion-batch identity, when those are part of the platform contract.

Counts must agree with the detailed issue collection. The report must not claim that a rejected record was accepted, and must not present a failed commit as a successful snapshot.

A fatal batch failure returns an error, not a success report containing a partially committed subset. If partial acceptance is ever required, it must be introduced as a separately named and explicitly configured contract; it must not emerge accidentally from control flow.

---

## 4. End-to-end ingestion pipeline

The implementation should follow a fixed, auditable sequence.

### Phase A — Establish request identity and limits

1. Validate the batch envelope and its configured limits.
2. Establish a stable batch/correlation identity where supplied by the caller.
3. Capture the target store revision used as the transaction base.
4. Validate the principal through the platform authorization boundary.
5. Freeze or copy the applicable trust policy for the duration of the operation so that one batch is not evaluated against a changing policy halfway through.

The default convenience overload may use a documented local-system principal for trusted in-process bootstrap only. It must not be used by externally reachable services, plugins, project files, network inputs, or untrusted adapters. Production-facing boundaries must pass an explicit principal and policy.

### Phase B — Normalize into an isolated staging representation

Normalization must happen before any graph mutation.

- Trim only fields whose contract defines surrounding whitespace as insignificant.
- Do not lowercase, case-fold, Unicode-normalize, or rewrite identifiers unless the owning contract explicitly requires that transformation.
- Preserve case-sensitive identity where the source system defines it.
- Reject control characters, invalid encodings, overlong values, malformed tokens, and prohibited URI forms.
- Normalize node IDs, kinds, source references, edge IDs, endpoint references, constraint identifiers, constraint scopes, and context.
- Normalize feature and capability sets deterministically.
- Detect property-key collisions after normalization. If two original keys normalize to the same key with different values, reject the batch; do not silently let the last map entry win.
- Detect duplicate node IDs and edge IDs after normalization.
- Detect duplicate source-record identities that map to incompatible graph nodes.
- Preserve original input evidence in a bounded diagnostic representation when policy permits; never mutate caller-owned batch memory.

Normalization must be idempotent: normalizing an already canonical value must produce the same value.

### Phase C — Validate provenance and authorize

Every node and edge must have a valid, complete source identity. The source contract must be checked as a whole, not merely for a non-empty system name.

For each source, validate as applicable:

- source system and record identity;
- revision token;
- canonical fingerprint and algorithm prefix;
- capture timestamp and UTC representation;
- fetchable entity reference;
- trust enum and status enum;
- active/stale/revoked/invalidation semantics;
- any required source signature or attestation, if the deployment policy demands it.

Then evaluate the operation against the authenticated principal and the frozen `SourceTrustPolicy`.

Required separation of permissions:

- `Read` does not imply `Ingest`.
- `Ingest` does not imply `Modify`.
- `Modify` does not imply `Approve`.
- `Ingest` does not imply `Export`.

A caller-provided principal string is not proof of identity. The platform must construct the principal through its authenticated permission authority. The local-system convenience overload is not an authorization substitute for remote or user-controlled ingestion.

The policy must be applied to every incoming node and edge, and to any existing source-owned data whose state is changed by replacement. A batch must not use a trusted node to smuggle an untrusted edge, or vice versa.

### Phase D — Build a deterministic resolution index

Construct a source-record index from the graph state that is valid for the transaction's base revision, plus the incoming nodes staged in the same batch.

The logical lookup key is the exact pair:

`(source.system, source.record_id)`

The index must:
- include only eligible, active records under the replacement rules;
- exclude records explicitly superseded by the current replacement declaration;
- include incoming staged records before resolving edges, so node/edge order within a batch does not change results;
- preserve all candidate graph IDs until ambiguity is decided;
- sort candidate IDs before reporting them;
- reject incompatible duplicate identities or report them as ambiguous according to the documented identity policy;
- never select the “first” candidate as a substitute for unique resolution.

A source record mapping to more than one graph node is ambiguous unless the source contract explicitly supports one-to-many identity and the edge model represents that multiplicity. The current singular endpoint model must resolve to exactly one graph node.

### Phase E — Resolve endpoints

Resolution states have precise meanings:

| State | Meaning | Required behavior |
|---|---|---|
| `Resolved` | Exactly one eligible graph node matches | Bind the endpoint to that graph node ID |
| `Unresolved` | No eligible candidate exists | Record an issue; do not invent a node |
| `Ambiguous` | More than one eligible candidate exists | Record all bounded, sorted candidates; do not choose one |
| `Invalid` | The reference is malformed, contradictory, unauthorized, or violates the reference contract | Record or return the appropriate validation error |

A direct graph-node ID must resolve against the staged transaction view, not a stale independent view of the store. External source references must resolve against the deterministic index described above.

For an edge with two endpoints, both endpoints must resolve uniquely before the edge can be staged. If either endpoint fails, that edge is not added or updated. The issue must identify which endpoint failed and preserve the other endpoint's valid resolution where useful.

The default batch contract is atomic: unresolved or ambiguous edges may be omitted from the staged graph and reported as non-fatal issues only if the product explicitly defines that behavior. Invalid node identity, invalid provenance, trust denial, malformed batch data, graph invariant failure, or commit conflict is fatal to the entire batch. The distinction must be documented and tested; it must not depend on incidental loop order.

### Phase F — Reconcile replacement partitions

The replacement sets declare source-scoped reconciliation; they are not generic “delete everything” flags.

For each declared source system, the implementation must:
1. identify all existing records owned by that source at the transaction base;
2. determine which incoming source records are present in the replacement batch;
3. preserve records that are still present and update their graph representation;
4. mark records absent from the new authoritative source snapshot as inactive/tombstoned according to the graph retention contract;
5. reconcile outgoing and incoming edges owned by the replaced source;
6. prevent active edges from referring to inactive or deleted nodes unless the graph model explicitly permits historical references;
7. report counts and identities of added, updated, reactivated, inactivated, and removed records;
8. preserve provenance and audit evidence needed to explain the replacement.

Replacement must be scoped to the exact source-system identity. A replacement for source A must never inactivate source B's records, even if both happen to use the same record ID.

Node replacement and edge replacement are independent declarations. The implementation must document whether edge replacement is implied by node replacement (recommended: it is not). If an adapter requires both, it must request both explicitly.

Reactivation must be deliberate and safe. A previously inactive node that reappears from the authoritative source may be reactivated only after current provenance and trust validation succeeds. An inactive record must not be considered a valid resolution candidate merely because it remains physically stored.

### Phase G — Stage, validate, and commit once

All graph mutations must be staged through one transaction associated with the captured base revision.

The implementation must not:
- call a public store mutation separately for each record;
- publish intermediate snapshots;
- expose partially updated source partitions;
- dispatch graph callbacks while staging;
- commit once per edge or node;
- silently retry a conflicting transaction against a newer snapshot without re-normalizing and re-resolving references.

Before commit, the transaction must validate graph-wide invariants, including unique IDs, source validity, metadata bounds, edge endpoint integrity, constraints, context, and cycle rules applicable to the graph contract.

Commit must be compare-and-swap/optimistic-concurrency safe. If the store revision changed after the base snapshot was captured, the ingestion must fail with a revision conflict or restart from a fresh, fully captured base under a bounded explicit retry policy. It must never mix an index from one revision with a transaction based on another.

Only after successful commit may the report expose the new snapshot as accepted. Graph events and audit integration must observe the committed revision only. A failed commit must leave the previously published snapshot unchanged.

---

## 5. Identity, idempotency, and duplicate handling

Ingestion must distinguish at least four identities:

1. **Graph identity:** `node.id` or `edge.id`.
2. **Source-record identity:** `(source.system, source.record_id)`.
3. **Source revision identity:** source record identity plus revision/fingerprint.
4. **Batch identity:** the caller's stable identity for one ingestion attempt or source snapshot.

These identities are not interchangeable.

### 5.1 Repeated delivery

Re-delivering the same source revision with the same canonical content should be idempotent: it must not create duplicate graph elements or unnecessary semantic changes.

Reusing the same graph ID with different source ownership or incompatible source identity must be rejected or handled by an explicit ownership-transfer policy. It must never silently overwrite another source's node.

Reusing the same source-record identity with a different revision is an update only when the source ownership policy allows it and the revision ordering/authority rules are satisfied. A stale source revision must not overwrite newer accepted data.

### 5.2 Deterministic ordering

The result must not depend on:
- input vector order;
- hash/container iteration order;
- thread scheduling;
- locale;
- machine architecture;
- callback execution order.

Where order has no semantic meaning, canonicalize by stable identity. Where order is meaningful, preserve it and document the rule.

### 5.3 Stable diagnostics

The same invalid batch against the same base revision and policy should produce equivalent diagnostic codes, subjects, and candidate ordering. Human-readable text may evolve, but machine-readable codes and fields must remain stable and versioned.

---

## 6. Failure and error semantics

The implementation must classify failures so callers can decide whether to correct input, refresh source data, request permission, or retry.

| Failure class | Examples | Expected result |
|---|---|---|
| Input validation | Empty ID, malformed source identity, invalid context, normalization collision | Fatal error; no commit |
| Authorization | Missing `Ingest`, revoked source, trust below policy minimum | Fatal error; no commit |
| Duplicate identity | Duplicate graph ID, conflicting source-record mapping | Fatal error or explicit ambiguity issue according to contract |
| Reference resolution | Missing or multiple endpoint candidates | Per-edge issue if partial-edge rejection is explicitly allowed; otherwise fatal |
| Graph invariant | Dangling edge, invalid constraint, forbidden cycle | Fatal error; no commit |
| Concurrency | Base revision no longer current | Revision conflict; no partial commit |
| Resource limit | Oversized batch, excessive diagnostics, too many candidates | Resource-limit error; no commit |
| Storage/commit | Allocation failure, persistence/outbox failure where required, internal transaction failure | Fatal error; no partial publication |
| Internal defect | Unexpected exception or invariant violation | Convert at the API boundary to a safe internal error; preserve diagnostic correlation |

Do not catch and suppress all exceptions. Catch only where the API boundary can translate them safely, and ensure failure telemetry is recorded without leaking source secrets.

The public `Result` must always be in one valid state: success with a complete report, or failure with a meaningful error. No caller should need to infer success from counters or a nullable snapshot.

---

## 7. Security and trust requirements

Ingestion is a security boundary because it can alter the shared dependency model.

### 7.1 Authorization

- Obtain principal identity from the platform authority.
- Check required permissions before expensive work and revalidate any time-sensitive authorization at the commit boundary if the authority requires it.
- Apply least privilege per operation and per source.
- Do not let the default local-system overload leak into externally reachable entry points.
- Do not accept a policy supplied by untrusted input as the authority for its own authorization.

### 7.2 Source provenance

- Preserve complete source provenance on every accepted node and edge.
- Do not replace missing provenance with fabricated IDs, timestamps, fingerprints, or URIs.
- Do not upgrade `Unverified` to `Verified` or `Trusted` during normalization.
- A revoked or invalidated source must not be made valid by trimming or rewriting.
- Source revision freshness must be enforced by an explicit owner policy; lexical string comparison is not a valid universal version-ordering rule.

### 7.3 Input hardening

- Bound all collection sizes and strings before allocation-heavy transformations.
- Reject control characters and invalid tokens in identifiers.
- Validate URI schemes and authorities using the source-reference contract; never dereference a URI in this component.
- Avoid path traversal, command interpretation, dynamic library loading, or arbitrary network fetches.
- Do not log credentials, access tokens, private data, or unrestricted source payloads.
- Treat external candidate IDs and source labels as untrusted data when formatting diagnostics.

### 7.4 Information disclosure

A report may reveal that a source record exists or that multiple candidates exist. Candidate IDs and source record identifiers must be filtered according to the caller's read permissions and data classification. A caller who may ingest but may not read unrelated source data must not receive an unrestricted candidate list.

---

## 8. Concurrency and lifetime

The implementation must be safe when multiple adapters ingest concurrently into the same store.

Required rules:

- Each ingestion owns its transaction and staging state.
- No mutable static state may carry batch data across calls.
- No reference or iterator into a mutable store container may outlive the lock or immutable snapshot that protects it.
- The resolution index must be tied to one immutable base snapshot/revision.
- The transaction base and resolution index must be the same revision.
- Commit conflicts must be surfaced deterministically.
- Policy and principal objects must remain valid for the complete call.
- The function must not call external adapter callbacks while holding store or transaction locks.
- No event callback may run before commit or while internal mutation locks are held.
- Reentrant ingestion from a post-commit event callback must be safe according to the event bus contract.
- Concurrent replacement requests for the same source must serialize through revision conflict handling; last-writer-wins must not be implicit.

If parallel normalization or validation is introduced, results must be merged in deterministic order and all shared structures must have explicit ownership. Parallelism must not weaken atomicity, provenance checks, or deterministic resolution.

---

## 9. Performance and resource behavior

The expected complexity should be linear or near-linear in the size of the base graph plus batch, excluding graph-wide validation:

- Normalize incoming nodes and edges once.
- Build the source-record index once for the captured base snapshot.
- Add incoming nodes to the staged index before edge resolution.
- Resolve each endpoint with indexed lookup rather than scanning all nodes.
- Sort candidate IDs only for ambiguous results or at a defined canonicalization boundary.
- Avoid repeated copies of large graph records when a stable immutable reference is sufficient.
- Bound issue and candidate collection sizes.
- Reuse canonical keys only within the lifetime of the ingestion operation.

The implementation must publish benchmark methodology and representative data sizes. It must measure normalization, index construction, resolution, transaction staging, validation, and commit separately. Performance claims must include compiler, build mode, hardware, graph size, batch size, candidate multiplicity, and replacement ratio.

Do not optimize by weakening validation, skipping provenance, accepting the first ambiguous match, or mutating the live snapshot in place.

---

## 10. Observability and operational diagnostics

Expose structured, low-cardinality metrics such as:

- ingestion attempts, successes, and failures;
- accepted node and edge counts;
- unresolved, ambiguous, and invalid endpoint counts;
- rejected provenance and trust-policy decisions;
- duplicate graph/source identity counts;
- replacement records inactivated/reactivated/removed;
- transaction revision conflicts;
- batch bytes and collection sizes;
- time spent in normalization, authorization, indexing, resolution, validation, and commit;
- resource-limit rejections.

Every operation should carry a correlation/batch identity through diagnostics, audit, and post-commit events when the platform contract supports it.

Logs must be structured and privacy-aware. Do not use arbitrary source IDs as metric labels, because unbounded label cardinality can destabilize monitoring. Do not report “ingestion succeeded” until commit succeeds.

---

## 11. Integration contracts

### 11.1 Domain adapters

A domain adapter must extract facts from its owning subsystem and create a batch. It must not merely forward an arbitrary descriptor and claim that integration is complete.

Each adapter must provide:
- stable source-system identity;
- stable source-record identity;
- source revision and freshness semantics;
- canonical provenance and trust evidence;
- graph node and edge identity mapping;
- domain-to-graph relationship mapping;
- explicit source replacement behavior;
- a principal from the platform authorization authority;
- tests proving that actual domain data reaches DependencyGraph.

The adapter remains responsible for translating domain semantics. GraphIngestion remains domain-agnostic.

### 11.2 Events and audit

A successful commit may trigger graph events and audit recording only after the committed snapshot is visible. A failed ingestion must not emit a committed-change event.

If durable event delivery is required, the graph commit and outbox/event record must share a documented atomicity boundary. A simple post-commit callback is not a substitute for durable delivery. Event callback failure must not retroactively mark a committed graph transaction as uncommitted.

### 11.3 Snapshot persistence

GraphIngestion delegates persistence to the configured store/repository boundary. It must not serialize snapshots itself or introduce a second persistence format. If the deployment requires commit durability before success is returned, the store must expose that guarantee and the ingestion report must not claim durable success before it is satisfied.

---

## 12. Verification strategy

Tests must exercise behavior through the public API and inspect the resulting snapshot, report, diagnostics, and unchanged state after failure. Tests that merely instantiate types or assert that a file exists are insufficient.

### 12.1 Unit tests

Required cases:

1. Trim and canonicalization of every supported field.
2. Empty and whitespace-only identifiers.
3. Control characters, invalid tokens, and maximum-length boundaries.
4. Idempotent normalization.
5. Context feature/capability normalization.
6. Property-key collision after normalization with equal and unequal values.
7. Duplicate node IDs after normalization.
8. Duplicate edge IDs after normalization.
9. Incomplete node provenance and incomplete edge provenance.
10. Invalid fingerprint, capture time, URI, trust, and status.
11. Source policy minimum-trust enforcement.
12. Missing `Read` and missing `Ingest` permission.
13. Direct graph-ID endpoint resolution.
14. External source-record endpoint resolution.
15. Missing, ambiguous, malformed, and contradictory references.
16. Candidate ordering and deterministic diagnostics.
17. Incoming node resolution independent of node/edge input order.
18. Repeated ingestion of identical source revisions.
19. Source revision update and stale revision rejection.
20. Node and edge replacement independently and together.
21. Reactivation of a previously inactive source-owned node.
22. Isolation between two source systems that reuse the same record ID.
23. Fatal failure leaves snapshot ID and revision unchanged.
24. Report counters match detailed issues and committed snapshot.

### 12.2 Integration tests

- Ingest a realistic batch from each supported adapter contract.
- Verify that source-owned node and edge IDs remain stable across refreshes.
- Verify that a source replacement removes or inactivates only records owned by that source.
- Verify that no active edge points to an inactive/deleted node.
- Verify graph events identify the exact committed revision.
- Verify audit evidence identifies the principal, source, batch, and committed transition.
- Verify a persisted snapshot can be reloaded and retains provenance and reconciliation state.
- Verify installed-package consumers can include and link the public API.

### 12.3 Concurrency tests

- Two independent batches commit from the same base revision.
- Two concurrent batches replace the same source partition.
- A replacement races with an edge ingestion from another source.
- Concurrent ingestion does not mix index and transaction revisions.
- Conflict handling is bounded and leaves no partial mutation.
- Repeated concurrent delivery of the same source revision is idempotent under the documented policy.
- Stress the store with many source systems and high candidate multiplicity.

### 12.4 Failure-recovery tests

Inject failures at:
- batch validation;
- normalization allocation;
- provenance validation;
- trust-policy evaluation;
- source-index construction;
- endpoint resolution;
- transaction staging;
- graph-wide validation;
- commit revision check;
- persistence/outbox boundary, when configured.

For every fatal failure, assert that the visible snapshot remains exactly the previous snapshot and that no committed-change event is published. If persistence is part of the commit contract, restart and verify that recovery yields either the old complete snapshot or the new complete snapshot, never a partial one.

### 12.5 Security tests

- Untrusted principal cannot ingest.
- Principal with `Read` but without `Ingest` cannot ingest.
- Revoked or invalidated source cannot be ingested.
- Source below configured trust threshold is rejected.
- Unverified ingestion is allowed only when the policy explicitly allows it.
- One trusted record cannot authorize an untrusted record in the same batch.
- Diagnostics do not disclose candidates outside caller read scope.
- Oversized and malformed batches fail within bounded resource use.
- URI values are validated but never fetched or executed.

### 12.6 Property and metamorphic tests

- Permuting input order produces the same canonical graph and report semantics.
- Normalization is idempotent.
- Repeating an identical batch does not create duplicate graph identities.
- Replacing a source with the same authoritative contents is semantically idempotent.
- Replacing source A cannot alter source B.
- Every resolved endpoint refers to exactly one eligible node.
- Every reported ambiguous endpoint has at least two distinct sorted candidates.
- Every fatal result preserves the pre-call snapshot.
- Full rebuild and incremental refresh produce equivalent graph state where the contract says they should.

### 12.7 Fuzzing

Fuzz identifiers, UTF-8 boundaries, URIs, timestamps, fingerprints, property maps, constraint scopes, duplicate source identities, edge references, and collection sizes. The parser/normalizer must not crash, hang, overflow, or allocate without bounds.

---

## 13. Acceptance criteria

GraphIngestion is production-ready only when all of the following are demonstrated:

- [ ] Public API semantics are documented and stable.
- [ ] Every accepted node and edge has complete, valid provenance.
- [ ] Principal and source-trust checks are enforced at the ingestion boundary.
- [ ] Normalization is deterministic, bounded, and collision-aware.
- [ ] Resolution never guesses when zero or multiple candidates exist.
- [ ] The source index and transaction use the same immutable base revision.
- [ ] Source replacement is source-scoped and reconciles edges safely.
- [ ] Repeated delivery and source revision behavior are explicitly idempotent.
- [ ] One batch publishes one coherent snapshot or no change.
- [ ] Commit conflicts never result in mixed-revision resolution.
- [ ] Reports are internally consistent and tied to the committed snapshot.
- [ ] Events and audit records refer only to committed revisions.
- [ ] Unit, integration, concurrency, failure-recovery, security, property, and fuzz tests pass in the supported build environments.
- [ ] CMake builds, installs, and exports the implementation and public headers correctly.
- [ ] Benchmarks and resource limits are documented with reproducible methodology.
- [ ] No higher-level system dependency has leaked into the Foundation component.

A checklist item is complete only when its implementation and corresponding test evidence exist. Documentation, declarations, or test names alone do not prove behavior.

---

## 14. Current implementation boundary and known verification gap

The current source provides a useful initial ingestion path: it trims several identity and context fields, normalizes node/edge constraints, validates node and edge source identity, checks `SourceTrustPolicy::CanIngest`, stages changes through a `SnapshotStore` transaction, builds a source-record lookup, resolves direct and external edge endpoints, reports unresolved/ambiguous/invalid resolution states, and supports source-scoped node/edge replacement declarations.

The current public test file exercises duplicate node IDs, missing provenance, normalization, successful external-reference resolution, unresolved and ambiguous references, source replacement, and basic trust/permission denial.

Those facts are not evidence that every target-state requirement in this document is implemented. In particular, the current source and its focused test do not by themselves prove:
- same-revision consistency between the transaction and the separately obtained current snapshot;
- bounded input/resource behavior for adversarially large batches;
- complete collision and duplicate-source ownership policy;
- stale source revision rejection and idempotency across repeated deliveries;
- contradictory direct-ID plus external-reference handling;
- all replacement edge cases, including active-edge behavior around inactive nodes;
- durable commit/outbox semantics;
- concurrency, crash recovery, security-disclosure, fuzz, and performance guarantees.

These are engineering requirements to implement and verify, not claims of existing capability. The source must not be described as production-complete solely because the focused unit test passes.

---

## 15. Maintenance rules

- Keep the public API in `GraphIngestion.hpp`; do not expose private staging/index helpers unless another core component has a demonstrated need.
- Keep the implementation in this source file or in narrowly scoped internal files owned by DependencyGraph.
- Do not duplicate `SourceReference`, principal, trust-policy, snapshot, or transaction models.
- Do not add domain-specific node kinds or adapter dependencies to this translation unit.
- Any change to normalization, identity, replacement, resolution, report, or failure semantics must update this specification and its tests in the same commit.
- Any persisted ingestion metadata must be versioned and backward-compatible or migrated explicitly.
- Do not claim test/build success without an actual recorded run in the supported environment.
- Do not trigger GitHub Actions automatically after a repository push; workflow execution is reserved for an explicit manual run by the repository owner.

## 16. Source map

- Public ingestion API: `Subsystems/include/GPlatform/DependencyGraph/GraphIngestion.hpp`
- Graph model, transaction, snapshot, validation: `Subsystems/include/GPlatform/DependencyGraph/Graph.hpp`
- Provenance model: `Subsystems/include/GPlatform/DependencyGraph/SourceReference.hpp`
- Principal and trust policy: `Subsystems/include/GPlatform/DependencyGraph/SourceTrust.hpp`
- Focused tests: `Subsystems/tests/GraphIngestionTests.cpp`
- Core build target: `Subsystems/CMakeLists.txt`
- Snapshot persistence: `Subsystems/include/GPlatform/DependencyGraph/SnapshotRepository.hpp`
- Event contract: `Subsystems/include/GPlatform/DependencyGraph/GraphEvents.hpp`
- Audit contract: `Subsystems/include/GPlatform/DependencyGraph/GraphAudit.hpp`

This document specifies the target behavior of `GraphIngestion.cpp`. It does not replace the public API, source-trust policy, transaction contract, adapter specifications, or test evidence.
