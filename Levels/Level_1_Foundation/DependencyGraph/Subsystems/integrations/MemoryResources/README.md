# ResourceSubsystemAdapter — Architecture and Integration Contract

> **Document type:** Target-state architecture specification  
> **Owning integration:** DependencyGraph / MemoryResources  
> **Public header:** `ResourceSubsystemAdapter.hpp`  
> **Implementation companion:** `ResourceSubsystemAdapter.cpp`  
> **Status semantics:** This document defines what the adapter is required to be. It is not a claim that every capability described here is already implemented or verified.

---

## 1. Purpose

`ResourceSubsystemAdapter` is the boundary adapter that projects authoritative resource-domain facts into the canonical DependencyGraph model.

Its purpose is to make resource ownership, resource lifetime relationships, and asset dependency topology visible to graph consumers through stable, explainable, versioned graph snapshots.

The adapter must preserve the authority of the source systems:

- **MemoryResources** remains authoritative for allocation policy, resource registry identity, handles, leases, budgets, and memory lifetime.
- **WorldResourceOwnership** remains authoritative for world ownership, borrower registration, lease accounting, and deferred reclamation.
- **Asset/resource pipeline** remains authoritative for asset identity, revisions, variants, and asset dependency topology.
- **DependencyGraph** remains authoritative for graph identity, graph validation, graph transactions, snapshots, analysis, and graph publication.

The adapter translates and validates facts. It must not become a second resource manager or a second dependency engine.

## 2. Architectural position

The intended dependency direction is:

```text
MemoryResources / Scene ownership / Asset pipeline
                    |
                    | immutable or consistent source views
                    v
          ResourceSubsystemAdapter
                    |
                    | canonical nodes, edges, provenance
                    v
             DomainGraphAdapter
                    |
                    | validated ingestion / transaction
                    v
             DependencyGraph
                    |
                    v
        immutable published graph snapshot
                    |
                    v
       graph queries, diagnostics and consumers
```

The adapter is an integration-layer component. It belongs under:

`Levels/Level_1_Foundation/DependencyGraph/Subsystems/integrations/MemoryResources/`

It must depend on the public contracts of the source systems and the public ingestion contract of DependencyGraph. It must not depend on private implementation details, UI types, editor state, renderer device objects, or platform-specific memory internals.

## 3. Responsibilities

The adapter is responsible for:

1. Reading a consistent source view from the ownership or asset-dependency domain.
2. Validating source identity and required fields before graph publication.
3. Translating source entities into canonical graph nodes.
4. Translating ownership and dependency relationships into correctly typed graph edges.
5. Producing stable, collision-resistant graph identifiers.
6. Attaching provenance sufficient to identify the source system, source record, and source revision or generation.
7. Replacing only the graph contributions owned by the adapter's declared source namespaces.
8. Publishing through DependencyGraph's validated ingestion/transaction boundary.
9. Returning explicit success or failure results without hiding source or graph errors.
10. Supporting repeatable publication, diagnostics, and contract testing.

The adapter does not allocate or free domain resources, resolve asset files, load assets, acquire or release leases, schedule jobs, dispatch events, or execute dependency plans.

## 4. Non-responsibilities and ownership boundaries

The following boundaries are mandatory:

| Concern | Authoritative owner | Adapter behavior |
|---|---|---|
| Memory allocation and deallocation | MemoryResources allocator/resource layer | Never allocate domain memory on behalf of a source record or free source memory |
| Resource identity and handle validity | Resource registry / resource manager | Preserve stable source identity; never invent validity from a display name |
| World ownership | WorldResourceOwnership | Project the reported ownership state without changing it |
| Borrower lease lifetime | WorldResourceOwnership lease contract | Report observed lease state; never acquire or release leases |
| Deferred reclamation | WorldResourceOwnership | Represent pending release as source state, not as a graph-side reclamation mechanism |
| Asset identity and revision | Asset registry / asset pipeline | Preserve type, asset ID, variant, revision, and source generation |
| Asset dependency semantics | Asset dependency producer | Translate dependency direction and meaning without silently reversing it |
| Graph validation and transactions | DependencyGraph | Submit canonical batches and propagate validation failures |
| Graph analysis and resolution | DependencyGraph | Do not duplicate graph algorithms or make execution decisions |
| Lifecycle and shutdown | Source owner and platform lifecycle | Observe valid snapshots; do not control source shutdown |

A graph node is descriptive metadata, not an owning reference. Publishing or removing a node must never extend, shorten, or otherwise alter the lifetime of the underlying resource.

## 5. Public API contract

The public interface should remain narrow and domain-oriented. Its conceptual operations are:

### 5.1 Publish ownership state

`Publish(SnapshotStore&, const Scene::WorldResourceOwnership&)`

This operation publishes a coherent view of world-owned resources and their ownership relationships.

It must:

- Obtain source statistics and records from a consistent source view.
- Represent the ownership subsystem itself as a stable graph entity when aggregate information is useful.
- Represent each resource using a stable source-derived identity.
- Represent each owning world as a graph entity.
- Represent inventory membership and world ownership as distinct relationships where both convey useful semantics.
- Preserve owner identity, resource type, lease count, and owner-active state as typed or normalized properties.
- Preserve pending-release state when the owner has begun release but leases still exist.
- Publish the complete adapter-owned contribution as one logical update.

It must not infer that a resource is destroyed merely because its owner is inactive. Outstanding leases may keep the resource alive until the source system completes reclamation.

### 5.2 Publish asset dependency state

`PublishAssets(SnapshotStore&, const Resources::SnapshotAssetDependencyGraph&)`

This operation projects an already-produced asset dependency snapshot.

It must:

- Reject invalid source snapshots.
- Reject incomplete canonical identities.
- Preserve the source snapshot generation.
- Preserve resource type, asset ID, variant, and revision where provided.
- Convert every source dependency into the graph edge type that matches its actual semantics.
- Validate that every edge endpoint has a corresponding canonical node in the submitted contribution or an explicitly permitted existing graph scope.
- Avoid deriving identity from labels, file display names, or unstable memory addresses.
- Publish the source-owned contribution atomically.

Asset dependency direction must be documented as a domain contract. If the source says that asset A requires asset B, the graph edge must preserve that exact direction and the meaning of `Requires`. It must not be reversed to represent load order or visual hierarchy.

### 5.3 Register subsystem metadata

`Register(SubsystemRegistry&, SubsystemDescriptor)`

Registration is metadata registration only. It must not implicitly publish resources, allocate memory, start background work, or acquire source-system ownership.

The descriptor must identify the subsystem consistently, declare its capabilities and dependencies, and provide lifecycle metadata required by the registry contract. Duplicate registration, invalid descriptors, and dependency errors must be returned as explicit results according to the registry's rules.

## 6. Canonical graph identity

Graph identifiers must be deterministic, unambiguous, and independent of process addresses, container iteration order, localized labels, or transient UI names.

### 6.1 Resource ownership identifiers

The resource identifier must be derived from a canonical source identity. If the source key is not globally unique, it must be qualified by the owning registry or source namespace.

The encoding must be unambiguous. Delimiter concatenation without escaping or length-prefixing is insufficient when arbitrary source strings can contain the delimiter.

World identifiers must include the identity scope required by the source contract. A numeric world ID alone is acceptable only if the source system guarantees its uniqueness for the lifetime and scope represented by the graph snapshot. Otherwise, include a stable world/session/project scope.

### 6.2 Asset identifiers

The canonical asset identity must include, at minimum:

- Resource type.
- Stable asset ID.
- Variant identity.

The encoding must be collision-resistant by construction, for example through length-prefixed components or a canonical structured identifier. Revision and snapshot generation are version/provenance data; they should not be inserted into the stable entity identity unless the graph model intentionally models every revision as a separate entity.

### 6.3 Identity invariants

- The same source identity maps to the same graph identity within the declared identity scope.
- Different source identities never silently collapse into one graph entity.
- A label change does not change identity.
- A source revision change updates version/properties or creates a separately versioned entity according to an explicit graph policy.
- Identity normalization is centralized and unit tested.
- Invalid or ambiguous identity is a publication error, not an invitation to guess.

## 7. Node model

Every node must carry the minimum information needed to interpret it without reading private source memory.

### Ownership domain

Expected node categories include:

- Ownership subsystem / inventory summary.
- Resource instance.
- Owning world.

Resource properties should include only stable, useful domain facts such as resource type, owner identity, lease count, owner-active state, and source revision when available.

Aggregate statistics may be attached to the subsystem summary, but they must be clearly identified as observations from one source snapshot. They must not be represented as per-resource facts.

### Asset domain

Expected node categories include:

- Asset resource nodes, classified by canonical resource type.
- Optional source or registry summary nodes only where the graph model benefits from them.

Asset properties should include variant, asset revision, source snapshot generation, and explicitly defined estimates or metadata supplied by the source. Estimated byte counts must be named as estimates and must not be presented as measured resident memory.

### Node quality rules

- Node kind values are stable machine-readable identifiers.
- Labels are presentation values, not identity.
- Properties use stable keys and normalized representations.
- Missing optional metadata is omitted or represented by an explicit documented unknown state; it is never fabricated.
- The adapter must not expose raw pointers, allocator addresses, secrets, or unrelated user data.

## 8. Edge model and semantics

Edges must express domain meaning rather than merely connect two nodes.

### Ownership edges

- Inventory membership: the ownership subsystem tracks a resource record.
- World ownership: a specific world owns the resource according to the source contract.

These relationships are not interchangeable. The first describes registry/inventory membership; the second describes domain ownership.

### Asset dependency edges

- A dependency edge must preserve the source's parent/dependency direction.
- The graph edge type must match the dependency's semantic strength.
- Optional dependencies, references, build-order constraints, and hard requirements must not all be flattened into `Requires` if the source distinguishes them.
- Every edge must have a stable identity derived from its canonical endpoints, semantic type, and any source discriminator needed to distinguish parallel relationships.

### Provenance and explanation

Every edge should carry source provenance and a concise reason or relationship explanation when the graph schema supports it. Explanations must be factual and generated from source semantics, not inferred from labels.

## 9. Snapshot consistency and atomic publication

Publication must be logically atomic from the perspective of graph consumers.

The required sequence is:

1. Acquire or construct a consistent source snapshot.
2. Validate source-level invariants.
3. Normalize and build the complete node/edge contribution in temporary adapter-owned data.
4. Validate all identifiers, references, and edge endpoints.
5. Submit one ingestion batch or one graph transaction.
6. Commit only after all graph validation succeeds.
7. Return the committed immutable snapshot.

If any step fails, the previously published graph snapshot must remain valid and visible. The adapter must not leave half of a resource inventory or half of an asset dependency graph published.

The adapter must use the source snapshot's generation/revision when available. It must not combine records from different source generations and label the result as one coherent snapshot.

If a source API cannot provide a consistent view across multiple reads, the adapter must either use a source-provided snapshot API or explicitly detect and reject generation changes during collection.

## 10. Source ownership and replacement isolation

Graph ingestion must replace only the data contribution owned by this adapter and the relevant source namespace.

The adapter must never delete unrelated nodes or edges merely because they are absent from its current source snapshot.

Replacement ownership must be explicit and consistent:

- Ownership projection uses its own source namespace.
- Asset dependency projection uses its own source namespace.
- Shared graph entities must not be deleted by one projection while another projection still owns a contribution to them.
- If the graph ingestion API uses source-based replacement, the source key must be stable and narrowly scoped.
- Removal of a source contribution must be explicit and transactional.

This isolation is essential because multiple subsystems may publish into the same DependencyGraph store.

## 11. Error handling

All public operations must return structured results consistent with the DependencyGraph and subsystem registry contracts.

Failures must distinguish, where possible:

- Invalid source snapshot.
- Missing or malformed source identity.
- Duplicate canonical identity.
- Missing dependency endpoint.
- Unsupported or invalid relationship type.
- Source snapshot generation changed during collection.
- Source snapshot unavailable or inconsistent.
- Graph ingestion validation failure.
- Graph transaction conflict.
- Registry descriptor validation failure.
- Registry duplicate or dependency conflict.
- Allocation failure while preparing the adapter batch.

Errors should include the operation, relevant source identity, and actionable context without exposing sensitive data.

The adapter must not silently skip malformed records, silently reverse edges, substitute synthetic identities, swallow graph errors, or return success after a partial publication.

## 12. Concurrency and lifecycle

The adapter must treat source objects as borrowed inputs unless their public contracts explicitly provide shared snapshot ownership.

It must not retain references, iterators, raw pointers, or views into source containers beyond the documented lifetime of the source snapshot.

Concurrency rules must be explicit:

- Concurrent publication to the same graph store must follow DependencyGraph transaction conflict semantics.
- The adapter must not introduce unsynchronized mutable global state.
- Identity helpers should be pure and deterministic.
- Source locks must not be held while invoking graph consumers or external callbacks.
- Destruction of a source manager must not race with adapter reads.
- If source shutdown has begun, publication must either use a still-valid immutable snapshot or fail cleanly.
- The adapter must not create hidden background threads or retain source objects after a call returns.

If concurrent calls are supported, tests must prove their behavior. Otherwise, the API contract must state the serialization requirement.

## 13. Performance and bounded work

The adapter should scale with the number of source records and relationships it projects.

Expected engineering properties:

- Reserve temporary node and edge storage using known source counts.
- Avoid repeated full scans of source nodes for each dependency edge.
- Build a canonical identity lookup once per publication.
- Avoid unnecessary copies of large source payloads.
- Keep graph properties compact and diagnostic-oriented.
- Do not serialize large asset payloads into graph properties.
- Avoid holding source locks during graph ingestion.
- Measure collection, normalization, validation, and publication separately.

Performance claims require reproducible benchmarks on representative resource counts and graph sizes. No throughput or latency target should be reported as achieved without measurements.

## 14. Observability

Diagnostics should make each publication explainable.

A publication report should be able to expose:

- Projection kind (ownership or asset dependencies).
- Source generation/revision.
- Number of source records observed.
- Number of nodes and edges prepared.
- Number of records rejected and categorized reasons.
- Graph snapshot/version produced on success.
- Duration of collection, normalization, validation, and commit.
- Whether the operation was a no-op, update, or source replacement.

Diagnostics must not expose raw resource memory, private payloads, secrets, or process addresses. Metrics must be clearly scoped to the observed source snapshot.

## 15. Testing contract

The adapter is not production-ready merely because its header compiles. The following test groups are required.

### 15.1 Unit tests — identity and translation

- Stable resource identity for repeated publication.
- Stable asset identity across label changes.
- Distinct identities for different resource types, variants, and source scopes.
- Correct world/resource node mapping.
- Correct inventory and ownership edge direction.
- Correct asset dependency edge direction and type.
- Correct handling of owner-active, pending-release, and outstanding-lease states.
- Correct mapping of revisions and source generations.
- Deterministic output independent of unordered-container iteration order.
- No raw source pointers or transient addresses in graph properties.

### 15.2 Validation and failure tests

- Empty and malformed resource keys.
- Missing world identity.
- Duplicate canonical IDs.
- Invalid asset graph.
- Empty canonical asset node set where prohibited by the source contract.
- Incomplete resource type, asset ID, or variant identity.
- Dependency edge with a missing endpoint.
- Unsupported dependency semantics.
- Source generation changing during collection.
- Graph ingestion rejection.
- Transaction conflict.
- Allocation failure while building the temporary batch.

Each failure test must prove that the previously published snapshot remains intact.

### 15.3 Integration tests

- Publish a world ownership snapshot into a real DependencyGraph store.
- Publish an asset dependency snapshot into the same store without deleting ownership contributions.
- Replace one source contribution and verify unrelated source contributions remain.
- Publish the same source snapshot twice and verify idempotent graph state.
- Change a source revision and verify the intended graph update.
- Release a world with outstanding leases and verify that the graph reports pending release until the source snapshot reports reclamation.
- Verify subsystem registration and duplicate-registration behavior against the real registry.

### 15.4 Concurrency tests

- Concurrent readers of immutable graph snapshots during publication.
- Competing publishers to the same store.
- Repeated publication while source snapshots are independently produced.
- Shutdown racing with a publication attempt, according to the documented source lifetime contract.
- Thread-sanitizer execution where supported.

### 15.5 Stress and failure-recovery tests

- Large ownership inventories.
- Large asset dependency graphs.
- High fan-out and deep dependency chains.
- Repeated updates and removals of source contributions.
- Repeated transaction conflicts.
- Fault injection at collection, normalization, and graph commit boundaries.
- Recovery after a failed publication followed by a valid retry.

### 15.6 Contract and build tests

- Public header compiles as a standalone include with declared dependencies.
- Public API types match the actual graph and source-system contracts.
- Implementation is linked into the intended target.
- Include paths and exported headers work for an external consumer.
- Tests exercise the real adapter implementation, not a duplicate test-only translation function.

A test is considered verified only after its build and execution result has been recorded for the relevant compiler, configuration, and platform.

## 16. Acceptance criteria

The adapter meets its target architecture when all of the following are demonstrated:

1. It is a narrow translation boundary and does not own source resources.
2. Resource and asset identities are stable, scoped, and collision-safe.
3. Ownership, inventory, lease, and asset dependency semantics are represented correctly.
4. Source provenance and generation are preserved.
5. Each publication is atomic from the graph consumer's perspective.
6. Replacement is restricted to the adapter's declared source contribution.
7. Repeated publication is deterministic and idempotent for unchanged input.
8. Errors are explicit and preserve the last valid graph snapshot.
9. Concurrency and source lifetime rules are documented and tested.
10. Large snapshots are handled with bounded, measured overhead.
11. Public headers, implementation, build targets, and tests are integrated.
12. No production-readiness claim exceeds the evidence from actual tests and benchmarks.

## 17. Evolution and compatibility

Changes to public methods, graph identity rules, node kinds, edge semantics, property names, or source namespaces are compatibility changes and must be reviewed as such.

The adapter should:

- Prefer additive API evolution.
- Version serialized or externally consumed graph properties where required.
- Keep identity migration explicit and testable.
- Avoid leaking source implementation types into the public API unless they are stable public contracts.
- Document deprecation before removing a published contract.
- Preserve the distinction between source-domain revisions and graph snapshot revisions.

## 18. Final architectural principle

`ResourceSubsystemAdapter` is a faithful, deterministic, and non-owning projection of MemoryResources facts into DependencyGraph.

It must preserve the truth of the source systems, preserve the integrity of graph snapshots, and preserve the ownership boundaries between platform levels. It should make resource relationships observable and analyzable without becoming responsible for resource allocation, lifetime, loading, reclamation, or execution.

This document defines the desired architecture and acceptance bar. It does not certify implementation completeness, test success, performance, or production readiness.
