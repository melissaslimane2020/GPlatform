# GraphContext.hpp — Architecture, Contract, and Acceptance Specification

> **Document status:** Normative target specification  
> **Owning subsystem:** Level 1 — Foundation / DependencyGraph  
> **Public header:** `GPlatform/DependencyGraph/GraphContext.hpp`  
> **Implementation boundary:** This document defines what the header and its context model must guarantee when complete. It is not a claim that the current implementation already provides these guarantees.

## 1. Purpose

`GraphContext.hpp` must define the canonical, validated description of the environment in which a dependency graph is interpreted.

A graph is not meaningful in isolation. Whether a dependency is active, whether a capability is available, whether a constraint applies, and whether a resolution is valid can depend on the project, target platform, architecture, build configuration, runtime environment, enabled features, declared properties, and capabilities.

The context is therefore part of the graph's semantic input—not incidental metadata and not a mutable bag of strings.

The header must provide one authoritative context model that can be consumed consistently by:

- graph snapshots and transactions;
- graph validation and constraint evaluation;
- dependency resolution and version selection;
- cycle and ordering analysis where context-sensitive relationships apply;
- graph ingestion and domain adapters;
- incremental analysis and cache invalidation;
- graph fingerprints, audit records, and snapshot persistence;
- diagnostics, reports, and authorized export.

The context must be explicit, validated, deterministic, versionable, and safe to share across threads.

## 2. Ownership and relationship to Graph.hpp

The current public header is a forwarding header that includes `Graph.hpp`. The current `Graph.hpp` also declares a `Context` structure containing project, platform, architecture, build configuration, runtime environment, features, properties, and capabilities.

The intended architecture must eliminate ambiguity about ownership:

1. `GraphContext.hpp` is the single authoritative declaration point for the graph context value model and its directly related context types.
2. `Graph.hpp` consumes `GraphContext.hpp`; it must not maintain a second independent context structure.
3. During migration, existing source compatibility should be retained where practical. If existing public APIs use the name `Context`, provide a documented compatibility alias (for example, `using Context = GraphContext;`) rather than two independently evolving structures.
4. The umbrella header `DependencyGraph.hpp` must expose the supported public context API.
5. Internal implementation details, storage mechanics, platform SDK types, UI types, and subsystem lifecycle types must not leak into this header.
6. The header must not introduce a dependency from Foundation back into higher-level systems.

The context model belongs to the general dependency-graph domain. It must not be confused with `GPlatform::Subsystems` lifecycle configuration or with any individual consumer's private configuration object.

## 3. Core semantic model

A context represents a coherent set of facts under which graph rules are evaluated.

The model must distinguish these dimensions:

| Dimension | Meaning | Required semantics |
|---|---|---|
| Project | Stable project identity | Identifies the project scope; not a display name or filesystem path by accident. |
| Platform | Target operating platform | Uses canonical platform identifiers, not localized labels. |
| Architecture | Target CPU / execution architecture | Uses canonical identifiers and must not be inferred from the host machine. |
| Build configuration | Build mode or configuration identity | Examples may include Debug, Release, or project-defined configurations; values are identifiers, not hard-coded enum assumptions. |
| Runtime environment | Execution environment identity | Must distinguish materially different runtime targets where constraints depend on them. |
| Features | Explicitly enabled feature identifiers | Set semantics; duplicates are impossible and iteration order is deterministic. |
| Properties | Named context facts | Key/value data with validation, documented limits, and stable interpretation. |
| Capabilities | Explicitly available capability identifiers | Must represent declared availability, not an unverified guess based on a platform string. |

Empty scalar dimensions may represent an intentionally unspecified dimension only where the calling contract permits it. Empty must never silently mean “any value”, “host default”, “unknown but valid”, and “not applicable” simultaneously. Each API and evaluator must document how an unspecified value is treated.

A context must not silently discover or mutate the host environment. Host probing belongs in a separate provider/adapter that produces an explicit context value. This keeps tests reproducible and prevents a graph result from changing because the machine running the analysis changed.

## 4. Required public contract

The public model should be a value type with clear value semantics. Its precise spelling may evolve during implementation, but its contract must include the following capabilities.

### 4.1 Construction

- Default construction must produce a well-defined empty/unbound context, or be disallowed if the final API requires mandatory identity. The choice must be explicit and tested.
- Construction from external data must pass through validation before the context is accepted by a graph transaction or published snapshot.
- Copying a context must preserve its complete semantic value.
- Moving a context must leave the source in a valid, destructible state.
- No constructor may perform filesystem, network, process, environment-variable, registry, or platform probing.

### 4.2 Read access

- Consumers must be able to inspect every semantic dimension.
- Public read access must not permit mutation of a published snapshot's context.
- Returned references/views must remain valid for their documented lifetime.
- Accessors must be `const` and `noexcept` wherever the underlying operation can honestly guarantee that.
- The API must distinguish “not specified” from an explicitly specified value.

### 4.3 Controlled mutation before publication

If a builder or mutable draft is provided, it must be separate from the immutable context value or clearly restricted to unpublished transaction state.

It must support controlled updates to each dimension and must not expose mutable references that bypass validation.

Every mutation must either:
- succeed and leave the draft valid; or
- fail with a structured error while preserving the previous draft value.

Partial mutation after a failed setter is forbidden.

### 4.4 Validation

Validation must be centralized and reusable. At minimum it must verify:

- canonical identity syntax and documented maximum lengths;
- valid UTF-8 or an explicitly documented encoding policy;
- absence of forbidden control characters;
- property key validity and uniqueness;
- property value size and encoding limits;
- feature and capability identifier validity;
- supported schema version;
- any cross-field invariants defined by the context schema;
- reserved-key and namespace rules;
- limits on total properties, features, capabilities, and aggregate serialized size.

Validation must return structured diagnostics with stable machine-readable codes, the failing field/path, a safe explanation, and actionable remediation where possible.

Validation must not silently normalize materially different identifiers into the same identity. If canonicalization is supported, it must be deterministic, documented, and applied before equality, hashing, persistence, and cache-key construction.

## 5. Identity, equality, and deterministic representation

The context is a semantic input. Equality and fingerprints must therefore account for every field that can change graph interpretation.

The implementation must define:

- semantic equality;
- a deterministic canonical representation;
- a stable context fingerprint suitable for cache and audit correlation;
- schema-version participation in fingerprints;
- explicit treatment of absent versus empty values;
- deterministic ordering of set/map members;
- an unambiguous encoding that cannot collide through delimiter concatenation.

A context fingerprint must not depend on pointer addresses, process-local hash randomization, unordered container iteration, wall-clock time, or machine-specific locale.

Do not use a weak ad hoc concatenation such as `project + "|" + platform` as the canonical identity encoding. Use a length-prefixed or otherwise unambiguous canonical encoding. If a non-cryptographic hash is used for an optimization, it must not be presented as a security signature or tamper-proof digest.

The context's semantic fingerprint must be incorporated into graph analysis cache keys and incremental invalidation decisions. A context change that can alter an evaluation must never reuse a result computed under a different context fingerprint.

## 6. Context and constraint evaluation

The context is an input to constraint evaluation, not a mechanism that decides graph policy on its own.

The contract must support evaluation of the context-sensitive dimensions already represented by the graph domain, including:

- project equality;
- platform equality;
- architecture equality;
- build-configuration equality;
- runtime-environment equality;
- required features;
- required capabilities;
- property equality;
- scoped constraints.

Rules for scoped constraints must be explicit. A constraint scope is active only when all of its specified dimensions match the supplied context under the documented matching rules. Unspecified scope dimensions must not accidentally become wildcards if the policy says they are required.

The evaluator must distinguish at least:

- satisfied;
- violated;
- not applicable because the scope is inactive;
- indeterminate because required context information is absent;
- invalid because the constraint or context is malformed.

Do not collapse “indeterminate” into “satisfied”. A security-sensitive or build-critical consumer must be able to choose a fail-closed policy.

Version constraints and node-existence constraints may require graph data in addition to context data. They must remain in the appropriate graph/constraint evaluator and must not be incorrectly implemented as context-only checks.

## 7. Snapshot and transaction semantics

A published snapshot must own a stable context value for its entire lifetime.

Required guarantees:

1. A transaction begins from one specific base snapshot and copies or safely shares its context value.
2. Draft context changes are isolated from readers of the published snapshot.
3. A successful commit validates the complete candidate graph against the candidate context.
4. Context and graph contents are published atomically as one new snapshot.
5. A failed validation publishes neither the context nor any graph mutation.
6. A revision conflict rejects the stale transaction; it must not overwrite the current context.
7. Existing readers continue to observe the context associated with the snapshot they already hold.
8. The new snapshot revision and context fingerprint are available to diagnostics, events, and audit records.

A context-only change is still a semantic graph change. It must increment the graph revision, be represented in the commit event, and invalidate all analysis results whose meaning depends on the changed context.

No observer callback may run while the snapshot store's internal publication lock is held. Event delivery failure must not retroactively report an already-published snapshot as an uncommitted transaction.

## 8. Concurrency and lifetime

The context value must be safe for concurrent read access after publication.

- Published contexts are immutable.
- Concurrent readers must not race with mutation.
- Mutable builders/drafts must have explicit single-owner or synchronization semantics.
- No API may return a reference into a temporary object.
- No callback may receive a mutable reference to a published context.
- Cancellation of an analysis must not mutate or invalidate the context value.
- Context lifetime must be independent of the lifetime of a provider, adapter, UI object, or external configuration service once the value has been constructed.

Thread safety of a value object does not imply that arbitrary external providers are thread-safe. Provider synchronization remains the provider's responsibility.

## 9. Persistence, schema evolution, and compatibility

If contexts are persisted as part of graph snapshots, the serialized form must include:

- a context schema identifier and version;
- all semantic dimensions;
- explicit representations for absent values;
- deterministic feature and capability collections;
- deterministic property ordering;
- encoding and size metadata where required;
- a context fingerprint or enough canonical data to recompute it.

Deserialization must validate untrusted input before constructing a trusted context.

Schema migration must be explicit and versioned. Unknown mandatory fields or unsupported future schema versions must fail safely; optional extension fields may be preserved only under a documented forward-compatibility policy.

A migration must not silently reinterpret a previously absent platform, architecture, or capability as a known value.

Persisted context data must not contain credentials, access tokens, private keys, or other secrets. If a property could carry sensitive material, it must be excluded or classified and redacted by the owning persistence/export policy. The context type itself must not become a secret store.

## 10. Security and trust boundaries

Context values may originate from project files, plugins, imported metadata, build manifests, remote registries, or user input. They must be treated as untrusted until validated and authorized by the relevant ingestion boundary.

The header's contract must support these principles:

- no implicit execution of commands or scripts;
- no implicit file or network access;
- no trust elevation because a context claims a platform or capability;
- no arbitrary object deserialization;
- bounded input sizes and bounded collection counts;
- safe diagnostic rendering and log redaction;
- explicit ownership of sensitive properties;
- clear distinction between declared capability and verified capability;
- no use of context fields as authorization credentials.

Authorization to read, modify, approve, or export graph data remains the responsibility of the graph principal and source-trust policy. A context must not bypass those controls.

## 11. Diagnostics and observability

Every context validation or evaluation failure must be diagnosable without exposing secrets.

Diagnostics should carry, where applicable:

- stable diagnostic code;
- context schema version;
- context fingerprint;
- field/property path;
- graph snapshot ID and revision;
- relevant node, edge, and constraint IDs;
- source provenance when available;
- severity and recommended action.

Do not include raw secret property values in diagnostic messages, audit events, telemetry, or exception text.

Observability must distinguish invalid input, missing information, policy rejection, stale context, unsupported schema, resource-limit rejection, and internal failure.

## 12. Performance and resource limits

The context is expected to be read frequently during graph analysis. Its design must avoid unnecessary allocations and repeated canonicalization.

The implementation should provide:

- efficient const lookup for properties, features, and capabilities;
- deterministic representation without sorting on every read;
- bounded construction and validation cost;
- optional precomputed fingerprint only when invalidation is correct;
- no hidden global mutable cache;
- no unbounded intern table;
- measurable memory cost for large contexts.

Any configurable limits must be documented and testable. Exceeding a limit must return a structured resource-limit error rather than truncate or silently discard context data.

Performance claims must be based on reproducible benchmarks over small, medium, and large contexts. Do not trade semantic correctness for cache hit rate.

## 13. Integration responsibilities

### Graph core

The graph core owns the canonical context model and its semantic relationship to snapshots. It validates the context at transaction commit and includes it in snapshot identity/fingerprinting.

### Constraint and resolver components

Constraint evaluators and dependency resolvers consume a supplied context. They must not independently reconstruct or guess context from global state.

### Ingestion and domain adapters

Adapters translate domain-owned configuration into the canonical context. They must preserve provenance, report missing/ambiguous mappings, and avoid silently inventing values. The source domain remains the authority for its own facts.

### Incremental analyzer and caches

The analyzer must include the context fingerprint in all relevant cache keys. A change to any semantically relevant context field must invalidate affected results. Incremental results must remain equivalent to a full analysis for the same graph and context.

### Snapshot repository and export

Persistence and export must serialize the same semantic context that was validated and committed. Access control and redaction must be applied before data leaves the trusted boundary.

### Events and audit

A context change must be observable as part of the committed snapshot transition. Events should identify the new snapshot revision and context fingerprint; consumers must be able to distinguish a context-only change from a no-op.

## 14. Public-header quality requirements

`GraphContext.hpp` must remain a focused public contract:

- self-contained includes for all types it directly uses;
- no reliance on accidental include order;
- no implementation-only headers;
- no global namespace pollution;
- explicit namespace `GPlatform::DependencyGraph`;
- stable, documented names and value semantics;
- no platform-specific types in the core model;
- no circular include with `Graph.hpp`;
- C++20 compatibility consistent with the DependencyGraph target;
- warning-clean compilation under the repository's supported compiler settings.

If implementation is moved out of line, the corresponding source file and CMake target must be updated deliberately. If the model remains header-only, the public header must still compile in isolation.

## 15. Required tests

The context contract is not complete merely because the header compiles. Tests must prove its semantics.

### Unit tests

- default/empty context behavior;
- valid and invalid project/platform/architecture/configuration/runtime identifiers;
- feature and capability validation;
- property key/value validation and boundary lengths;
- aggregate resource limits;
- copy/move behavior;
- equality and inequality for every semantic field;
- deterministic canonical representation and fingerprint;
- absent versus empty semantics;
- invalid UTF-8/control-character handling according to the chosen encoding policy;
- schema-version validation;
- safe diagnostics and secret redaction.

### Constraint tests

- every supported context-sensitive constraint;
- active and inactive scopes;
- missing required context information;
- mismatch and match cases;
- fail-closed behavior for indeterminate results;
- property lookup boundaries;
- no accidental wildcard behavior.

### Snapshot and transaction tests

- initial snapshot context;
- transaction-local context update;
- rollback preserving the published context;
- commit publishing context and graph atomically;
- invalid context preventing publication;
- context-only commit incrementing revision;
- stale transaction rejected with revision conflict;
- old snapshot readers retaining the old context;
- event and audit records containing the committed context identity.

### Concurrency tests

- many simultaneous readers of one published context;
- independent transaction drafts;
- concurrent commit conflict behavior;
- context lifetime after provider/adapter destruction;
- race detection under supported sanitizers/tooling.

### Persistence and security tests

- round-trip serialization;
- corrupted and truncated input;
- unsupported schema versions;
- migration from supported older versions;
- oversized collections and values;
- malicious identifiers and control characters;
- redaction of sensitive properties;
- permission denial independent of claimed context values.

### Integration and property-based tests

- adapters produce equivalent canonical contexts for equivalent domain input;
- different semantic contexts never share a semantic fingerprint;
- same semantic context yields the same deterministic fingerprint;
- incremental analysis equals full analysis for context changes;
- randomized valid/invalid contexts preserve invariants;
- context serialization and deserialization preserve semantic equality.

Tests must be registered in the actual CMake test graph, executed in the supported environment, and reported separately as authored, built, and passed. A test source file existing is not evidence that the test passed.

## 16. Acceptance criteria

`GraphContext.hpp` is acceptable only when all of the following are demonstrated:

| Area | Acceptance condition |
|---|---|
| Single source of truth | One canonical context model; no divergent duplicate in `Graph.hpp`. |
| Semantics | All context dimensions have documented, unambiguous meaning. |
| Validation | Invalid values are rejected with structured diagnostics. |
| Immutability | Published snapshot contexts cannot be mutated by consumers. |
| Determinism | Equality, canonical representation, and fingerprints are stable. |
| Constraint evaluation | Missing, inactive, violated, and satisfied states are distinguishable. |
| Transactions | Context and graph changes commit atomically. |
| Concurrency | Published contexts are safe for concurrent readers. |
| Persistence | Versioned serialization and safe migration are defined and tested. |
| Security | Untrusted input is bounded, validated, and redacted where required. |
| Integration | Core, resolver, analyzer, adapters, events, and repository use one contract. |
| Packaging | Public header is installed/exported and compiles standalone for consumers. |
| Tests | Unit, boundary, concurrency, persistence, security, and integration tests pass. |

## 17. Non-goals

The context header must not become:

- a project configuration database;
- a platform detection service;
- a secrets vault;
- a plugin registry;
- a dependency resolver;
- a graph snapshot store;
- a lifecycle manager;
- a UI view model;
- a global mutable “current environment” singleton.

Those responsibilities belong to their owning systems. The context is the validated value passed between them.

## 18. Recommended implementation sequence

1. Establish `GraphContext` as the sole canonical value model in this header.
2. Preserve the existing `Context` spelling through a compatibility alias where needed.
3. Update `Graph.hpp` to consume the new header without circular dependencies.
4. Centralize validation and structured context diagnostics.
5. Define semantic equality and canonical fingerprinting.
6. Ensure snapshots and transactions publish context atomically.
7. Integrate context identity with constraints, resolver, incremental analysis, events, audit, and persistence.
8. Add the complete test matrix and register it in CMake.
9. Verify standalone header compilation and installed-package consumption.
10. Remove compatibility paths only through a documented breaking-change policy.

## 19. Current repository observation — not a completion claim

At the inspected `main` revision, `GraphContext.hpp` contains only:

```cpp
#pragma once
#include "Graph.hpp"
```

The current `Context` declaration and its validation logic are in `Graph.hpp`. This document intentionally specifies the desired ownership and contract rather than presenting the forwarding header as a completed context subsystem.

The repository's DependencyGraph README describes broader graph guarantees, including immutable snapshots, transactional publication, context-sensitive validation, and incremental analysis. The implementation must preserve those graph-level guarantees when the context model is separated.

**No implementation, build, runtime, benchmark, or test-pass status is implied by this specification.**
