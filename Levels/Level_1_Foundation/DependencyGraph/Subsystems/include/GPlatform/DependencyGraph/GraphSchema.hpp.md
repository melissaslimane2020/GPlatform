# GraphSchema.hpp — Canonical Schema Governance and Validation Contract

> **Document status:** Normative target specification  
> **Owning level:** Level 1 — Foundation  
> **Owning system:** DependencyGraph  
> **Public header:** `GPlatform/DependencyGraph/GraphSchema.hpp`  
> **Namespace:** `GPlatform::DependencyGraph`  
> **Language baseline:** C++20  
> **Scope:** Entity schemas, relationship schemas, schema evolution, graph-wide validation, and schema-governed publication  
>
> This document specifies the behavior, guarantees, and acceptance criteria that GraphSchema must provide when complete. It is a target contract, not a statement that every capability described here is already implemented.

## 1. Mission and responsibility

GraphSchema is the authoritative contract for describing and enforcing the structural and semantic shape of graph data. It answers whether a node, edge, property set, and graph snapshot conform to a declared schema version and to the graph's governing validation policy.

The schema layer must make graph data predictable for every consumer: ingestion adapters, graph transactions, dependency analysis, resolution, snapshot persistence, incremental analysis, audit, diagnostics, and authorized export.

GraphSchema must provide all of the following:

1. A versioned description of valid entity kinds and relationship types.
2. Explicit property contracts, including requiredness, type, cardinality, value constraints, and extension policy.
3. Validation of individual nodes and edges and validation of relationships between graph elements.
4. Validation of complete candidate snapshots, including cross-element invariants.
5. Stable, structured, actionable diagnostics.
6. Explicit schema compatibility and migration rules.
7. Deterministic behavior independent of insertion order, process state, or container implementation.
8. A safe integration point that prevents invalid schema-governed data from being published when strict validation is required.

The registry describes rules; it does not own graph data, resolve dependencies, ingest external records, grant trust, persist snapshots, or execute migration side effects.

## 2. Architectural ownership and boundaries

### 2.1 Ownership

GraphSchema belongs to `Levels/Level_1_Foundation/DependencyGraph/Subsystems`. Its public API belongs under:

```text
Subsystems/include/GPlatform/DependencyGraph/GraphSchema.hpp
```

The header must remain a Foundation-level, platform-neutral contract. It must not depend on Level 2–11 systems, UI frameworks, project editors, renderers, audio/video systems, platform SDKs, or application-specific registries.

### 2.2 Relationship to neighboring graph contracts

- **Graph.hpp / Snapshot:** supplies the canonical node, edge, context, and immutable snapshot model. GraphSchema validates those values; it must not create a competing graph model.
- **GraphNode.hpp / GraphEdge.hpp / GraphConstraint.hpp:** remain compatible public entry points. Schema validation must inspect the authoritative types and must not introduce shadow representations.
- **GraphTransaction / SnapshotStore:** owns mutation and atomic publication. It must invoke the configured schema-validation policy before publication when schema enforcement is enabled.
- **GraphIngestion:** normalizes and maps external records into graph values. It must use the same schema definitions and validation semantics as transaction publication; ingestion must not maintain a second, divergent schema engine.
- **ConstraintEvaluator:** evaluates graph constraints against graph context. GraphSchema validates the shape and declared contract of a constraint; it must not duplicate dependency or context evaluation.
- **SourceReference / SourceTrustPolicy:** establish provenance validity and authorization. Schema conformance must never elevate source trust or bypass principal permissions.
- **Diagnostic / Explanation:** provide the shared diagnostic vocabulary and explanation path. Schema diagnostics must integrate with these contracts rather than inventing an isolated reporting format.
- **GraphFingerprint:** must include schema identity/version and all schema-governed semantic data in its canonical input where the fingerprint contract requires it.
- **SnapshotRepository / persistence:** owns storage and migration execution. GraphSchema supplies schema identity and compatibility rules but does not perform file I/O.
- **DependencyResolver / analyzers:** consume validated snapshots and may report unsupported schema versions as explicit errors; they must not silently reinterpret unknown schema data.

### 2.3 Dependency direction

GraphSchema may depend on lower-level standard-library facilities and the graph domain's foundational value and diagnostic types. It must not introduce a reverse dependency from Level 1 to higher-level consumers.

The schema contract must be usable without constructing a UI, starting a runtime, opening a project, accessing the filesystem, or contacting a network service.

## 3. Core concepts and terminology

| Concept | Meaning |
|---|---|
| Schema family | Stable identity for a kind of entity or relationship contract. |
| Schema version | Version of the rules within one schema family. |
| Graph schema version | Version of the overall schema model/encoding contract. |
| Entity schema | Contract for nodes of one declared `kind`. |
| Relationship schema | Contract for edges of one declared relationship type. |
| Property descriptor | Typed rule for one property, including requiredness and constraints. |
| Extension policy | Rule governing unrecognized properties or extension namespaces. |
| Validation profile | Explicit policy selecting strictness and compatibility behavior. |
| Validation report | Deterministic collection of diagnostics and validation metadata. |
| Migration | Explicit transformation between declared schema versions. |
| Unknown schema | A kind/type/version for which no applicable schema contract is registered. |

These concepts must not be conflated. A node's `version` field, a schema's version, the graph schema version, and the snapshot revision represent different facts and must have distinct semantics.

## 4. Schema identity and version model

### 4.1 Stable schema identity

An entity schema is identified by a stable, canonical entity-kind identifier plus its schema family identity. A relationship schema is identified by a stable relationship identifier/wire value plus its schema family identity.

The identity must not depend on:
- display labels or localized strings;
- C++ type names, compiler ABI, or enum declaration order;
- memory addresses or registration order;
- filesystem paths or machine-specific locations;
- a mutable description string.

If the public graph model continues to use `EdgeType`, each supported enumerator must have a stable, explicitly documented wire identity. Adding or reordering a C++ enumerator must not silently change persisted or exchanged schema identity.

### 4.2 Version dimensions

The contract must distinguish:

1. **Graph schema model version:** compatibility of the GraphSchema contract itself.
2. **Entity schema version:** evolution of the rules for a particular entity kind.
3. **Relationship schema version:** evolution of the rules for a particular relationship family.
4. **Snapshot format version:** owned by the persistence contract.
5. **Graph revision:** monotonically increasing publication revision, not a schema version.

Versions must be positive and validated. Unsupported major versions must fail explicitly. Minor-version compatibility may be accepted only under a documented rule; it must never be inferred merely because two version numbers are close.

### 4.3 Version selection

Validation must select a schema version deterministically from explicit data and policy. It must not silently validate an older object against the newest schema if the semantics differ.

The caller must be able to specify whether validation means:
- exact-version conformance;
- compatibility with a declared supported range;
- validation after an explicit migration to a target version.

The selected schema identity and version must be included in the validation report.

## 5. Entity and relationship schema model

### 5.1 Entity schema

An entity schema describes all nodes of a declared kind. It must include:

- stable schema identity and kind;
- schema version;
- human-readable, non-authoritative description metadata;
- property descriptors;
- required and optional property rules;
- extension/unknown-property policy;
- entity-level invariants;
- deprecation and replacement metadata where applicable;
- compatibility metadata for supported versions.

The node's own identity, kind, label, version, source/provenance, properties, and constraints must be validated according to their owning contracts. GraphSchema must not redefine the canonical validation of provenance or graph identity.

### 5.2 Relationship schema

A relationship schema describes all edges of a declared relationship kind. It must include:

- stable relationship/schema identity and wire identity;
- schema version;
- allowed source and target entity kinds;
- directionality semantics;
- cardinality rules where the domain requires them;
- property descriptors;
- required and optional property rules;
- extension policy;
- relationship-specific invariants;
- compatibility and deprecation metadata.

An edge is not valid merely because its endpoints exist. Its relationship type must be declared or explicitly permitted by the selected validation profile, and its source/target kinds and relationship-specific constraints must conform.

### 5.3 Property descriptors

A property must not be described only by membership in a set of allowed names. A complete property descriptor must be able to express:

- canonical key and namespace;
- value type: string, boolean, signed/unsigned integer, finite floating-point, enumeration, structured value, or a deliberately supported opaque type;
- requiredness;
- nullability, if null is a representable value;
- cardinality and collection bounds where collections are supported;
- minimum/maximum numeric value;
- minimum/maximum string or collection length;
- allowed enumeration values;
- pattern or format constraints only where implemented by a safe, bounded validator;
- default semantics, if defaults are explicitly part of the schema;
- sensitivity/privacy classification;
- deprecation and replacement information;
- validation-specific diagnostic metadata.

The implementation must not pretend that a string-only property map provides native type safety. If the graph storage model remains string-valued, the schema layer must define a canonical parsing and validation contract for each declared property type, including overflow, locale independence, finite-number checks, and canonical serialization. Invalid conversions must produce diagnostics; they must not be coerced silently.

### 5.4 Required, optional, and unknown properties

The rules must be unambiguous:

- A required property must be present and valid.
- An optional property may be absent; if present, it must still satisfy its descriptor.
- A property explicitly declared nullable may carry the schema's defined null representation.
- An unknown property is accepted only if the selected extension policy allows it.
- An unknown property must never bypass namespace, size, encoding, or security limits.
- A required property must also be declared in the schema's property descriptor set.
- Contradictory descriptors must be rejected at schema-registration time.

Unknown entity kinds and relationship types must follow an explicit policy: reject, accept as opaque/unvalidated data with a prominent diagnostic, or quarantine for later interpretation. Strict validation must reject unknown schema identities. A permissive mode must never label unknown data as fully schema-valid.

## 6. Registry contract and lifecycle

### 6.1 Registration

Registration must validate the schema definition itself before making it visible. It must reject:

- empty, malformed, non-canonical, or oversized identities;
- zero or unsupported versions;
- invalid property keys or namespaces;
- duplicate descriptors;
- required properties missing from the descriptor set;
- impossible or contradictory bounds;
- invalid enumeration declarations;
- unsupported value types or validators;
- invalid relationship endpoint-kind references;
- duplicate schema identity/version pairs;
- ambiguous version ranges;
- cyclic or contradictory migration declarations;
- invalid extension or privacy policies.

Registration failure must leave the registry unchanged.

### 6.2 Duplicate and replacement behavior

Duplicate registration must not silently overwrite an existing schema. Replacement must be a separate, explicit operation with a defined expected-current-version or revision guard.

A registry must not allow a caller to mutate a schema after registration through a retained mutable reference.

### 6.3 Immutability and concurrency

The registry must publish immutable schema definitions or immutable registry snapshots. Concurrent readers must be safe and deterministic.

If runtime registration is supported, it must use an explicit synchronization and revision/publication model:
- validate a complete candidate registry before publication;
- publish atomically;
- preserve old registry snapshots for in-flight validators;
- expose the registry revision or fingerprint;
- define what happens when a graph transaction started under one registry revision commits after the registry changes.

A validator must operate against one consistent registry snapshot for the entire validation operation. It must not observe a mixture of schema versions.

Callbacks, user-supplied validators, and observers must not execute while internal registry locks are held. User-supplied validators must have documented reentrancy, cancellation, time, and resource limits.

### 6.4 Built-in and application schemas

Built-in graph schemas must be registered through one authoritative bootstrap path. Application/domain schemas may be added through an explicit extension mechanism that cannot replace protected built-in definitions without authorization.

The registry must not rely on static initialization order across translation units. Schema bootstrap must return an explicit success/failure result and be testable in isolation.

## 7. Validation contract

### 7.1 Validation levels

The public contract must support distinct, composable validation levels:

1. **Schema-definition validation:** validates the registry entry before registration.
2. **Entity validation:** validates one node against its selected entity schema.
3. **Relationship validation:** validates one edge against its selected relationship schema and endpoint kinds.
4. **Graph structural validation:** validates references, endpoint existence, cardinality, uniqueness, and cross-element invariants.
5. **Snapshot validation:** validates the complete immutable candidate snapshot under one schema registry snapshot and one validation profile.
6. **Boundary validation:** applies the same rules at ingestion, deserialization, import, and export boundaries as appropriate.

A caller must be able to validate a single object without fabricating a full snapshot, while complete graph invariants must remain the responsibility of snapshot-level validation.

### 7.2 Validation order

Validation must be deterministic and bounded. A recommended logical order is:

1. validate schema identity/version and validation profile;
2. validate graph-level limits before expensive traversal;
3. validate node and edge identity/shape using the owning graph contracts;
4. resolve the applicable entity and relationship schemas;
5. validate required, optional, unknown, typed, and constrained properties;
6. validate relationship endpoint kinds and direction;
7. validate cardinality and uniqueness invariants;
8. validate schema-defined cross-element invariants;
9. produce a stable, sorted report.

A later validation stage must not assume that an earlier invalid object is safe to dereference or parse.

### 7.3 Snapshot atomicity

When strict schema enforcement is configured for a store:

- the complete candidate snapshot must be validated before publication;
- schema validation must use the same candidate context and graph content that would be published;
- a validation failure must publish nothing;
- a failed transaction must not partially update the registry or snapshot;
- a revision conflict must remain distinguishable from schema rejection;
- the caller must receive the structured report associated with the rejected candidate;
- readers must never observe a partially validated snapshot.

Validation must be a commit gate, not a post-commit warning, whenever the store's configured policy promises schema validity.

The architecture must support explicit modes such as disabled, advisory, and enforcing. The mode must be configured by the owning store/application boundary, not guessed from whether a registry happens to be empty. In enforcing mode, an empty or incomplete registry must not accidentally mean “accept everything”; bootstrap/readiness must fail or the policy must declare the allowed unknown-schema behavior explicitly.

### 7.4 Unknown schema behavior

The validation result must distinguish:
- known schema and valid data;
- known schema and invalid data;
- unknown entity kind;
- unknown relationship type;
- unsupported schema version;
- schema unavailable because bootstrap was incomplete;
- schema not applicable under the selected profile.

These states must not collapse into one generic success or one uninformative failure.

## 8. Validation diagnostics and reporting

Every violation must produce a structured diagnostic using the shared `Diagnostic` contract. At minimum, diagnostics must include:

- stable machine-readable code;
- severity;
- stable diagnostic identity;
- subject node/edge/schema identity;
- schema family and selected version;
- property path or invariant identifier;
- safe message;
- evidence identifiers and related graph elements;
- remediation/recommended action where meaningful;
- validation profile and registry revision/fingerprint.

Diagnostic identifiers must be deterministic for the same violation identity and must not depend on memory addresses, iteration order, timestamps, or random values.

The report must be deterministic:
- stable sort order by severity, subject, property path, and diagnostic code;
- no duplicate diagnostics for the same violation identity;
- explicit counts by severity and validation category;
- explicit validity/acceptance status;
- no truncation that silently drops errors.

If diagnostic limits are reached, the report must state that it is incomplete and include a deterministic truncation marker/count. A truncated report must never be represented as a complete successful validation.

Messages must not disclose secret values or dump entire property maps. Sensitive values must be redacted according to their descriptor classification. Diagnostics must identify the failing property without echoing protected contents.

## 9. Compatibility, deprecation, and migration

Schema evolution must be explicit and reviewable.

### 9.1 Compatibility

For every schema version transition, define whether it is:
- backward compatible for readers;
- forward compatible for readers;
- compatible for writers;
- lossy or lossless;
- safe for mixed-version operation.

Do not infer compatibility from version-number arithmetic alone.

### 9.2 Migration

Migration must be a separate, explicit contract with:
- source schema identity/version;
- target schema identity/version;
- deterministic transformation;
- declared lossiness and required defaults;
- structured migration report;
- validation before and after transformation;
- rollback or failure atomicity;
- provenance/audit linkage.

A migration must not mutate a published snapshot in place. It must create a candidate value/snapshot and publish only after the entire migration and validation succeed.

GraphSchema may describe available migration paths, but execution and persistence remain owned by the appropriate migration/persistence component. Migration must not perform network calls or arbitrary plugin execution inside a validator.

### 9.3 Deprecation and removal

Deprecated schemas/properties must remain identifiable with replacement guidance and a documented support window. Removal must produce an explicit unsupported-schema diagnostic rather than silently ignoring the data.

## 10. Determinism and reproducibility

For identical graph content, schema registry snapshot, validation profile, and validator version, validation must produce identical acceptance status and equivalent ordered diagnostics across independent runs.

The result must not depend on:
- registration order;
- node/edge insertion order;
- unordered iteration;
- process locale or timezone;
- pointer values or allocator state;
- wall-clock time;
- thread scheduling;
- machine-specific environment discovery.

All schema and property ordering used for stable output must be canonical. Any change to canonical rules that affects fingerprints, persisted schema identity, or diagnostic identity must be versioned.

## 11. Security, trust, privacy, and resource limits

Graph data and schema definitions may originate from project files, plugins, external registries, adapters, imported documents, or remote services. Treat both schema declarations and graph values as untrusted until validated at their boundary.

The contract must provide centrally defined or caller-configurable limits for:
- schema count and versions per family;
- properties per schema and per graph element;
- key and value lengths;
- aggregate schema and snapshot validation size;
- collection cardinality;
- diagnostic count and message size;
- validator execution time or work budget;
- recursion/depth for structured values;
- migration chain length.

All size arithmetic must detect overflow. Validators must be bounded and must not allow catastrophic regular-expression behavior or unbounded recursion.

Privacy classification must be available to diagnostics and export policy. Schema validation does not itself authorize reading, modifying, approving, or exporting data. Those decisions remain with graph principals, source-trust policy, and the owning security boundary.

A schema must never grant trust because a property says `trusted=true`, because a source URI looks familiar, or because a schema was registered by an untrusted caller. Registry mutation requires an explicit authority boundary.

## 12. API and header quality requirements

The public header must:

- be self-contained and compile when included alone;
- use explicit standard-library includes for every directly used type;
- expose only the supported public schema and validation contracts;
- avoid implementation-heavy templates or unrelated graph algorithms;
- keep non-trivial validation implementation out of the public header when it materially increases compile cost or couples consumers to internals;
- use RAII and value semantics;
- avoid owning raw pointers and dangling references;
- make error paths explicit through the project's `Result` and `Diagnostic` conventions;
- document thread-safety and lifetime on registry and validator operations;
- preserve source compatibility where practical and make breaking changes deliberate;
- avoid hidden global registries and implicit singleton state.

Public names and signatures must be settled by inspecting all in-repository consumers before implementation. The specification does not require blindly adopting illustrative names if the existing public API has a compatible, better-established equivalent.

## 13. Integration and runtime behavior

The completed schema contract must be connected to real execution paths:

1. Registry bootstrap creates and validates the authoritative schema set.
2. Graph ingestion validates normalized records against the selected schemas before accepting them.
3. Transactions validate candidate snapshots using one registry revision.
4. Strict stores reject schema-invalid candidates before publication.
5. Snapshot deserialization validates schema identity and data before exposing a trusted snapshot.
6. Export validates compatibility with the requested target schema and authorization policy.
7. Incremental validation may reuse results only when graph content, registry revision/fingerprint, validation profile, and validator version all match.
8. Diagnostics and audit records retain schema identity/version and evidence links.
9. Higher-level adapters supply domain schemas through the approved extension boundary; they do not fork the validation engine.

A class, registry, adapter, or test fixture existing in the repository does not prove integration. Integration is proven only by tracing and testing the real caller-to-validator-to-publication path.

## 14. Testing and acceptance matrix

The following tests are required for a production-grade GraphSchema contract. Test files existing is not evidence that they passed.

| Area | Required scenarios | Acceptance condition |
|---|---|---|
| Header isolation | Include GraphSchema.hpp alone in a minimal translation unit | Compiles with supported C++20 toolchains without relying on include order |
| Schema definition | Valid/invalid IDs, zero versions, duplicate keys, contradictory bounds | Invalid definitions are rejected and registry remains unchanged |
| Entity validation | Required, optional, typed, enum, bounded, nullable properties | Every violation has the correct stable diagnostic |
| Relationship validation | Endpoint kind, direction, properties, relationship identity | Invalid edge contracts are rejected |
| Unknown schema | Unknown kind/type and unsupported versions under every profile | Explicit reject/quarantine/advisory behavior; never false-valid |
| Extension policy | Strict, namespace-scoped, explicitly extensible properties | Unknown properties follow policy and still obey global limits |
| Snapshot validation | Cross-node and cross-edge invariants, duplicate/cardinality rules | Complete candidate is accepted or rejected deterministically |
| Commit integration | Valid and invalid transactions under advisory/enforcing modes | Enforcing failure publishes no new revision or partial state |
| Registry concurrency | Concurrent readers, registration, replacement, validation | No data races or mixed registry revisions |
| Transaction race | Registry revision changes while a transaction is open | Commit follows the documented revalidation/conflict policy |
| Schema evolution | Compatible, incompatible, deprecated, unsupported versions | Version selection and diagnostics are explicit |
| Migration | Success, invalid output, injected failure, rollback | No partial publication; pre/post validation is enforced |
| Determinism | Reordered registration, graph insertion, and property inputs | Stable reports and fingerprints |
| Diagnostics | Stable IDs, evidence, redaction, truncation | No secret leakage and no silent diagnostic loss |
| Security | Malformed schema, hostile values, overflow, pathological validators | Bounded work and explicit safe failures |
| Persistence | Unknown schema version, corrupt metadata, round-trip | Invalid/untrusted data is rejected before publication |
| Property-based | Generated schema/graph combinations and invariant preservation | No crashes, undefined behavior, or acceptance of invalid generated cases |
| Stress | Large bounded graphs and schema registries | Resource limits enforced; performance measured, not guessed |
| Package/install | Installed consumer includes and links public API | Installed package exposes the same supported header contract |

Tests should be separated by responsibility where the suite grows: unit, integration, concurrency, failure-recovery, security/property-based, stress, and install-consumer coverage. Avoid a single assertion-only executable that cannot isolate failures or provide useful diagnostics.

### Minimum negative cases

At minimum, test:
- required property absent;
- unknown property under strict and permissive policies;
- property with wrong type or out-of-range value;
- duplicate schema identity/version;
- required property missing from schema descriptors;
- unknown entity kind and relationship type;
- relationship connecting forbidden endpoint kinds;
- cardinality violation;
- unsupported major/minor schema version;
- malformed UTF-8 and oversized key/value;
- validator failure and cancellation;
- registry replacement during validation;
- schema revision change between transaction start and commit;
- diagnostic redaction and deterministic truncation;
- failed migration leaving the prior snapshot unchanged.

## 15. Build, packaging, and compatibility

The public header must be reachable through the owning DependencyGraph include root and the supported umbrella header. Build configuration must expose all required public include paths and link dependencies without leaking private implementation dependencies.

If validation implementation is moved into source files, the owning CMake target must compile and export those sources. If schema definitions or built-ins are packaged, installation must include the required headers and runtime resources without requiring repository-relative paths.

An installed-consumer test must compile a consumer using only the installed package. Build-system changes must preserve the separation between DependencyGraph and the independent Subsystems lifecycle library.

## 16. Non-goals

GraphSchema must not become:
- a dependency resolver or topological sorter;
- a graph database or snapshot repository;
- an ingestion transport or network client;
- a source-trust authority or authentication provider;
- a general-purpose arbitrary code/plugin execution framework;
- a UI form-generation engine;
- a project-specific schema hard-coded into the Foundation layer;
- a replacement for graph constraints or context evaluation.

These responsibilities remain with their owning components.

## 17. Definition of done

GraphSchema is complete only when all of the following are demonstrated:

- [ ] Schema identity and version semantics are explicit and stable.
- [ ] Entity and relationship contracts support typed, bounded property descriptors.
- [ ] Registry registration and replacement are validated and atomic.
- [ ] Registry snapshots are immutable and concurrency-safe.
- [ ] Entity, relationship, structural, and full-snapshot validation are available.
- [ ] Unknown schemas and unsupported versions follow explicit policy.
- [ ] Strict validation is connected to the real transaction publication gate.
- [ ] Ingestion, persistence, and export use the same schema semantics at their boundaries.
- [ ] Diagnostics are structured, deterministic, actionable, and privacy-safe.
- [ ] Compatibility and migration are explicit, versioned, and failure-atomic.
- [ ] Fingerprints/cache invalidation account for schema identity and registry revision.
- [ ] Header isolation, unit, integration, concurrency, security, property, stress, and package tests have been executed in supported environments.
- [ ] No known unresolved P0/P1 defect remains in the schema contract or its publication integration.
- [ ] Public API, implementation, tests, CMake, packaging, and documentation agree.

A passing schema unit test alone does not prove transaction integration, concurrency safety, persistence compatibility, or production readiness.

## 18. Evidence and maintenance policy

This document is a target contract and must be updated when the accepted architecture changes. Implementation reports must distinguish **Implemented**, **Integrated**, **Tested**, **Verified**, **Not run**, **Blocked**, and **Planned**.

When GraphSchema evolves:
1. update the public API and implementation;
2. update schema model and compatibility rules;
3. update tests and build/package registration;
4. inspect all in-repository consumers and downstream compatibility;
5. update canonical fingerprint and persistence contracts where affected;
6. review security, privacy, resource limits, and concurrency;
7. record actual test commands and outcomes.

Do not weaken this contract merely to describe an incomplete implementation. If a guarantee is not implemented or tested, report it as outstanding rather than changing the specification to imply success.
