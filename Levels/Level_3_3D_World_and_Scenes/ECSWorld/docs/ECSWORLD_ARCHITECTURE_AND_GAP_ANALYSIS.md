# ECSWorld — Official Architecture, Gap Analysis & Engineering Roadmap

> **Document type:** Architecture assessment and target-state specification  
> **System:** GPlatform — Level 3: 3D World and Scenes  
> **Canonical module:** `Levels/Level_3_3D_World_and_Scenes/ECSWorld/`  
> **Status:** Source-informed assessment and implementation plan; not a claim that planned capabilities already exist.  
> **Language:** Arabic-first engineering specification; API and architecture terms retain their standard English names.

---

## 1. Executive definition

ECSWorld is the authoritative runtime data model for the entities and component state that make up a GPlatform world. It must provide stable identity, lifecycle management, component storage, efficient queries, structural change tracking, and safe integration points for scene, hierarchy, transform, runtime, editor, persistence, streaming, and simulation systems.

ECSWorld is infrastructure, not a gameplay feature and not a second scene manager. It owns the **entity/component world core**. Systems that operate on the world must consume its public contracts rather than maintaining parallel entity registries or private copies of entity/component state.

The target is a production-grade, data-oriented ECS foundation with explicit correctness guarantees, measurable performance, deterministic behavior where required, safe mutation boundaries, versioned persistence contracts, and a test suite capable of detecting regressions.

### Non-negotiable ownership rules

1. This folder is the only authoritative implementation of the ECS World core.
2. Entity identity, generation validation, entity liveness, component pools, component membership, ECS queries, and ECS change-journal semantics belong here.
3. Entity-to-entity relationship graphs belong to the sibling `EntityRelationshipManager/` module.
4. Parent/child hierarchy, traversal, sibling ordering, and hierarchy-specific lifecycle belong to `WorldHierarchy/`, according to the Level 3 ownership map. ECSWorld must not silently become a second hierarchy manager.
5. Command target selection/resolution belongs to Level 11's `EntityTargetResolution/` module. ECSWorld exposes identity and liveness validation; it does not own command-target policy.
6. No duplicate ECS core, tests, or authoritative documentation may be maintained in another level or legacy folder.
7. Level dependencies remain acyclic: Level 3 may consume Levels 1–2 and documented same-level contracts; lower levels must never depend on Level 3.
8. All new ECSWorld-owned files must remain under this module. Cross-module integrations use public APIs and documented events/contracts.

---

## 2. Verified current contents and observed implementation

This section describes the repository files inspected for this assessment. It is intentionally limited to what was visible in the current `main` source; it does not infer that every consumer is migrated or that the project has been built.

### 2.1 Module documentation

- `README.md` declares ECSWorld the single source of truth for entity identity/lifecycle, component reflection/lifecycle, sparse-set pools, queries, and the ordered world-change journal.
- The README explicitly assigns entity relationship graph management to `EntityRelationshipManager/`.
- The README assigns command target selection/resolution to Level 11 `EntityTargetResolution/`.
- The README states that the current core is implemented in `World.hpp` and `World.cpp`, while warning that relocation does not prove all consumers were migrated or that the project builds.

### 2.2 Public API / implementation files

| File | Observed responsibility |
|---|---|
| `include/GPlatform/Scene/World.hpp` | Main public API and a large amount of template implementation: entity handles, component pools, query helpers, component APIs, events, change records, and reflection/property metadata. |
| `src/Scene/World.cpp` | Non-template world lifecycle implementation: world ID allocation, move operations, entity creation/destruction, hierarchy-adjacent operations currently exposed by World, handle validation, and component-copy paths. |
| `include/GPlatform/Scene/ComponentReflection.hpp` | A path exists in the repository. Its exact independent API/ownership and relation to the reflection definitions in `World.hpp` must be reconciled during the file-level inventory before refactoring. |

### 2.3 Capabilities visible in the current source

- 64-bit `EntityId`.
- `EntityHandle` containing entity ID, generation, and world ID.
- World-scoped handle validation, stale-handle rejection, and generation-aware identity.
- Entity create/destroy/find operations, entity names, and enabled state.
- Typed component pools implemented as sparse lookup plus dense entity/value arrays.
- Add, get, has, update, remove, reserve, and count operations for typed components.
- Component lifecycle events and generic component-changed notifications.
- Entity create/update/destroy events.
- An `ActorKindComponent` classification path and actor-specific events.
- Runtime-composable queries with required/excluded component types and predicates.
- Archetype-signature bookkeeping and archetype-aware iteration helpers.
- Ordered world-change records with sequence numbers, read cursors, batches, and acknowledgement.
- Entity/component copying and component replacement helpers.
- Component type introspection used by serializers to detect unregistered component types.
- Property metadata/value validation facilities, including allowed values, string length limits, and numeric bounds.
- Entity parent/child and sibling-order methods are currently present in `World`; this is a responsibility-boundary concern because Level 3 separately identifies `WorldHierarchy/` as the owner of hierarchy operations.

### 2.4 What this inventory does not prove

- It does not prove all consumers use the canonical ECSWorld public API.
- It does not prove the module builds on Windows/MSVC or passes tests.
- It does not prove query/archetype behavior is correct under all mutation sequences.
- It does not prove thread safety, deterministic replay, rollback, replication, or production-scale performance.
- It does not prove the component reflection header is cleanly separated from the large World header.
- It does not prove that the current tests cover the failure cases listed below.

---

## 3. Current architecture assessment

### Strengths worth preserving

1. **World-scoped generation handles:** substantially safer than exposing raw IDs alone and useful for detecting stale references.
2. **Dense component storage:** the sparse-set layout avoids per-component heap objects and supports contiguous iteration.
3. **Typed component API:** compile-time component access is a useful foundation for an engine-facing API.
4. **Lifecycle/change signals:** editor, persistence, and runtime consumers can react to world changes without repeatedly diffing the entire world.
5. **Archetype signatures:** the code already tracks component compositions and can evolve toward efficient cached query execution.
6. **Explicit ownership documentation:** the module already states that it is the canonical home for ECS core behavior.

### Important architectural risks and gaps visible from source

| Area | Assessment | Why it matters |
|---|---|---|
| Header cohesion | `World.hpp` combines world lifecycle, storage templates, query implementation, actor/audio data, events, and reflection/property validation. | Large compile surface, difficult independent testing, unclear ownership, and costly future API changes. |
| Query/archetype semantics | Query matching uses binary search over component signatures. | The signature sort/uniqueness invariant must be guaranteed at every update and tested; otherwise query results can be incorrect. |
| Query mutation safety | `ForEach` documents that structural mutation/destruction during iteration is forbidden. | A comment is not a runtime safety mechanism. Add explicit iteration guards and deferred structural commands. |
| Sparse index growth | Sparse component pools resize their sparse vector up to the numeric entity ID. | Large externally requested IDs can cause disproportionate memory allocation. Prefer a bounded/index-mapped strategy or validate ID allocation policy. |
| Change journal acknowledgement | The journal exposes one global destructive acknowledgement operation while the comments describe independent readers/cursors. | One consumer can discard records another consumer has not read. Track registered consumer cursors or use non-destructive retention with bounded compaction. |
| Component mutation | Public mutable component pointers permit changes without an automatic change record. | Consumers can miss dirty state unless every caller remembers to notify. Prefer write guards/edit views or make unmanaged mutation an explicit low-level escape hatch. |
| Exception safety | Component replacement clears destination components before copying replacements. | An exception during later copying may leave a partially replaced entity. Provide staged copy plus atomic commit/rollback. |
| Thread ownership | No complete owner-thread contract, synchronization model, or scheduler access declaration is established by the inspected public API. | Concurrent structural mutation can invalidate pools, entity arrays, and query iteration. Define a strict threading model before adding parallel execution. |
| Component registration | Type identity is based on runtime type information in the current implementation. | Persistence, plugins, hot reload, and cross-build compatibility need stable registered component IDs and schema versions, not compiler-specific type identity. |
| World move semantics | Moving a world preserves its world ID for the moved-to object and resets the source. | This is a deliberate identity contract that needs explicit tests for handles, event bus ownership, observers, and external references after move. |
| Hierarchy ownership | Hierarchy methods remain exposed by `World` while `WorldHierarchy/` is declared the owner. | The API must be split or explicitly delegated; two owners will create divergent validation and lifecycle rules. |
| Specialized domain components | Audio and actor-specific data/events are embedded in the ECS core header. | Domain-specific components should be registered by their owning systems, not hardwired into the generic ECS kernel. |

---

## 4. Target-state architecture

### 4.1 Recommended storage strategy

Adopt a **hybrid storage architecture** behind one stable ECS API:

- **Sparse-set pools** for components with frequent add/remove operations, optional data, editor metadata, tags, and components whose addresses should remain stable only under explicitly documented rules.
- **Archetype tables/chunks (SoA)** for high-volume simulation components that are commonly queried and updated together, such as transforms, velocity, visibility, and simulation state.
- A common entity identity and query facade so callers do not depend directly on the storage implementation.
- Per-component storage policy chosen at registration time and documented with address-stability, iteration, and mutation guarantees.

Do not convert every component to archetypes merely because archetypes can provide excellent iteration locality. The trade-off is real: archetypes improve contiguous multi-component iteration but structural changes migrate rows; sparse sets make component membership changes simpler but multi-component joins can require lookups. Benchmark representative GPlatform workloads before selecting defaults.

### 4.2 Logical layers

1. **Identity layer:** entity IDs, generations, world identity, handle validation, free-list/reuse policy.
2. **Registry layer:** component registration, stable component IDs, metadata, schema versions, traits, storage policies.
3. **Storage layer:** sparse pools, archetype tables/chunks, entity-to-storage location maps, allocation and compaction.
4. **Structural mutation layer:** create/destroy/add/remove/replace, command buffers, mutation barriers, transactions.
5. **Query layer:** typed queries, filters, cached query plans, change filters, query invalidation.
6. **System execution layer:** system descriptors, read/write access declarations, dependency graph, deterministic ordering, job scheduling integration.
7. **Observation layer:** lifecycle events, change journal, consumer cursors, diagnostics, profiler hooks.
8. **Persistence boundary:** stable component IDs, serializers/codecs, schema migration hooks, snapshot-safe iteration. Actual scene-file persistence remains owned by the appropriate Level 3 persistence modules.
9. **Integration boundary:** public contracts for SceneManager, WorldHierarchy, TransformSystem, SystemScheduler, EntityRelationshipManager, editor, streaming, and runtime consumers.

### 4.3 Suggested module file layout

The following is the target layout, not a claim that these files already exist. Add files incrementally only when the corresponding responsibility is implemented and tested.

```text
ECSWorld/
├── README.md
├── CMakeLists.txt
├── include/GPlatform/Scene/ECS/
│   ├── EntityId.hpp
│   ├── EntityHandle.hpp
│   ├── WorldIdentity.hpp
│   ├── ComponentId.hpp
│   ├── ComponentTraits.hpp
│   ├── ComponentDescriptor.hpp
│   ├── ComponentRegistry.hpp
│   ├── World.hpp
│   ├── WorldView.hpp
│   ├── WorldReadView.hpp
│   ├── WorldWriteView.hpp
│   ├── EntityQuery.hpp
│   ├── QueryDescriptor.hpp
│   ├── QueryCache.hpp
│   ├── StructuralCommandBuffer.hpp
│   ├── WorldChangeJournal.hpp
│   ├── WorldObserver.hpp
│   ├── WorldDiagnostics.hpp
│   ├── WorldValidation.hpp
│   └── SerializationContracts.hpp
├── src/
│   ├── EntityIdentity.cpp
│   ├── ComponentRegistry.cpp
│   ├── World.cpp
│   ├── WorldChangeJournal.cpp
│   ├── QueryCache.cpp
│   ├── WorldValidation.cpp
│   └── diagnostics/
├── storage/
│   ├── SparseSetPool.hpp
│   ├── Archetype.hpp
│   ├── ArchetypeTable.hpp
│   ├── ArchetypeChunk.hpp
│   ├── ComponentColumn.hpp
│   ├── EntityLocation.hpp
│   ├── StoragePolicy.hpp
│   └── StorageMigration.cpp
├── execution/
│   ├── SystemDescriptor.hpp
│   ├── SystemAccess.hpp
│   ├── SystemDependencyGraph.hpp
│   └── SystemExecutionContract.hpp
├── tests/
│   ├── unit/
│   ├── property/
│   ├── integration/
│   ├── stress/
│   ├── performance/
│   └── fixtures/
├── benchmarks/
│   ├── EntityLifecycleBenchmarks.cpp
│   ├── ComponentStorageBenchmarks.cpp
│   ├── QueryBenchmarks.cpp
│   └── StructuralMutationBenchmarks.cpp
└── docs/
    ├── ECSWORLD_ARCHITECTURE_AND_GAP_ANALYSIS.md
    ├── API_CONTRACTS.md
    ├── STORAGE_AND_PERFORMANCE.md
    ├── THREADING_AND_MUTATION.md
    ├── COMPONENT_REGISTRATION.md
    ├── INVARIANTS_AND_VALIDATION.md
    ├── PERSISTENCE_COMPATIBILITY.md
    └── MIGRATION_GUIDE.md
```

**Placement rule:** keep only ECSWorld-owned implementation in this module. Do not move hierarchy, relationship graph, command-target resolution, scene serialization, or generic job/event infrastructure into ECSWorld.

---

## 5. Required functional specification

### 5.1 Entity identity and lifecycle

- World-scoped handles must reject stale, destroyed, foreign-world, and generation-mismatched references.
- Define ID allocation, reuse, overflow, import, clone, and world-reset semantics.
- Define whether IDs are monotonic, recycled, or allocated from a free list; make the policy explicit and test it.
- Provide bulk creation/destruction APIs with well-defined partial-failure behavior.
- Destruction must clean all component storage and publish a documented event order.
- Handle validity must not depend on an entity's current dense-array index.
- Expose read-only identity views to systems that do not need structural authority.

### 5.2 Component registry and lifecycle

- Register every component with a stable engine-level ComponentId, canonical name, schema version, storage policy, alignment/size metadata, and optional lifecycle hooks.
- Support compile-time typed access while keeping runtime reflection metadata separate.
- Define tag/zero-sized, transient, persistent, replicated, editor-only, and internal component traits.
- Define component construction, move, destruction, clone, serialization, and migration requirements.
- Reject duplicate IDs/names and incompatible registration deterministically.
- Avoid using `std::type_index` as the persistent identity of a component.
- Domain components (audio, actor, rendering, physics, animation) should be registered by their owning systems.

### 5.3 Storage and memory

- Preserve a sparse-set backend and add an archetype/chunk backend behind common interfaces.
- Use aligned allocation and explicit lifetime management for non-trivial component types.
- Define pointer/reference invalidation rules for every storage policy.
- Add reserve, shrink/compact, capacity, fragmentation, and memory-usage diagnostics.
- Prevent pathological allocation from huge requested entity IDs.
- Handle allocation failures without corrupting sparse/dense indices.
- Test move-only, non-trivial, over-aligned, and exception-throwing component types.
- Consider paged sparse indices or an ID-to-slot indirection table to avoid memory proportional to the largest entity ID.

### 5.4 Queries

- Typed required/optional/excluded component filters.
- Runtime query descriptors where editor tooling needs dynamic component selection.
- Cached matching archetypes/tables with invalidation when the component registry or world structure changes.
- Query change filters: Added, Changed, Removed, and explicit dirty/version tracking.
- Deterministic iteration mode for replay, tests, and reproducible simulation.
- Read-only and mutable query views with declared component access.
- Explicit behavior for nested queries and structural changes during iteration.
- Query statistics: matched archetypes, visited entities, rows skipped, cache hits/misses, and elapsed time.
- Property tests that compare query output against a simple reference implementation.

### 5.5 Structural mutation and transactions

- Add a deferred command buffer for structural changes during system iteration.
- Apply commands only at explicit synchronization/commit points.
- Define conflict rules for duplicate commands, create-then-destroy, remove-then-add, and commands targeting stale handles.
- Support preflight validation and deterministic command ordering.
- Provide atomic batch operations where required.
- Implement staged component replacement: construct and validate the new state before publishing it; commit atomically or leave the old state unchanged.
- Define callback/event behavior when a command fails or is cancelled.

### 5.6 Change tracking and observers

- Replace the single globally destructive acknowledgement model with registered consumer cursors or a retention policy that cannot silently discard unread changes.
- Track consumer identity, last acknowledged sequence, lag, and resynchronization requirement.
- Define journal capacity, backpressure, overflow behavior, and compaction.
- Distinguish structural changes from component value changes.
- Ensure direct mutable access cannot silently bypass change tracking; provide write scopes, explicit dirty marking, or documented unsafe access.
- Event delivery must define ordering, reentrancy, exception handling, and whether observers can mutate the world.
- Support full-resync requests when a consumer's cursor falls behind retained history.

### 5.7 Threading and scheduler integration

- Start with a strict **single owner thread for structural world mutation**.
- Worker threads may read immutable snapshots or execute jobs over explicitly partitioned component ranges.
- Systems declare Read/Write access to component types and resources.
- Build a dependency graph from access conflicts; read/read may run concurrently, write conflicts must be ordered.
- Structural commands from workers are queued and committed at defined barriers.
- Never imply thread safety merely because an ID allocator or event queue uses atomics.
- Define shutdown, cancellation, world destruction, and job-drain semantics.
- Integrate with Level 3 `SystemScheduler/` through a narrow public execution contract; do not duplicate the scheduler.

### 5.8 Determinism, replay, and networking readiness

- Define stable iteration/order mode and stable component registration IDs.
- Define deterministic command ordering and event sequencing.
- Add world snapshot hashing and invariant checks for replay tests.
- Keep network replication/rollback as a later integration, not a premature dependency of the ECS kernel.
- Provide the primitives needed by future replication: stable entity identity policy, component schema versions, dirty/change versions, deterministic command logs, and serialization contracts.
- Document which component types are transient or excluded from snapshots.

### 5.9 Diagnostics and observability

Expose a read-only diagnostics snapshot with:
- live entity count and peak count;
- registered component count;
- per-component count/capacity/bytes;
- sparse-set and archetype counts;
- archetype population histogram;
- query cache hit/miss counts;
- structural command queue depth and rejected command count;
- journal length, oldest/newest sequence, and lagging consumers;
- allocation/compaction counters;
- invariant validation failures;
- per-system query/iteration timing where supplied by the scheduler.

Diagnostics must not mutate the world and should be cheap to disable in release builds.

---

## 6. Correctness invariants that must be executable

Implement a `ValidateWorld()`/debug validation path and test these invariants:

1. Every live entity has exactly one valid identity record and one valid storage location where applicable.
2. No destroyed entity is present in any component pool, archetype, or query result.
3. Every sparse index points to the correct dense row; every dense row maps back to the same entity.
4. Dense entity/value arrays have equal sizes.
5. Every entity's archetype signature equals the set of component types actually attached to it.
6. Archetype signatures are canonical: sorted, unique, and stable.
7. Every entity appears in exactly one archetype membership list if archetype tracking is enabled.
8. Entity handles from another world or an old generation are always rejected.
9. Component lifecycle records refer to the correct entity generation and component ID.
10. Change sequence numbers are strictly increasing and never silently wrap.
11. Acknowledging one consumer cannot discard changes needed by another registered consumer.
12. Structural mutation cannot invalidate active query iteration without an explicit safe mechanism.
13. A failed transaction leaves the original world state unchanged.
14. Entity destruction leaves no component or ECS-owned reference behind.
15. World move/reset semantics preserve the documented identity guarantees.
16. Component registration IDs and serialized schemas are stable across process runs and compiler versions.

---

## 7. Test and benchmark programme

### Unit tests

- Entity creation, lookup, destruction, duplicate requested IDs, ID overflow, generation overflow.
- Same-world, foreign-world, stale, and post-destruction handles.
- World move construction/assignment and source-world reset behavior.
- Sparse pool insert/update/remove/swap-erase/reserve/large-ID handling.
- Non-trivial, move-only, over-aligned, and throwing component types.
- Component registration duplicate and schema compatibility checks.
- Query required/excluded/predicate/empty/contradictory filters.
- Archetype canonicalization and migration after add/remove.
- Parent/hierarchy behavior only through the owning WorldHierarchy contract.
- Journal cursors, bounded reads, multiple consumers, acknowledgement, overflow, and resync.
- Component event order and observer reentrancy policy.
- Transaction rollback and strong exception-safety behavior.

### Property-based tests

Generate random operation sequences (create, add, update, remove, query, destroy, clone, move) and compare results to a deliberately simple reference ECS model. After every operation, run the invariant validator.

### Integration tests

- ECSWorld + WorldHierarchy: hierarchy API uses canonical entity handles and cannot create dangling endpoints.
- ECSWorld + EntityRelationshipManager: relationship endpoints are validated through ECSWorld without duplicating identity ownership.
- ECSWorld + TransformSystem: transform components and dirty propagation follow the declared ownership boundary.
- ECSWorld + SystemScheduler: access declarations, ordering, mutation barriers, and cancellation are respected.
- ECSWorld + SceneManager/persistence: registered component codecs round-trip and unknown required components fail visibly.
- ECSWorld + world streaming: unload/load commits occur at safe points and invalidate stale handles predictably.
- ECSWorld + editor/inspector: reflection metadata is read safely and edits use tracked mutation paths.

### Stress and performance tests

Benchmark at multiple entity counts (for example 1K, 10K, 100K, and 1M where hardware permits):
- create/destroy throughput;
- component add/remove/update;
- one-, two-, and multi-component iteration;
- archetype migration frequency/cost;
- query cold/hot cache performance;
- change-journal production/consumption;
- memory per entity and per component;
- worst-case sparse-ID allocation;
- concurrent read jobs plus owner-thread command commits.

Record compiler, build mode, CPU, memory, entity/component distributions, warm-up, sample count, median, p95, and p99. Do not publish performance claims without reproducible benchmark output. Compare sparse-set, archetype, and hybrid strategies on GPlatform-like workloads.

---

## 8. Prioritized implementation roadmap

### P0 — Correctness and ownership (must precede advanced optimization)

1. Freeze and document the public EntityId/EntityHandle contract.
2. Audit every use of World hierarchy methods and move hierarchy ownership to `WorldHierarchy/` without creating duplicate behavior.
3. Resolve the Level 3 README ownership inconsistency: its current bullet says ECSWorld owns entity-target resolution, while ECSWorld README assigns target resolution to Level 11. The authoritative contract should state that ECSWorld validates entity identity/liveness and Level 11 owns target-selection/resolution policy.
4. Verify canonical component signature sorting/uniqueness and add invariant tests.
5. Fix journal acknowledgement semantics for multiple consumers.
6. Make component replacement strongly exception-safe.
7. Add safe deferred structural mutation and explicit iteration guards.
8. Define owner-thread mutation policy and document all thread-safety guarantees.
9. Audit all consumers and remove duplicate entity/component registries.

### P1 — Clean module boundaries and API quality

1. Split the monolithic World header into identity, registry, storage, query, journal, and reflection contracts.
2. Move actor/audio domain-specific component definitions to their owning Level 3/other domain modules.
3. Separate reflection/property metadata from World lifecycle implementation.
4. Add stable ComponentId registration and schema versioning.
5. Add read/write views and explicit mutation/dirty tracking.
6. Publish a small, stable public API and hide storage internals.

### P2 — Performance architecture

1. Add cached query plans and change filters.
2. Add archetype tables/chunks for measured high-throughput workloads.
3. Retain sparse-set storage where dynamic membership or address guarantees make it appropriate.
4. Add allocator, fragmentation, and memory diagnostics.
5. Add benchmarks and establish baselines before optimization.
6. Integrate SIMD/job execution only where measurements justify it.

### P3 — Production integrations

1. Complete contracts with WorldHierarchy, EntityRelationshipManager, TransformSystem, and SystemScheduler.
2. Complete serializer registration/migration contracts with scene persistence owners.
3. Integrate editor inspection and mutation without raw untracked writes.
4. Integrate streaming and async scene activation at explicit world commit barriers.
5. Add deterministic snapshots/hashes and replay-oriented validation.

### P4 — Advanced capabilities (only after core stability)

- Optional rollback/replay support.
- Replication-ready change streams.
- Hot-reload-safe component registration policy.
- Optional plugin-defined component schemas with lifetime-safe registration/unregistration.
- Multi-world simulation and isolated preview worlds.
- Advanced query planning and adaptive storage policies.

---

## 9. Acceptance gates — what “professional and complete” means

Do not mark ECSWorld complete because the files exist or the API compiles. Completion requires evidence for every gate:

| Gate | Required evidence |
|---|---|
| Ownership | One canonical implementation; no duplicate core; clear boundaries with Level 11, WorldHierarchy, and EntityRelationshipManager. |
| API | Public contracts documented; storage details hidden; stable identity and component registration rules. |
| Correctness | All unit/property/invariant tests pass on supported toolchains. |
| Safety | Exception-safety, stale-handle, mutation-barrier, and multi-consumer journal tests pass. |
| Concurrency | Documented owner-thread model and scheduler integration tests; no unsupported thread-safety claims. |
| Persistence | Stable component IDs/schema versions and compatibility tests with owning persistence modules. |
| Performance | Reproducible benchmarks and measured targets; no unsupported speed claims. |
| Diagnostics | Read-only world/storage/query/journal metrics and actionable validation failures. |
| Integration | Real consumers use ECSWorld public APIs; no disconnected or placeholder integration. |
| Documentation | API, invariants, threading, storage trade-offs, migration, and test instructions kept current. |

---

## 10. Recommended engineering decisions

1. **Do not rewrite the entire ECS in one step.** Stabilize correctness and ownership first, then refactor behind compatibility-preserving APIs.
2. **Use a hybrid sparse-set/archetype design.** Select storage by component workload and measured results, not ideology.
3. **Keep structural mutation at explicit safe points.** This is the foundation for safe queries, parallel jobs, and deterministic execution.
4. **Make component registration explicit and stable.** Runtime type identity is useful for local dispatch but must not become a serialized ABI.
5. **Make every important invariant executable.** A debug validator plus property-based tests catches corruption earlier than integration failures.
6. **Treat event delivery and change tracking as separate contracts.** Events are notifications; a journal is a recoverable sequence. Do not let one consumer's acknowledgement erase another consumer's history.
7. **Keep domain features outside the generic kernel.** Audio, actors, rendering, physics, animation, and editor metadata should register with ECSWorld through stable contracts.
8. **Optimize only after profiling.** Establish representative GPlatform benchmarks before changing storage defaults or adding complex scheduling.
9. **Preserve Level architecture.** ECSWorld is a Level 3 module, not a repository-wide dumping ground.
10. **Never report an unverified state as implemented.** Each roadmap item must be labelled Planned, In Progress, Implemented, Integrated, and Verified separately.

---

## 11. Repository audit tasks still required

The source inspection for this document covered the module README, Level 3 README, root README, and the principal World header/implementation. Before implementation begins, perform a complete repository-wide audit for:

- every include/import of `GPlatform/Scene/World.hpp`;
- all direct uses of `EntityId`, `EntityHandle`, `GetComponent`, `AddComponent`, `RemoveComponent`, `ForEach`, `Query`, and change-journal APIs;
- every duplicate entity registry, component pool, entity handle, component reflection type, or world-change stream outside ECSWorld;
- all CMake target definitions and test registrations;
- every ECSWorld test and its actual coverage;
- every consumer that currently relies on World hierarchy methods;
- all serializers that enumerate registered component types;
- all systems that mutate component pointers without a tracked update path.

Record each result in a consumer/migration matrix: consumer, current API, required API, owner module, compatibility impact, migration status, and verification evidence.

---

## 12. External design references

These references inform the architecture trade-offs; they are not claims that GPlatform already implements the referenced features.

- Flecs ECS FAQ — distinctions between archetype, sparse-set, bitset, and reactive ECS; component/system design and multithreading considerations: https://www.flecs.dev/ecs-faq/
- Unity DOTS ECS architecture — archetypes/chunks, contiguous component data, explicit read/write access, and job scheduling: https://unity.com/blog/engine-platform/on-dots-entity-component-system
- Unity ECS concepts — separation of entity identity, component data, system behavior, and archetype queries: https://docs.unity.cn/Packages/com.unity.entities%400.1/manual/ecs_core.html
- The Essence of Entity Component System (ACM SAC 2026) — formal semantics, archetype organization, structural mutations, and correctness reasoning: https://boyang.cs.uwm.edu/publication/sac2026_ECS.pdf

---

## 13. Final engineering verdict

The current ECSWorld is a meaningful foundation: it already contains world-scoped generation handles, typed sparse-set pools, component lifecycle events, query/archetype bookkeeping, and a sequenced change journal. It is not accurate to describe it as a finished, high-end ECS runtime yet.

The highest-value next step is **not adding dozens of advanced features immediately**. It is to close the correctness and ownership gaps: hierarchy boundary, target-resolution documentation conflict, canonical archetype invariants, multi-consumer journal retention, exception-safe replacement, deferred structural mutation, stable component registration, and a clear threading contract.

Once those foundations are verified, the hybrid storage/query/scheduler roadmap can evolve ECSWorld into a scalable, maintainable, production-grade world core without creating competing implementations elsewhere in GPlatform.
