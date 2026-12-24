# Diagnostic.hpp — Contract, Architecture, and Engineering Specification

> **Document type:** Normative design specification for the public diagnostic value model.
>
> **Target header:** `Subsystems/include/GPlatform/DependencyGraph/Diagnostic.hpp`
>
> **Namespace:** `GPlatform::DependencyGraph`
>
> **Layer:** Level 1 — Foundation / DependencyGraph
>
> **Status:** Target-state specification. This document describes the contract the header is expected to provide; it is not a claim that every capability described below is implemented today.

---

## 1. Purpose and architectural responsibility

`Diagnostic.hpp` must define the canonical, transportable explanation record used by DependencyGraph whenever the system needs to communicate a finding about graph data, dependency analysis, constraint evaluation, source provenance, validation, resolution, or an operation that cannot safely complete.

A diagnostic is a **structured fact about a finding**, not merely a formatted error string. It must let a caller, test, log sink, editor, command-line tool, automated build, or downstream service answer:

1. What was found?
2. Which stable rule or condition produced the finding?
3. How serious is it?
4. Which graph object or operation does it concern?
5. Which graph revision/snapshot and analysis context were examined?
6. What evidence supports the finding?
7. Which nodes, edges, constraints, sources, or other diagnostics are related?
8. What action, if any, is safe and justified to take next?

The header owns the **data contract and its value semantics only**. It must not own graph mutation, dependency resolution, graph traversal, persistence, logging, UI presentation, policy execution, or remediation execution. Producers discover findings; consumers decide how to present or act on them.

### 1.1 Single source of truth

All DependencyGraph subsystems must use this diagnostic model rather than inventing parallel ad-hoc structures for validation messages, cycle findings, provenance failures, resolver conflicts, or analysis warnings.

The existing `Error` result model may continue to represent the outcome of an operation. A diagnostic explains one finding; an error represents the operation-level failure/result. One failed operation can therefore carry multiple diagnostics, and a successful analysis can also return warnings or informational diagnostics without pretending that the operation failed.

### 1.2 Explicit non-goals

This header must not:

- Execute a recommended action or repair a graph automatically.
- Hold raw pointers/references to graph objects or producer-owned memory.
- Depend on a logger, UI framework, filesystem, network transport, or platform API.
- Treat a diagnostic message as a machine-readable protocol.
- Treat a stable identifier as proof of authenticity or as a cryptographic signature.
- Hide incomplete analysis behind a successful-looking partial result.
- Replace `Result<T>`, `Error`, `Explanation`, graph events, or audit records; it supplies a common finding record that those facilities may reference.

---

## 2. Design principles

The public contract must satisfy all of the following:

- **Determinism:** equal normalized finding inputs produce the same identity and canonical ordering.
- **Machine readability:** consumers branch on stable diagnostic codes and typed fields, never on message text.
- **Human explainability:** every finding has a concise message and may carry evidence and a remediation hint.
- **Provenance:** source information and evidence references remain traceable to the examined input.
- **Revision awareness:** a finding can be associated with the exact graph snapshot/revision and context from which it was derived.
- **Value ownership:** strings, collections, and nested values have clear value/lifetime semantics; no dangling references.
- **Boundedness:** producers and consumers can enforce size/count limits for untrusted or very large graphs.
- **Composability:** diagnostics can be collected, sorted, filtered, deduplicated, serialized, and correlated without changing their meaning.
- **Compatibility:** codes and serialized fields evolve under an explicit versioning policy.
- **Privacy:** messages, source paths, evidence, and context must not leak secrets or unrelated user/project data.
- **Layering:** this public header depends only on standard C++ and lower-level DependencyGraph value contracts.

---

## 3. Conceptual data contract

The public type should remain a lightweight, copyable/movable value object suitable for returning from analysis and validation APIs. The exact field representation may evolve, but the semantic contract below is mandatory.

| Concept | Required meaning and invariant |
|---|---|
| Diagnostic identity | Stable identifier for this occurrence under a documented identity policy; never an array index or memory address. |
| Diagnostic code | Stable, namespaced machine code identifying the rule/finding class. |
| Severity | Typed impact level with documented ordering/meaning. |
| Message | Human-readable summary; not a stable API key and not parsed by consumers. |
| Subject | Optional typed identity of the primary graph entity or operation affected. |
| Source | Provenance/location of the rule input or finding origin when known and valid. |
| Evidence | Stable references to facts, source records, graph objects, or proof steps that justify the finding. |
| Related objects | Explicit node, edge, constraint, source, or diagnostic references, separated by kind. |
| Context | The project/platform/configuration/runtime context or a stable context fingerprint used for the analysis. |
| Snapshot identity | Snapshot/revision identity examined by the producer, where available. |
| Recommendation | Optional safe next step, expressed as guidance and never as an executable command. |
| Extensions | Versioned, bounded metadata only where a genuine cross-producer need exists. |

Do not add fields merely because they are easy to add. Each public field needs a precise owner, stability promise, validation rule, and compatibility story.

### 3.1 Diagnostic identity versus diagnostic code

These are different concepts:

- `code` identifies a **kind of finding**, for example `dependency-graph.cycle.detected`.
- `id` identifies a **particular occurrence** of that finding under a defined identity scope.

Multiple occurrences may share one code. A single code may be emitted for different subjects, snapshots, or contexts.

The identity policy must explicitly state which inputs participate. At minimum, it must avoid accidentally conflating different subjects. If the same rule can produce materially distinct findings for one subject, the identity input must include a stable discriminator/evidence key. Conversely, volatile values such as localized message text, timestamps, memory addresses, iteration order, and transient retry counters must not participate.

### 3.2 Stable identifier generation

If a deterministic identifier is generated locally:

1. Define a versioned identity domain, such as `gplatform.dependency-graph.diagnostic/v1`.
2. Normalize and validate each identity component before hashing.
3. Encode components unambiguously (length-prefix or a canonical structured encoding); concatenating arbitrary strings with a delimiter is not sufficient unless escaping is formally specified.
4. Include the stable code, subject identity, and any explicitly documented discriminator/snapshot scope.
5. Use a documented deterministic algorithm and fixed-width output representation.
6. Keep the algorithm independent of process address space, locale, platform endianness, standard-library hash randomization, and build configuration.
7. Document collision assumptions and provide a collision-detection/handling policy at collection boundaries.
8. Treat the result as an identifier only. FNV-1a or another non-cryptographic hash must never be presented as a security guarantee, signature, or tamper-proof token.

Changing the identity algorithm or its input tuple is a compatibility change. It requires an identity-version transition and tests proving the intended migration behavior. A code change alone must not silently invalidate persisted references.

### 3.3 Severity semantics

The severity enum must have a closed, documented set of values and a safe policy for unknown serialized values.

Recommended semantics:

- **Info:** useful observation; no failure is implied.
- **Warning:** suspicious, degraded, incomplete, or potentially unsafe condition; processing may continue under documented policy.
- **Error:** a rule is violated or an operation cannot produce its requested valid result.
- **Critical:** a condition threatens integrity, trust, or safe continuation and normally requires stopping the affected operation or isolating the affected input.

Severity must not be inferred from the wording of a message. Producers must select it according to documented impact. Consumers must be able to compare or filter severities without relying on enum ordinal values as an undocumented priority contract.

A severity value must never be silently downgraded merely to make a report appear successful.

---

## 4. Codes and taxonomy

Diagnostic codes are public machine-facing identifiers. They must be:

- Namespaced to avoid collisions with other GPlatform systems.
- Stable across message wording and localization changes.
- Lowercase and consistently delimited.
- Documented with producer, condition, severity guidance, and relevant evidence.
- Never reused for a different semantic condition.
- Versioned only when the meaning changes incompatibly; additive new codes are preferred.

A practical taxonomy may include families such as:

| Family | Example code | Typical producer |
|---|---|---|
| Graph structure | `dependency-graph.node.invalid` | Graph validation |
| Relationship integrity | `dependency-graph.edge.dangling` | Graph validation |
| Cycle analysis | `dependency-graph.cycle.detected` | Cycle analyzer |
| Constraint evaluation | `dependency-graph.constraint.unsatisfied` | Constraint evaluator |
| Schema governance | `dependency-graph.schema.property-missing` | Schema registry |
| Provenance/trust | `dependency-graph.source.untrusted` | Ingestion/trust validation |
| Resolution | `dependency-graph.resolution.conflict` | Dependency resolver |
| Analysis limits | `dependency-graph.analysis.limit-exceeded` | Graph analyzer |
| Persistence | `dependency-graph.snapshot.corrupt` | Snapshot repository |

These are taxonomy examples, not a claim that the corresponding producers or codes currently exist. A central catalogue should prevent spelling drift and accidental semantic reuse. The catalogue may be implemented separately; `Diagnostic.hpp` should not become a giant registry of every producer's message text.

---

## 5. Subject, source, evidence, and relationships

### 5.1 Subject identity

The subject must identify the primary object or operation to which the finding applies. The model should distinguish subject kind (node, edge, constraint, source, snapshot, operation, or subsystem) from its identifier. Empty subject is valid only for genuinely global findings and must not be used to avoid identifying a known object.

A subject identifier is a reference, not ownership. Consumers must be prepared for the referenced object to be absent in a later graph revision.

### 5.2 Source provenance

When a finding originates from a file, manifest, imported record, adapter, or external source, preserve a validated `SourceReference` or equivalent stable source identity. Source details must be omitted or redacted when unavailable, revoked, invalid, or sensitive; the diagnostic must not fabricate provenance.

Source location fields, if supported, should have explicit coordinate conventions (for example, byte offset versus line/column), character encoding assumptions, and bounds. Paths must not be assumed to be globally portable or safe to expose.

### 5.3 Evidence references

Evidence is the chain of facts that makes the finding independently inspectable. Evidence references should point to stable graph/source identifiers rather than copying entire graph objects into the diagnostic.

Rules:

- Preserve the relationship between evidence and the claim it supports.
- Keep evidence order deterministic when order has meaning; otherwise canonicalize it.
- Do not use an untyped bag of strings when consumers need to distinguish node IDs, edge IDs, constraint IDs, source IDs, and diagnostic IDs.
- Validate references against the snapshot when the producer has access to it.
- Allow explicit indication that evidence is unavailable or analysis was incomplete.
- Bound the number and size of evidence references.
- Do not silently truncate evidence and then present the finding as complete.

### 5.4 Related entities

Related node, edge, constraint, source, and diagnostic references are navigational relationships, not proof by themselves. Their semantics must be documented separately from evidence. Duplicate references should be removed or explicitly preserved only when multiplicity has meaning.

---

## 6. Snapshot and context correlation

DependencyGraph decisions depend on more than graph topology. Context can include project, platform, architecture, build configuration, runtime environment, features, capabilities, and relevant properties.

A diagnostic produced from a graph analysis should identify, where available:

- Snapshot identity and graph revision.
- Context identity or canonical context fingerprint.
- Analysis operation/rule version.
- Whether the result is complete, partial, cancelled, timed out, or resource-limited.

This correlation is essential for incremental analysis, cache invalidation, audit trails, reproducibility, and UI navigation. A finding from revision N must not be presented as if it were freshly verified against revision N+1.

Do not duplicate the entire `Context` or `Snapshot` in each diagnostic. Store stable correlation identifiers and let the owning repository resolve them. If a context fingerprint is used, it must be computed from canonical, versioned input.

---

## 7. Message and recommendation contract

### 7.1 Message

The message is for humans. It should state the observed condition and the affected subject in concise language. It must not be the only carrier of information needed by a program.

Messages must not include:

- Secrets, access tokens, private keys, credentials, or unredacted sensitive properties.
- Unbounded raw input from untrusted manifests.
- Platform-specific memory addresses.
- Claims stronger than the evidence supports.
- A remediation command that is automatically executed by a consumer.

Localization may be added by presentation layers using the stable code and structured arguments. The core diagnostic model should not require a UI localization framework.

### 7.2 Recommended action

A recommendation is optional. It must be actionable but non-executable guidance, and it must be grounded in the finding's evidence. Distinguish a suggested investigation from a safe automated repair. If no safe action is known, omit the recommendation rather than inventing one.

If future remediation metadata is introduced, it must be a separate typed contract with authorization, preview, confirmation, rollback, and audit semantics. A plain string in `Diagnostic` must never be treated as a command.

---

## 8. Collection, ordering, and deduplication

A diagnostic is a single finding. A report/collection is responsible for aggregating findings from one operation.

Collection behavior must be deterministic:

1. Producers emit diagnostics without depending on hash-map iteration order.
2. Aggregators sort using a documented stable key (for example severity rank, code, subject kind/id, and diagnostic id).
3. Deduplication uses the documented identity policy, not message equality.
4. If two producers report the same identity with conflicting payloads, surface a consistency error or deterministic merge policy; do not silently choose whichever arrived last.
5. Collection limits must be explicit. If the limit is reached, report that findings were omitted and mark the report incomplete.
6. Cancellation, timeout, and resource-limit conditions must be represented explicitly and must not be confused with “no diagnostics found.”

A report with zero diagnostics means no finding was emitted within the stated analysis scope. It is not proof that unexamined graph data is valid.

---

## 9. Error and Result integration

The diagnostic model complements the operation result:

- `Result<T>` communicates success or failure of an API operation.
- `Error` communicates the primary operation failure and compatibility-facing summary.
- `Diagnostic` communicates one structured finding.
- An operation may return one primary error plus multiple diagnostics.
- A successful analysis may return warnings/info diagnostics.
- A cancelled or resource-limited analysis must not expose a partial result as complete.

The primary error code and diagnostic code should be related through documented mapping, not by parsing the error message. Preserve the original failure cause when adding higher-level context.

The fallback diagnostic synthesized from an `Error` must use the same identity/code policy as diagnostics emitted directly by validators and analyzers. This avoids two different identities for the same finding.

---

## 10. Producer responsibilities

Every producer must populate only facts it can establish.

| Producer | Diagnostic responsibility |
|---|---|
| Graph construction/transaction validation | Invalid IDs, malformed metadata, dangling endpoints, invalid provenance, invalid graph state. |
| Graph schema registry | Missing required properties, forbidden properties, unsupported schema versions, schema mismatch. |
| Constraint evaluator | Failed constraints, inactive constraints when relevant, missing targets, version/context mismatch. |
| Cycle analyzer | Cycle classification and deterministic node/edge evidence forming the cycle. |
| Dependency resolver | Unsatisfied requirements, provider ambiguity, conflicts, incompatible versions, unsatisfied capabilities. |
| Graph analyzer | Missing endpoints, path/impact findings, analysis limit, cancellation, timeout, incomplete traversal. |
| Ingestion/adapters | Invalid or untrusted source data, rejected mappings, unresolved references, provenance failures. |
| Snapshot repository | Serialization/version failures, corrupt or incompatible snapshots, persistence/recovery failures. |
| Incremental analyzer | Invalidated cache, stale baseline, fallback to full analysis, mismatch against full recomputation. |

Producers must not create fake evidence to fill optional fields. A missing optional field is preferable to an invented value.

---

## 11. Consumer responsibilities

Consumers must:

- Branch on code, severity, typed subject, and completeness—not message text.
- Treat all strings and source paths as untrusted display data.
- Escape text for the target output format.
- Redact private paths and sensitive values according to platform policy.
- Resolve referenced graph entities against the diagnostic's snapshot/revision, not an unrelated current snapshot.
- Avoid assuming that a recommendation is safe to execute.
- Preserve diagnostic identity when forwarding or storing a finding.
- Record provenance and correlation identifiers when exporting.
- Handle unknown future codes/severity values safely.

A UI may group, filter, navigate, and localize diagnostics, but it must not change their semantic content. Logging and telemetry adapters should avoid emitting duplicate, high-cardinality, or sensitive fields without policy.

---

## 12. Validation and defensive limits

Before a diagnostic enters a public result, validate its structure. At minimum:

- Code and identity conform to their grammar and length limits.
- Severity is a declared value.
- Subject kind and ID are either both valid or explicitly absent for a global finding.
- All reference collections contain valid, bounded identifiers.
- Source provenance is valid or explicitly unavailable.
- Message and recommendation lengths are bounded and valid text.
- Context/snapshot identifiers follow their own contracts.
- Extension metadata, if any, has a schema/version and bounded size.
- No field contains raw secret material or an unbounded payload.

Limits should be centralized constants or policy values rather than inconsistent magic numbers in individual producers. Reject invalid diagnostic records or mark them as invalid through a separate error path; do not silently normalize away information that changes meaning.

Because graph inputs may be imported, diagnostics must be robust against very large strings, excessive reference counts, malformed encodings, and repeated findings designed to exhaust memory.

---

## 13. Thread safety and lifetime

The diagnostic value object should be safe to transfer between threads when ownership is transferred or copied. It should not itself provide mutable shared global state.

- No static mutable registry or global counter may be required for identity generation.
- No borrowed references to temporary strings or graph objects.
- No callback execution during construction, validation, formatting, or aggregation.
- Concurrent producers must be able to create independent diagnostics without data races.
- Aggregators own synchronization for shared collections.
- Stable IDs must not depend on scheduling order.

If a builder is introduced, it should be a local construction helper with explicit finalization/validation; the final public value should not expose partially initialized states.

---

## 14. Serialization and persistence

If diagnostics are persisted or transported, define a versioned schema independent of C++ object layout. Do not serialize raw struct memory, enum ordinals without a mapping, or compiler-specific representations.

The serialized contract must include:

- Schema version.
- Stable identity and code.
- Severity represented by a stable textual/numeric mapping.
- Subject and correlation references.
- Source/evidence/related references.
- Message and optional recommendation.
- Explicit completeness/provenance information where relevant.

Deserialization must validate all fields, enforce limits, handle unknown additive fields, and reject unsupported incompatible schema versions with a structured failure. Persisted identifiers must remain interpretable after application restart and across supported platforms.

The core header need not implement serialization; it must provide a model that can be serialized without ambiguity.

---

## 15. Public API and header hygiene

The header is public and should remain self-contained:

- Include every standard or project header required by the declarations it exposes.
- Do not rely on transitive includes from `Graph.hpp` or unrelated headers.
- Avoid including the entire graph engine if only `SourceReference.hpp` and standard types are required.
- Keep declarations in `GPlatform::DependencyGraph`.
- Avoid platform-specific types and macros in the public data contract.
- Preserve predictable copy/move behavior.
- Mark operations `noexcept` only when their implementation genuinely guarantees it.
- Keep inline definitions small and deterministic; nontrivial algorithms may belong in a source file if that is compatible with the library's packaging model.
- Do not introduce a dependency from this header back to resolver, analyzer, UI, logging, or subsystem lifecycle layers.

An include-isolation test must compile a translation unit that includes only `GPlatform/DependencyGraph/Diagnostic.hpp`. A consumer test must compile against the installed package without access to the repository source tree.

---

## 16. Required test strategy

Tests must verify behavior, not merely that the header compiles.

### 16.1 Unit tests

- Default construction has documented severity and empty/optional-field semantics.
- Valid codes and identities are accepted; malformed and overlong values are rejected by the appropriate validation boundary.
- Stable identity is deterministic across repeated calls and process runs.
- Identity changes when a documented identity component changes.
- Identity does not change when message wording, locale, timestamp, vector insertion order, or memory address changes (where those values are not part of the identity tuple).
- Delimiter/encoding boundary cases do not alias due to ambiguous concatenation.
- Severity values have documented semantics and unknown serialized values are handled safely.
- Related/evidence references are validated and canonicalized as specified.
- Copy/move preserves value semantics.
- Empty/global subject behavior is explicit.

### 16.2 Integration tests

- Graph validation returns structured diagnostics for multiple independent violations.
- Schema validation attaches the correct subject, code, severity, and evidence.
- Constraint failures identify the failing constraint and relevant node/edge.
- Cycle diagnostics include a reproducible ordered cycle path of node and edge IDs.
- Resolver conflicts identify competing requirements/providers without losing the primary operation error.
- Diagnostics from the same snapshot carry consistent snapshot/context correlation.
- A successful analysis can carry warnings without becoming a failed `Result`.
- A failed operation can carry multiple diagnostics without collapsing them into one message.
- Explanation/report consumers can resolve references against the correct snapshot.

### 16.3 Determinism and property tests

Generate equivalent graphs with different insertion orders and assert identical normalized diagnostic sets and stable IDs. Generate adversarial IDs, delimiter characters (if permitted by the identifier grammar), large values, duplicate references, and repeated findings. Verify no order-dependent output, undefined behavior, or silent identity aliasing.

### 16.4 Concurrency and stress tests

Create diagnostics concurrently from independent producers; verify deterministic identities, no races, bounded memory, and stable aggregation. Stress high finding counts and large evidence sets. Confirm configured limits produce an explicit incomplete/resource-limit result.

### 16.5 Security and privacy tests

Verify that secrets and sensitive source metadata are redacted before public output, untrusted text is safely escaped by consumers, oversized inputs are bounded, unknown codes are handled safely, and no diagnostic field is interpreted as executable content.

### 16.6 Packaging tests

Compile an isolated consumer using the installed DependencyGraph package and include only `GPlatform/DependencyGraph/Diagnostic.hpp`. Verify no source-tree include path or undeclared transitive dependency is required.

---

## 17. Acceptance criteria

The header and its ecosystem are ready only when all applicable criteria are demonstrated:

- [ ] There is one canonical diagnostic value contract for DependencyGraph.
- [ ] Codes have a stable namespace and documented semantic meanings.
- [ ] Identity generation is deterministic, unambiguous, versioned, and explicitly non-cryptographic unless a separate cryptographic design is adopted.
- [ ] Identity and code are distinct and used consistently.
- [ ] Severity semantics are documented and enforced by producers.
- [ ] Subject, source, evidence, related references, snapshot, and context semantics are unambiguous.
- [ ] Findings can be aggregated and sorted deterministically.
- [ ] Incomplete analysis and collection truncation cannot masquerade as a clean result.
- [ ] Error/Result integration preserves the primary cause and supports multiple diagnostics.
- [ ] Diagnostics contain no executable remediation and no sensitive data.
- [ ] Public header is self-contained and layer-safe.
- [ ] Unit, integration, determinism, concurrency, stress, security, and package-consumer tests prove the contract.
- [ ] Documentation and implementation agree; unsupported capabilities are not claimed.

---

## 18. Current source-tree observation (not the target contract)

The inspected `main` version contains a compact `Diagnostic` struct with `id`, `code`, severity, message, subject ID, `SourceReference`, evidence IDs, related node/edge/constraint IDs, context key, and a recommended-action string. It also contains an inline `StableId(code, subject)` helper using a 64-bit FNV-1a calculation over the concatenated `code + "|" + subject`.

That is useful as an initial value model, but it must not be mistaken for proof that the full contract above is implemented. In particular, the current identity input is narrow (code and subject only), the delimiter encoding is not a formally specified canonical encoding, the hash is not cryptographic, and the type itself does not enforce validation, snapshot correlation, bounded collections, structured completeness, or serialization compatibility. The surrounding graph model currently synthesizes a basic diagnostic from an operation-level error; producers must converge on a richer, consistent diagnostic contract without losing the original error.

This section records an observed baseline only. It is deliberately separate from the normative target-state requirements.

---

## 19. Dependencies and ownership boundaries

### Allowed dependencies

- C++ standard library value types.
- `SourceReference.hpp` and other small, lower-level value contracts required for source identity.
- Stable graph identity types, if they are introduced without pulling in graph mutation or service lifecycle.

### Forbidden dependencies

- UI/editor presentation classes.
- Logging/telemetry implementations.
- Filesystem or network services.
- Dependency resolver or graph analyzer implementation details.
- Subsystem lifecycle orchestration.
- Higher-level project, asset, scene, renderer, or runtime modules.

### Ownership

- **Diagnostic.hpp:** public finding value model and identity contract.
- **Graph/validation/analyzer/resolver/ingestion:** discovery and population of findings.
- **Explanation/report layer:** grouping and narrative chains built from diagnostics.
- **Snapshot repository/audit layer:** persistence and historical correlation.
- **UI/CLI/logging/telemetry adapters:** presentation, export, redaction, and navigation.

No downstream component may fork the diagnostic schema for convenience.

---

## 20. Engineering decision

Treat `Diagnostic.hpp` as a foundational public contract. Its quality is measured by whether every producer can describe a finding precisely and every consumer can interpret it safely and reproducibly—across graph revisions, platforms, process restarts, and future schema evolution.

Do not expand the struct with speculative fields without defining their semantics. Do not claim the system has complete diagnostics merely because the type contains vectors for evidence and related IDs. The complete capability exists only when producers populate those fields correctly, consumers preserve their meaning, and tests prove determinism, completeness, safety, and compatibility.
