# Entity Relationship Manager — Professional Architecture, Audit & Roadmap

> **Document status:** Architecture and implementation-gap assessment, based on the source files inspected on 2026-12-16. This document is a target design and delivery contract; proposed capabilities are not claims that they already exist.
>
> **Canonical module:** `Levels/Level_3_3D_World_and_Scenes/EntityRelationshipManager/`
>
> **Repository:** `melissaslimane2020/GPlatform` — `main`

## 1. Executive purpose

The Entity Relationship Manager (ERM) is the authoritative service for semantic relationships between entities in a 3D world. It complements, but must not replace, the transform/scene hierarchy in `ECSWorld::World::SetParent`.

It must answer and enforce questions such as:

- Which entity owns another entity, and what is the lifetime policy?
- Which entity depends on another entity, and in what order must systems initialize, update, or shut down?
- Which entities merely reference one another without owning or depending on them?
- What happens when an entity is deleted, duplicated, moved between worlds, reloaded, or becomes invalid?
- Which relationship changes must be persisted, replicated, observed by tools, or undone?

**Core distinction:** hierarchy, ownership, dependency, and reference are different concepts. A transform parent is not automatically an owner; an asset reference is not automatically a dependency; and a dependency does not imply destruction ownership.

## 2. What exists today — verified source inventory

The inspected module currently contains:

| Path | Verified role |
|---|---|
| `README.md` | Declares module ownership, dependency boundary, and canonical placement. |
| `include/GPlatform/Scene/EntityRelationshipManager.hpp` | Header-only public implementation. |
| `tests/EntityRelationshipManagerTests.cpp` | One executable-style test covering core happy paths and selected rejection cases. |

The public implementation currently defines:

- `EntityRelationshipKind`: `Reference`, `Dependency`, `Ownership`.
- `EntityRelationship`: source ID, target ID, kind, and string label.
- `AddReference`, `AddDependency`, `SetOwner`.
- `Remove`, `RemoveAll`, `Relationships`.
- `Incoming`, `Outgoing`, `GetOwner`, `GetOwnedEntities`.
- `DependencyOrder` using a topological ordering.
- `DestroyOwnedSubtree` for explicit child-first deletion.
- Endpoint validation through `World::FindEntity`, exact relationship duplicate checks, and cycle detection for ownership/dependency edges.

The current test exercises ownership, ownership-cycle rejection, single-owner behavior, dependency ordering and cycle rejection, reference queries, duplicate reference rejection, removal, and owned-subtree destruction.

### Existing integration boundary

The manager consumes `GPlatform/Scene/World.hpp`. The World API already exposes generation- and world-scoped `EntityHandle`, entity lifecycle operations, entity lookup, hierarchy operations, events, and a sequenced change journal. The manager currently stores `EntityId` values rather than `EntityHandle` values and does not visibly subscribe to World lifecycle events.

## 3. What is not yet demonstrated

The following are **gaps or unverified capabilities**, not claims that no related code exists elsewhere in the repository. They are not provided by the inspected ERM header/test.

1. Durable relationship serialization, schema versioning, migration, and round-trip tests.
2. Automatic cleanup or invalidation when entities are destroyed outside `DestroyOwnedSubtree`.
3. Generation/world-aware endpoint identity in stored relationship records.
4. A fully transactional owner reassignment contract with explicit failure guarantees.
5. Relationship metadata schemas, typed payloads, validation rules, and stable relationship IDs.
6. Query filters by label, endpoint type/component, metadata, or multiple relationship kinds.
7. Efficient adjacency indexes for high entity/edge counts; current operations scan a vector.
8. Incremental graph change events, revision numbers, observer registration, and change batches.
9. Undo/redo integration and command-level atomicity.
10. Cross-world transfer/remapping and safe cloning semantics.
11. Concurrency policy, read/write synchronization, and snapshot consistency.
12. Replication/network authority, deterministic conflict resolution, and late-join reconstruction.
13. Diagnostics, graph validation reports, metrics, profiling, and editor visualization.
14. Property-based, randomized, fuzz, stress, performance, and lifecycle integration tests.
15. Explicit error/result codes. Most current operations return only `bool`, which cannot explain why an operation failed.
16. Documented complexity limits, maximum graph sizes, and resource-exhaustion behavior.

## 4. Important correctness risks to resolve first

### 4.1 Entity identity and stale relationships

The World provides `EntityHandle{id, generation, world}`, while ERM records only `EntityId`. If an ID can be reused, an old relationship can accidentally refer to a different entity unless every lifecycle path reliably removes it. Adopt generation/world-aware endpoints or an equally strong identity contract.

### 4.2 External entity destruction

`DestroyOwnedSubtree` explicitly calls `RemoveAll`, but callers can destroy entities directly through `World::DestroyEntity`. The manager needs a guaranteed lifecycle cleanup/invalidation path. Do not rely only on query-time filtering: stale records can make graph validation and dependency ordering fail.

### 4.3 Owner reassignment atomicity

`SetOwner` removes the previous ownership edge before inserting the new one. Make reassignment a transaction: validate the complete proposed state first, then commit it atomically, or leave the original owner unchanged. Specify behavior for assigning the same owner and for all failure cases.

### 4.4 Relationship uniqueness

Current equality includes the label, so the same source/target/kind with different labels can be represented more than once. Decide and document the identity rule. Recommended default: unique edge key is (source handle, target handle, kind, stable relationship ID or explicitly defined channel); labels are descriptive metadata, not accidental identity.

### 4.5 Destruction semantics

Ownership cascade must be opt-in and policy-driven. A reference or dependency edge must never cause implicit destruction. Define policies such as `Detach`, `DestroyOwnedChildren`, `RejectIfReferenced`, and `NotifyOnly`, with clear ordering and rollback/failure behavior.

### 4.6 Lifetime and threading

The manager stores a non-owning `World*`. Document and enforce that World outlives the manager, or use an explicit registration/lifetime token. Define whether all graph mutation is confined to the world thread; if background reads are required, provide immutable snapshots or synchronization.

## 5. Target professional architecture

Keep one authoritative module. Internals may be split into focused files as complexity grows, but public contracts must remain cohesive and avoid duplicate ownership.

### Proposed source layout

```text
EntityRelationshipManager/
├── README.md
├── ENTITY_RELATIONSHIP_MANAGER_ARCHITECTURE.md
├── CMakeLists.txt                         # if consistent with level build conventions
├── include/GPlatform/Scene/Relationships/
│   ├── EntityRelationshipTypes.hpp        # handles, kinds, IDs, metadata, policies
│   ├── EntityRelationshipManager.hpp       # stable public facade
│   ├── EntityRelationshipQuery.hpp         # composable read queries
│   ├── EntityRelationshipResult.hpp       # errors/results/diagnostics
│   ├── EntityRelationshipEvents.hpp       # typed change events
│   └── EntityRelationshipSerialization.hpp# serialization contract
├── src/
│   ├── EntityRelationshipManager.cpp      # orchestration and transactions
│   ├── RelationshipGraphStorage.cpp       # edge/index storage
│   ├── RelationshipValidation.cpp         # invariants and graph validation
│   ├── RelationshipAlgorithms.cpp         # cycle and topological algorithms
│   ├── RelationshipLifecycle.cpp          # entity create/destroy/transfer hooks
│   └── RelationshipSerialization.cpp      # versioned persistence
├── tests/
│   ├── EntityRelationshipManagerTests.cpp
│   ├── RelationshipIdentityTests.cpp
│   ├── RelationshipLifecycleTests.cpp
│   ├── RelationshipSerializationTests.cpp
│   ├── RelationshipAlgorithmPropertyTests.cpp
│   ├── RelationshipStressTests.cpp
│   └── RelationshipPerformanceTests.cpp
├── docs/
│   ├── relationship-model.md
│   ├── invariants-and-lifecycle.md
│   ├── serialization-and-migrations.md
│   └── performance-and-threading.md
└── examples/
    └── scene-relationships-example.cpp
```

This is a **target layout**, not an instruction to create empty files. Add a file only when it owns implemented, compiled, tested behavior. Keep the current header-only implementation until the build system and module conventions justify a compiled split.

### Responsibility boundaries

- **ECSWorld:** entity identity, liveness, component storage, entity creation/destruction, transform hierarchy, and lifecycle source of truth.
- **EntityRelationshipManager:** semantic graph, edge invariants, queries, graph algorithms, relationship change notifications, persistence contract, and explicit relationship-aware destruction policies.
- **Scene serialization:** coordinates world and ERM snapshots in one versioned scene transaction; neither subsystem should silently serialize the other's state.
- **Editor/visualization:** consumes public queries/events and never owns a second graph.
- **Runtime systems:** request relationship operations through the public facade; they must not mutate internal storage.
- **Networking:** optional adapter above the core; transport concerns must not leak into the core graph model.

## 6. Relationship model and invariants

### 6.1 Typed edges

Every edge should have:

- Stable relationship ID.
- Source and target `EntityHandle` (or an equivalent generation/world-safe identity).
- Kind: Reference, Dependency, Ownership; extensible without changing old serialized meanings.
- Optional stable semantic type/key (for example `weapon.mount`, `scene.instance`).
- Versioned metadata payload with explicit schema.
- Creation/change revision and optional provenance.
- Clearly defined enabled/disabled or soft-invalid state only if real use cases require it.

Avoid arbitrary untyped key/value bags as the default. Prefer registered metadata schemas and validation.

### 6.2 Invariants

1. Both endpoints must be alive in the same World unless cross-world links are explicitly modeled as a separate relation.
2. Self-edges are rejected unless a future relationship type explicitly permits them.
3. Ownership is acyclic; each entity has at most one owner unless a separately named shared-ownership model is introduced.
4. Dependency is acyclic by default; if soft/order-independent dependencies are needed, model them explicitly.
5. References may be cyclic.
6. Edge uniqueness is deterministic and independent of display labels.
7. Every successful mutation increments graph revision exactly once and emits one coherent change record/batch.
8. Failed mutations leave the graph unchanged.
9. Destroyed/recycled entity handles cannot resurrect old edges.
10. Cascading destruction is explicit and policy-controlled.
11. Enumeration and deterministic algorithms use stable ordering.
12. Serialization rejects unsupported versions and invalid references instead of silently dropping data.

### 6.3 Semantics of dependency order

Document the direction precisely: if A depends on B, B must be emitted before A for initialization. Define reverse order for shutdown. Return a structured cycle report including at least one cycle path, rather than only `false`.

## 7. API design goals

Prefer result types that communicate success, error code, and context:

- `AddRelationship(...)`
- `RemoveRelationship(RelationshipId)`
- `ReassignOwner(...)`
- `GetRelationship(RelationshipId)`
- `QueryRelationships(QuerySpec)`
- `GetDependencies(entity)` / `GetDependents(entity)`
- `GetOwner(entity)` / `GetOwned(entity)`
- `BuildDependencyOrder(scope, direction)`
- `ValidateGraph(scope)`
- `DestroyWithPolicy(entity, policy)`
- `CreateSnapshot()` / `ApplySnapshot(...)`
- `GetRevision()` / `ReadChangesSince(revision)`

Use explicit result/error categories such as: invalid endpoint, stale handle, cross-world endpoint, duplicate relationship, ownership conflict, cycle detected, policy rejected, serialization version unsupported, and internal storage failure.

Do not expose mutable references to internal edge storage. Return values, stable views, or immutable snapshots.

## 8. Storage and performance strategy

Start with correctness and measure before optimizing.

- Maintain primary edge storage plus adjacency indexes: outgoing by source, incoming by target, and ownership lookup by owned entity.
- Use stable relationship IDs and deterministic iteration.
- Reserve capacity and avoid repeated full-vector scans on hot paths.
- Consider compact vectors/flat hash maps only after profiling representative workloads.
- Cache topological order only with revision-based invalidation and well-defined scope.
- Use iterative graph traversals to avoid recursion-stack failure on deep graphs.
- Add configurable limits and graceful errors for pathological graph sizes.
- Benchmark sparse and dense graphs, long chains, wide fan-out, many disconnected nodes, and frequent mutation workloads.

Do not prematurely introduce lock-free structures, distributed graph databases, or complex caching without measured evidence.

## 9. Lifecycle, transactions, and integration

1. Register the ERM with World lifecycle notifications or provide an explicit mandatory lifecycle coordinator.
2. On entity destruction, invalidate/remove all touching edges before the ID can be reused; preserve a coherent event order.
3. On entity duplication, require an explicit remapping policy: copy internal edges, skip external edges, preserve external references, or remap only selected kinds.
4. On cross-world transfer, remap both endpoints and validate the destination graph before committing.
5. For batch edits, validate against a staged graph and commit atomically.
6. Publish change events only after commit; listeners must never observe half-applied state.
7. Ensure undo/redo stores semantic operations or reversible snapshots, not pointers into mutable graph storage.
8. Define event ordering relative to `World::DestroyEntity`, component destruction, and scene serialization.

## 10. Persistence and compatibility

Provide a versioned serialized graph section separate from ECS components, but coordinated by the scene serializer.

Recommended fields:

- `schemaVersion`
- `worldIdentity` or scene-local identity mapping
- `graphRevision`
- `relationships[]` with stable relationship ID, kind, endpoint identity, semantic key, and validated metadata

Requirements:

- Deterministic output for identical graph state.
- Explicit migration functions for older versions.
- Validate endpoints and uniqueness during load.
- Two-phase load: parse/validate first, commit second.
- Configurable policy for missing endpoints; never silently invent entities.
- Round-trip tests, malformed-data tests, migration fixtures, and forward-version rejection tests.

## 11. Diagnostics and editor tooling

A professional editor integration should provide:

- Graph view with filters by relationship kind and semantic key.
- Entity inspector showing incoming/outgoing edges and owner.
- Cycle path visualization and one-click navigation to offending entities.
- Validation panel for stale endpoints, duplicate keys, ownership violations, dependency cycles, and missing metadata.
- Safe relationship creation/removal with confirmation for destructive policies.
- Search, grouping, and large-graph filtering.
- Read-only runtime graph inspection where mutation is unsafe.
- Export of a diagnostic graph snapshot for debugging.

The editor is a client of the ERM API, not a second relationship database.

## 12. Required test and quality matrix

| Area | Required cases |
|---|---|
| Identity | stale generation, wrong World, recycled ID, invalid handle |
| Basic graph | add/remove, duplicate key, labels, self-edge, parallel edge policy |
| Ownership | one owner, reassignment atomicity, deep tree, attempted cycle, detached child |
| Dependencies | direction, multiple prerequisites, cycle path, deterministic order, reverse shutdown order |
| References | cycles allowed, endpoint invalidation, external destruction |
| Lifecycle | direct World destruction, cascade policies, destruction event ordering |
| Transactions | failed batch leaves exact prior graph and revision unchanged |
| Serialization | round-trip, stable output, malformed input, migration, unsupported version |
| Duplication/transfer | internal/external edge policies, remapping collisions, rollback |
| Events | exactly-once commit notification, revision monotonicity, observer reentrancy |
| Scale | 10k/100k entities and representative edge counts where hardware permits |
| Robustness | randomized operation sequences, property tests, fuzzed serialized input |
| Performance | add/remove/query/cycle/order timings and memory per edge |
| Integration | World, scene save/load, editor, runtime consumers |

### Core properties to assert

- Every stored edge has valid endpoints.
- Ownership and dependency subgraphs remain acyclic.
- Every entity has at most one owner.
- Failed operations do not alter graph contents or revision.
- Topological order respects every dependency edge.
- Deterministic operations produce identical results for identical inputs.
- Destroying an entity cannot leave an edge that resolves to a later entity reusing its ID.
- Save/load preserves all supported relationship semantics.

## 13. Delivery roadmap — dependency ordered

### Phase 0 — Contract and correctness
- Freeze definitions of Reference, Dependency, Ownership, and transform hierarchy.
- Choose endpoint identity and edge uniqueness rules.
- Make owner reassignment atomic.
- Define lifecycle integration and destruction policies.
- Replace ambiguous boolean-only errors with structured results where compatible.

**Exit gate:** invariant tests pass; failed operations are proven non-mutating.

### Phase 1 — Lifecycle-safe graph core
- Integrate World entity lifecycle notifications/coordinator.
- Purge or invalidate edges on all entity destruction paths.
- Add generation/world validation.
- Add adjacency indexes and deterministic iteration.
- Add full graph validator and cycle-path diagnostics.

**Exit gate:** direct World destruction, ID reuse, and large/deep graph tests pass.

### Phase 2 — Persistence and transactions
- Add versioned serialization and migrations.
- Add atomic batch edits and snapshot application.
- Add clone/transfer remapping policies.
- Coordinate scene save/load without duplicating ECS ownership.

**Exit gate:** round-trip, migration, corruption, and rollback tests pass.

### Phase 3 — Runtime integration
- Publish stable events/revisions.
- Integrate dependency order with actual initialization/shutdown consumers.
- Integrate explicit ownership destruction policies with scene lifecycle.
- Add undo/redo command adapter.

**Exit gate:** at least one real runtime consumer uses the public API end-to-end; no UI-only integration.

### Phase 4 — Professional editor and diagnostics
- Add graph visualization and entity inspector.
- Add validation reports, cycle navigation, filtering, and snapshot export.
- Add safe editing commands and undo/redo.

**Exit gate:** editor reads and mutates the authoritative ERM and reflects runtime changes.

### Phase 5 — Scale, robustness, and release
- Property/fuzz/stress/performance tests.
- Profiling-driven optimization.
- API/serialization compatibility policy.
- Documentation, examples, migration notes, and release checklist.

**Exit gate:** measurable performance targets are met on declared reference hardware; all required quality gates are reported with evidence.

## 14. Suggested acceptance criteria for a production release

- No stale or cross-world relationship can resolve as a valid endpoint.
- All mutation APIs have explicit failure semantics and strong atomicity guarantees.
- Ownership and dependency invariants are enforced centrally.
- Entity destruction cleanup is guaranteed for every supported destruction path.
- Scene save/load preserves the graph with explicit schema versioning.
- Dependency ordering is deterministic and returns actionable cycle diagnostics.
- Runtime consumers and editor tools use this module's public API.
- Test matrix includes lifecycle, serialization, property, stress, and performance coverage.
- Public headers, module build target, and dependency direction follow Level 3 conventions.
- No placeholder, mock, or disconnected UI is described as implemented.
- Build, tests, runtime integration, and visual validation are reported separately and only when actually executed.

## 15. Implementation discipline and repository constraints

- The only authoritative repository is `https://github.com/melissaslimane2020/GPlatform`.
- All repository changes must be committed directly to `main`; do not create, switch to, merge from, or push to another branch.
- After pushing/committing a change, do not trigger, rerun, dispatch, or otherwise start GitHub Actions/workflows. The repository owner starts workflows manually.
- Inspect existing ownership and neighboring module conventions before adding files.
- Do not create duplicate authoritative implementations or move responsibility into ECSWorld.
- Do not claim implementation, integration, build success, tests, or visual/runtime validation unless each was actually completed and observed.
- Prefer small, reviewable, dependency-ordered changes with explicit compatibility notes.
- Keep this document updated when the actual implementation changes; mark each roadmap item as planned, in progress, implemented, integrated, and verified with evidence.

## 16. Source files inspected

- `EntityRelationshipManager/README.md`
- `EntityRelationshipManager/include/GPlatform/Scene/EntityRelationshipManager.hpp`
- `EntityRelationshipManager/tests/EntityRelationshipManagerTests.cpp`
- `ECSWorld/README.md`
- `ECSWorld/include/GPlatform/Scene/World.hpp`

**Assessment boundary:** this is a source-level review of the files listed above, not a complete repository-wide call-site audit, build, test run, runtime profile, or editor validation.
