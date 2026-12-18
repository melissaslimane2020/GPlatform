# Scene Reference Management — Professional Architecture, Gap Analysis & Delivery Blueprint

> **System:** GPlatform System 27 — Scene Reference Management  
> **Level:** Level 3 — 3D World and Scenes  
> **Canonical owner:** `Levels/Level_3_3D_World_and_Scenes/SceneReferenceManagement/`  
> **Review baseline:** `main` at `6018747db19820b21693a6ab84764aa64a6e8c1d`  
> **Document status:** Architecture assessment and implementation blueprint; this document does not claim that proposed capabilities are implemented.

---

## 1. Executive assessment

Scene Reference Management is the authoritative service for expressing and maintaining relationships between entities that may live in different scenes or scene instances. It should provide stable identity, safe resolution, explicit lifetime semantics, deletion policy, persistence, diagnostics, and predictable behavior during scene loading, unloading, replacement, streaming, save/load, and runtime transitions.

The current implementation is a useful **in-memory foundation**: it models directed references, validates both endpoints through a World resolver, distinguishes weak and strong references, rejects duplicate logical links, supports lookup and incoming/outgoing queries, detects stale references, prunes unresolved links, and offers a managed deletion path that respects live strong incoming references.

It is **not yet a complete production reference subsystem**. The existing documentation explicitly states that references are not serialized in the `.gscene` format and that automatic entity-destruction hooks are not integrated. The current implementation also lacks a defined concurrency contract, indexed lookup, durable identity guarantees across reloads, versioned persistence, structured diagnostics, transaction semantics, and comprehensive integration/scale testing.

### Overall maturity

| Area | Observed status | Assessment |
|---|---|---|
| Cross-scene reference model | Implemented | Useful core model |
| Strong / weak semantics | Implemented | Basic deletion policy exists |
| Endpoint resolution | Implemented | Resolver-based, runtime-only |
| Duplicate prevention | Implemented | Logical duplicate check is linear |
| Incoming / outgoing queries | Implemented | Linear scans |
| Stale validation / pruning | Implemented | Explicit calls; no lifecycle event integration |
| Managed entity destruction | Implemented | Only safe when callers use this path |
| Scene lifecycle integration | Partial | Resolver depends on Scene Manager; lifecycle policy is not complete |
| Persistence / reload restoration | Not implemented | Explicitly documented gap |
| Automatic ECS destruction hooks | Not implemented | Direct World destruction can bypass reference policy |
| Thread safety / async loading | Not specified | Must be designed before concurrent use |
| Scalability / indexing | Not implemented | Vector scans are O(n) |
| Production diagnostics / observability | Partial | Error strings and validation IDs only |
| Advanced test coverage | Partial | A focused executable test exists; broader suites are needed |

**Important:** this is a source-level assessment of the files inspected on the stated baseline. It is not a claim that the complete repository was built, benchmarked, or runtime-verified.

---

## 2. What the system currently contains

### 2.1 Public data model

The current public header is:

`include/GPlatform/Scene/SceneReferenceManager.hpp`

It defines:

- `SceneReferenceStrength`: `Weak` and `Strong`.
- `SceneEntityReference`: reference ID, source scene/entity IDs, target scene/entity IDs, strength, and a purpose string.
- `SceneReferenceValidation`: count of valid references and IDs of unresolved references.
- `SceneReferenceManager`: the service that owns the in-memory collection and performs operations.

The service uses `Core::NewGuid()` to create reference IDs. Entity identity is represented by `EntityId`; scene identity is represented by strings supplied by the hosting scene system.

### 2.2 Current operations

The inspected header provides:

| Operation | Current behavior |
|---|---|
| `SetWorldResolver` | Injects a callback that resolves a scene ID to a `World*`. |
| `Add` | Validates IDs and both live endpoints, rejects an equivalent source/target/purpose tuple, then inserts a reference. |
| `Remove` | Removes a reference by reference ID. |
| `RemoveAllFrom` | Removes outgoing references for an entity. |
| `RemoveAllTo` | Removes incoming references for an entity. |
| `CanDeleteTarget` | Rejects deletion when a resolvable strong incoming reference exists. |
| `DestroyEntity` | Checks strong-reference blockers, destroys through the resolved World, then removes edges touching the entity. |
| `Resolve` | Checks that both endpoint entities can currently be found. |
| `Find` | Finds one reference by ID. |
| `Incoming` / `Outgoing` | Returns copies of matching references. |
| `ValidateAll` | Reports unresolved reference IDs and valid count. |
| `PruneUnresolved` | Removes references whose endpoints no longer resolve. |
| `All` / `Size` | Exposes the current collection and its size. |

### 2.3 Current dependencies and ownership

The intended ownership boundaries are sound and must be preserved:

- **SceneReferenceManagement** owns reference semantics and reference records.
- **SceneManager** owns scene registration, active-scene knowledge, and scene/instance lookup. It supplies the World resolver and may consume the reference service.
- **ECSWorld** owns entity identity and actual World/entity operations.
- **SceneInstancing** owns scene instance creation and lifetime.
- **Scene persistence systems** own scene document and file lifecycle; this module must provide a versioned reference serialization contract rather than becoming a second scene-file owner.

This module must not own Scene objects, World objects, entity storage, or scene instantiation.

### 2.4 Existing tests

The current test file is:

`tests/SceneReferenceManagementTests.cpp`

The inspected test covers:

- Creating references across two Worlds.
- Strong and weak reference creation.
- Rejecting a missing source scene.
- Incoming and outgoing queries.
- Strong-reference deletion blocking.
- Validation of live endpoints.
- Detecting a stale source after direct World destruction.
- Pruning unresolved references.
- Removing references.
- Using the manager's managed deletion path.

This is a useful baseline, but it is not sufficient evidence for production readiness, concurrency safety, persistence correctness, or large-world performance.

---

## 3. Critical gaps and risks

The following are design and implementation gaps identified from the inspected public header, tests, and existing documentation. Items marked **verify repository-wide** require a broader implementation search before concluding that no other subsystem already provides the capability.

### P0 — Correctness and data integrity

1. **Persistence is absent from this module's current contract.** References disappear when the process or in-memory manager is recreated. The existing system documentation confirms that references are not yet part of `.gscene` serialization.
2. **Entity ID reuse is not guarded by a generation/version token in the reference record.** If an entity ID can be reused within a World, an old reference could resolve to a different entity. Confirm ECSWorld's identity guarantees before choosing the final representation.
3. **Scene IDs need a formal identity contract.** A scene asset ID, a loaded scene ID, and a particular scene-instance ID are not interchangeable. References must explicitly identify the intended scope.
4. **Destruction can bypass the reference policy.** Callers can invoke `World::DestroyEntity` directly. The current test deliberately does so to demonstrate stale detection. Strong-reference protection is therefore not globally enforced.
5. **Scene unload and target disappearance are underspecified.** The system needs explicit policies for unload, permanent deletion, streaming eviction, temporary unavailability, and reload.
6. **Mutation is not transactional across all participating systems.** Reference insertion, entity destruction, scene replacement, and persistence operations need defined failure and rollback behavior.
7. **Strong-reference semantics are underspecified for stale sources.** The current deletion check considers a strong link protective only when the whole reference resolves. The intended policy for an invalid source but still-live target must be explicit.

### P1 — Architecture, scale, and reliability

1. **All operations scan a vector.** Add duplicate detection, Find, Incoming, Outgoing, Remove, deletion checks, validation, and pruning are O(n) in the number of references.
2. **No thread-safety contract exists.** Concurrent scene streaming, asynchronous loading, editor changes, and runtime queries could race with vector mutations or resolver changes.
3. **Resolver lifetime and re-entrancy are not specified.** The callback may outlive assumptions about Scene Manager state. Calling it repeatedly also makes one operation vulnerable to observing inconsistent scene state if the world changes mid-operation.
4. **No explicit batch API exists.** Bulk scene unload, import, remapping, restore, and mass entity deletion need efficient batch operations.
5. **No typed error model exists.** Most failures are represented by a boolean plus optional string, making automated recovery and editor diagnostics difficult.
6. **No formal reference update/retarget operation exists.** Callers must remove and re-add, which can lose identity and complicate transactional updates.
7. **No lifecycle event subscription is visible in this module.** Stale links are detected only when validation or pruning is explicitly called.
8. **The `Find` result is a pointer into a vector.** Its validity can be invalidated by later mutations; this lifetime rule should not remain implicit in a public API.
9. **No explicit capacity, memory, or performance targets exist.** The system needs representative workloads and benchmarks before choosing indexes and storage.
10. **No defined behavior for resolver replacement exists.** Replacing the resolver while references exist requires a controlled rebind/validation policy.

### P2 — Professional tooling and platform readiness

- No first-class editor reference inspector, graph view, broken-reference navigation, or bulk repair workflow is specified.
- No structured telemetry for unresolved references, deletion blockers, restore failures, or reference churn is specified.
- No import/export remapping contract is documented for duplicated scenes, prefabs, templates, or asset packages.
- No network replication or authority model is defined. This should remain optional unless GPlatform requires multiplayer or distributed simulation.
- No property-based, fuzz, stress, fault-injection, or long-running lifecycle test plan is present.
- No schema compatibility and migration policy exists for persisted references.
- No explicit resource and shutdown contract exists for the manager and its resolver.

---

## 4. Target architecture

The recommended design is a **Scene Reference Service** with a small stable public facade and separate internal responsibilities. It should remain the only authoritative implementation in this module.

### 4.1 Logical architecture

```text
                 Editor / Runtime / Gameplay / Tools
                                |
                       SceneReferenceService
                                |
          +---------------------+---------------------+
          |                     |                     |
     Reference Store      Resolution Service     Lifecycle Adapter
          |                     |                     |
    Primary records       Scene identity map      ECS/Scene events
    Reverse indexes       Entity generation       unload/destroy
    Query indexes         World resolver          replacement/streaming
          |                     |                     |
          +---------------------+---------------------+
                                |
                      Validation / Diagnostics
                                |
                 Persistence & Migration Adapter
                                |
                    Scene serialization contract

External owners (not owned here):
  SceneManager | ECSWorld | SceneInstancing | Scene Persistence
```

### 4.2 Recommended responsibility split

- **Reference model:** immutable or carefully controlled reference value types, stable IDs, endpoint identity, strength, purpose/category, and flags.
- **Reference store:** authoritative records and indexes; no ownership of World or Entity objects.
- **Resolution service:** resolves scene-instance identity and entity identity through injected public interfaces; never stores raw Entity pointers.
- **Lifecycle adapter:** receives entity/scene lifecycle notifications and updates or invalidates references according to policy.
- **Deletion policy service:** explains blockers and coordinates safe deletion; direct World deletion must be routed through a shared enforcement contract or lifecycle transaction.
- **Persistence adapter:** serializes stable IDs and metadata through the scene persistence owner; validates and restores after dependencies are available.
- **Validation/diagnostics:** typed issues, severity, repair suggestions, and machine-readable reports.
- **Editor integration:** consumes public query and diagnostics APIs; it does not duplicate reference ownership.

### 4.3 Dependency direction

Level 3 systems may depend only on Level 3 and lower-level public contracts, subject to an acyclic dependency graph. SceneReferenceManagement must not introduce dependencies from ECSWorld or lower levels back into this module.

Recommended dependencies:

- SceneReferenceManagement → ECSWorld public identity/query contracts.
- SceneReferenceManagement → SceneManager public scene/instance resolver contract, where the existing Level 3 dependency graph permits it.
- SceneReferenceManagement → Core GUID/result/event primitives.
- SceneManager → SceneReferenceManagement public facade.
- ECSWorld → must not depend on SceneReferenceManagement.

If a direct dependency would create a cycle, use an injected interface/event adapter owned at the appropriate integration boundary. Do not solve a cycle by duplicating reference logic.

---

## 5. Reference identity and data contract

### 5.1 Endpoint identity

A production endpoint should distinguish at least:

- `SceneAssetId`: the persistent identity of the scene asset/document.
- `SceneInstanceId`: the identity of one loaded instance of that scene.
- `EntityId`: the ECS entity identifier inside that instance.
- `EntityGeneration` (or equivalent): a reuse guard if ECSWorld permits entity ID recycling.
- Optional stable entity GUID: required when entity identity must survive save/load, import, or remapping independently of runtime handles.

Do not use a display name, file path, memory address, or active-scene index as a stable identity.

### 5.2 Reference record proposal

The exact C++ representation must follow the existing Core and ECS conventions, but the logical record should include:

| Field | Purpose |
|---|---|
| ReferenceId | Globally unique, stable identity for the edge |
| SourceEndpoint | Scene/instance/entity identity of the owner |
| TargetEndpoint | Scene/instance/entity identity of the target |
| Strength | Weak or strong lifetime/deletion semantics |
| Purpose / Type | Machine-readable semantic category, not only free text |
| Metadata | Optional versioned key/value payload with size limits |
| Created / Updated revision | Diagnostics and change tracking |
| Persistence policy | Persistent, runtime-only, or transient |
| Resolution state | Derived state; do not persist raw pointers |
| Schema version | Compatibility and migration |

A reference ID must remain stable across a retarget operation unless the API explicitly requests replacement identity.

### 5.3 Semantic rules

Define and test these rules before implementing advanced features:

- A reference is a directed edge: source → target.
- Self-reference policy must be explicit; allow or reject based on use case.
- Duplicate identity must be deterministic. Decide whether purpose/type and metadata are part of logical uniqueness.
- Strong and weak must have documented behavior for target deletion, source deletion, scene unload, and reload.
- A missing scene during asynchronous load is not automatically equivalent to a permanently deleted scene.
- A stale entity generation must never silently bind to a different entity.
- Invalid references must be diagnosable and repairable, not silently rewritten.
- Runtime-only references must never accidentally enter persistent scene files.
- Persistent references must not depend on process-local pointers or transient numeric handles.

---

## 6. API evolution plan

Keep the existing facade source-compatible where practical, but evolve the internals and add typed APIs. Avoid a disruptive rewrite until call sites and compatibility requirements have been mapped.

### 6.1 Recommended API capabilities

| Capability | Expected contract |
|---|---|
| Add / TryAdd | Typed result; validation; duplicate policy; no partial insertion |
| Remove | Idempotent or explicitly reported missing result |
| Update / Retarget | Atomic update preserving ReferenceId when requested |
| Find | Safe value/handle result with documented lifetime |
| Incoming / Outgoing | Indexed queries with deterministic ordering |
| Query | Filter by endpoint, type, strength, scene, and persistence policy |
| RemoveAllFrom / RemoveAllTo | Indexed bulk removal |
| CanDeleteTarget | Detailed blocker records and policy reason |
| DestroyEntitySafely | Coordinated deletion transaction; one canonical enforcement path |
| Validate / ValidateAll | Typed issue codes, severity, endpoint context |
| Prune / Repair | Explicit policy, dry-run report, then mutation |
| RebindSceneInstance | Controlled mapping when an instance is replaced or restored |
| BeginBatch / ApplyBatch | Atomic or explicitly staged bulk updates |
| Snapshot / Restore | Versioned persistent representation |
| Subscribe / Unsubscribe | Lifecycle and reference-changed notifications, if supported by Core events |

### 6.2 Typed errors

Replace string-only control flow with an error/result type aligned with existing GPlatform conventions. At minimum distinguish:

- InvalidSceneIdentity
- InvalidEntityIdentity
- SourceSceneUnavailable
- TargetSceneUnavailable
- SourceEntityMissing
- TargetEntityMissing
- StaleEntityGeneration
- DuplicateReference
- ReferenceNotFound
- StrongReferenceBlocker
- SceneUnloading
- PersistenceFailure
- SchemaVersionUnsupported
- ResolverUnavailable
- TransactionConflict
- CapacityExceeded

Human-readable messages should be generated from typed errors at the UI/logging boundary. Do not make tests depend on exact English error strings.

---

## 7. Storage and performance design

### 7.1 Recommended data structures

Retain one authoritative record per reference, but add indexes when measured workloads justify them:

- Primary map: `ReferenceId → ReferenceRecord`.
- Outgoing index: `SourceEndpoint → set/list of ReferenceId`.
- Incoming index: `TargetEndpoint → set/list of ReferenceId`.
- Optional logical uniqueness index: normalized source/target/type/purpose key → ReferenceId.
- Optional scene index: `SceneInstanceId → references touching that instance`.

All indexes must be updated in the same transaction as the primary record. Add debug consistency checks that rebuild indexes from the primary store and compare them.

### 7.2 Complexity goals

Proposed engineering targets (to be measured, not assumed):

| Operation | Current shape | Target shape |
|---|---|---|
| Find by ID | O(n) | Average O(1) |
| Duplicate detection | O(n) | Average O(1) |
| Incoming / outgoing | O(n) | O(k), where k is matching references |
| Remove one | O(n) | Average O(1), plus index maintenance |
| Remove all touching endpoint | O(n) | O(k) |
| Full validation | O(n) | O(n), with optional incremental validation |
| Prune all unresolved | O(n) | O(n), batch-safe |

Do not optimize based only on theoretical complexity. Benchmark realistic scenes and reference distributions, including high fan-in and high fan-out.

### 7.3 Memory and limits

Define configurable limits and diagnostics for:

- Total references per process and per scene instance.
- Maximum metadata payload size.
- Maximum purpose/type string length or use interned identifiers.
- Maximum batch size.
- Maximum restore/import work per frame.
- Memory used by primary storage and indexes.

The service must fail safely and report capacity errors rather than silently dropping records.

---

## 8. Lifecycle, deletion, and streaming behavior

This is the most important integration area after persistence.

### 8.1 Entity destruction

There must be one enforceable policy boundary for destructive operations:

1. Request deletion through the canonical safe-destruction contract.
2. Resolve the target identity and gather live strong incoming blockers.
3. Return a structured blocker report if deletion is prohibited.
4. If permitted, execute the ECS destruction and reference cleanup as one coordinated operation.
5. Publish lifecycle/reference change events only after the committed state is coherent.
6. If destruction fails, preserve the reference state or roll back the staged changes.

A public helper alone is not enough if other systems can still call `World::DestroyEntity` directly. Evaluate an ECS destruction policy hook, a World-level pre-destroy callback/interface, or a mandatory command-buffer path. Keep ECSWorld independent of this module: inject the policy from a higher-level coordinator or use a neutral lifecycle contract.

### 8.2 Source deletion

When a source entity is destroyed, all outgoing references must be removed or archived according to the declared persistence policy. Incoming references to that entity are handled independently.

### 8.3 Target deletion

- Strong live incoming references block deletion unless an explicit override policy is authorized.
- Weak references follow the configured policy: remove immediately, mark unresolved, or preserve as a repairable soft link.
- Forced deletion must emit an audit/diagnostic event and identify every affected reference.
- Never silently convert strong references to weak references.

### 8.4 Scene unload and streaming

Distinguish these states:

- Loaded and resolvable.
- Loading / pending resolution.
- Temporarily unloaded but expected to return.
- Permanently removed.
- Failed to load.
- Replaced by a new instance.
- Invalid identity / corrupted endpoint.

Streaming eviction must not automatically be treated as permanent entity deletion. The policy should depend on whether the scene asset and persistent entity identity still exist.

### 8.5 Scene replacement and instance remapping

Provide an explicit remapping operation that accepts an old-to-new identity map, validates all endpoints, checks collisions, and commits atomically. Never infer remapping from names or array positions.

---

## 9. Persistence and recovery

The existing documentation says references are not yet included in `.gscene` serialization. This is a priority gap.

### 9.1 Persistence contract

The module should define a versioned DTO or serialization contract while the scene persistence module remains the owner of the actual scene file lifecycle.

Persist only stable identities and semantic metadata. Never serialize:

- Raw pointers.
- World addresses.
- Entity pointers.
- Cached resolver results.
- Process-local handles unless the owning system explicitly guarantees persistence.

### 9.2 Save

- Validate persistent references before save.
- Distinguish fatal errors from recoverable unresolved references.
- Include schema version and stable scene/entity identity.
- Use the scene persistence transaction so references and scene entities cannot be saved in mismatched revisions.
- Report skipped runtime-only references.

### 9.3 Load and restore

1. Parse and validate the reference section without mutating live state.
2. Check schema version and run migrations.
3. Register/load required scenes and entity identity maps.
4. Restore references only after the resolver can distinguish pending from permanently missing endpoints.
5. Validate all restored links.
6. Commit the restored set atomically.
7. Return a structured restore report: restored, pending, invalid, migrated, skipped, and failed counts with per-reference details.

### 9.4 Compatibility

- Version the persisted schema independently of the C++ ABI.
- Keep migration functions deterministic and testable.
- Reject unsupported future versions safely.
- Preserve unknown optional metadata when forward compatibility is required.
- Add round-trip tests and migration fixtures for every supported schema version.

---

## 10. Concurrency and asynchronous operation

Before enabling concurrent access, declare the threading model.

Recommended initial contract:

- All mutations occur on the owning World/scene coordinator thread, or through a serialized command queue.
- Read-only snapshots may be consumed by other threads only if they own immutable copied data.
- Resolver callbacks must not be invoked while holding a lock that can re-enter SceneManager or ECSWorld.
- Scene load/unload and reference restore must use explicit states and transaction boundaries.
- If a shared-mutex design is selected, document lock ordering across SceneManager, ECSWorld, persistence, and this service.
- Do not expose references/pointers into mutable internal containers across threads.

A single-threaded authoritative mutation model is preferable until actual requirements prove that concurrent mutation is necessary. It is easier to reason about and avoids introducing deadlocks and inconsistent World snapshots prematurely.

---

## 11. Validation, diagnostics, and repair

A production validation report should include:

- ReferenceId and semantic type.
- Source and target endpoint identities.
- Error code and severity.
- Whether the endpoint is missing, pending, stale, or permanently unavailable.
- Whether the reference blocks deletion.
- Whether it is persistent or runtime-only.
- Suggested repair action.
- Scene/asset context for editor navigation.

Provide:

- Validate one reference.
- Validate one scene instance.
- Validate all references.
- Dry-run prune.
- Apply prune.
- Remap/repair with explicit mapping.
- Export a machine-readable report for CI/editor diagnostics.

Automatic repair must be conservative. Never redirect a reference to an entity solely because its name or transform resembles the old target.

---

## 12. Editor and runtime integration

### Editor capabilities

The editor should consume this service through its public API and provide:

- Reference graph view with source and target scene/instance.
- Incoming/outgoing reference inspector.
- Strong/weak indicator and semantic type.
- Search by ReferenceId, scene, entity, and purpose/type.
- Navigate to source or target when loaded.
- Show pending/unresolved/stale references distinctly.
- Show why deletion is blocked and list every blocker.
- Dry-run cleanup and explicit confirmation before destructive repair.
- Bulk remapping after scene duplication or asset import.
- Diagnostics panel with exportable report.

The editor must not maintain a second authoritative reference database.

### Runtime capabilities

Runtime consumers need:

- Efficient endpoint resolution.
- Stable semantics across scene transitions.
- Predictable behavior during streaming and asynchronous loads.
- Safe deletion policy.
- Low-allocation query paths for frequently accessed references.
- Optional event notifications for reference changes.

Editor-only visualization must not leak dependencies into the runtime core.

---

## 13. Testing and verification strategy

The existing test should remain and be expanded. Tests must be deterministic, isolated, and independent of external services.

### 13.1 Unit tests

- Empty IDs, zero entity IDs, missing resolver, resolver exceptions.
- Same-scene and cross-scene references.
- Same source/target with different purpose/type.
- Duplicate strength changes and duplicate metadata policy.
- Self-reference policy.
- Find/remove/update/retarget semantics.
- Stable ReferenceId behavior.
- Generation mismatch and entity ID reuse.
- Incoming/outgoing index consistency.
- Strong and weak deletion behavior.
- Source deletion and target deletion.
- Repeated removal and idempotency.
- Resolver replacement and scene remapping.

### 13.2 Persistence tests

- Save/load round trip.
- Empty reference set.
- Runtime-only exclusion.
- Pending scene restore.
- Missing source and target restore.
- Schema migration from every supported version.
- Unsupported schema rejection.
- Corrupt/truncated data.
- Atomic restore failure.
- Scene/entity remapping after duplication.

### 13.3 Lifecycle/integration tests

- Destroy entity through every supported destruction entry point.
- Unload scene with incoming and outgoing references.
- Reload same scene instance identity.
- Reload as a new instance identity.
- Replace active scene.
- Stream out and stream in.
- Destroy scene permanently.
- Save while references change.
- Load scene before and after reference restore ordering.
- Verify SceneManager, ECSWorld, SceneInstancing, and persistence boundaries.

### 13.4 Performance and robustness tests

- Large reference counts at realistic and stress scales.
- High fan-in and high fan-out.
- Repeated add/remove churn.
- Batch scene unload.
- Full validation and pruning.
- Memory growth and fragmentation.
- Randomized operation sequences / property-based tests.
- Fuzz malformed serialized input.
- Fault injection for resolver, allocation, and persistence failures.
- Concurrency tests only after a concurrency model is approved.

### 13.5 Required test invariants

1. Every stored reference has a unique ReferenceId.
2. Every primary record has consistent incoming/outgoing indexes.
3. No committed operation leaves half-updated indexes.
4. No endpoint silently resolves to a different entity after ID reuse.
5. A live strong incoming reference blocks normal target deletion.
6. A failed operation leaves the observable state unchanged unless its contract explicitly says otherwise.
7. A restore operation either commits a valid staged set or reports failure without partial live mutation.
8. Pruning removes only references selected by the declared policy.
9. Runtime-only references are never persisted.
10. Repeated validation of an unchanged snapshot is deterministic.

### 13.6 Verification reporting

Use truthful status labels in engineering reports:

- `IMPLEMENTED`
- `INTEGRATED`
- `TEST_ADDED`
- `TEST_EXECUTED`
- `TEST_PASSED`
- `BUILD_PASSED`
- `RUNTIME_VERIFIED`
- `NOT_TESTED`
- `NOT_VERIFIED`

Adding a test is not the same as executing it. A successful source edit is not proof of a successful build. Never claim runtime verification without actually running the application and observing the relevant behavior.

---

## 14. Recommended module file structure

The following is a **target structure**, not a claim that these files already exist. Introduce files incrementally and only when each has a real implementation and a clear owner.

```text
SceneReferenceManagement/
├── README.md
├── CMakeLists.txt                         # standalone module target and tests
├── include/
│   └── GPlatform/Scene/
│       ├── SceneReferenceManager.hpp      # stable public facade
│       ├── SceneReference.hpp             # identity and value model
│       ├── SceneReferenceEndpoint.hpp     # typed endpoint identity
│       ├── SceneReferenceResult.hpp        # typed errors/results
│       ├── SceneReferenceQuery.hpp        # query/filter contract
│       ├── SceneReferenceSnapshot.hpp     # persistence DTO contract
│       ├── SceneReferenceDiagnostics.hpp   # validation/report contract
│       └── ISceneReferenceResolver.hpp    # injected resolver contract
├── src/
│   ├── SceneReferenceManager.cpp
│   ├── SceneReferenceStore.cpp
│   ├── SceneReferenceIndex.cpp
│   ├── SceneReferenceResolver.cpp
│   ├── SceneReferenceLifecycleAdapter.cpp
│   ├── SceneReferencePersistence.cpp
│   ├── SceneReferenceValidator.cpp
│   └── SceneReferenceDiagnostics.cpp
├── tests/
│   ├── SceneReferenceManagementTests.cpp
│   ├── SceneReferencePersistenceTests.cpp
│   ├── SceneReferenceLifecycleTests.cpp
│   ├── SceneReferenceIndexTests.cpp
│   ├── SceneReferencePropertyTests.cpp
│   └── fixtures/
├── benchmarks/
│   └── SceneReferenceBenchmarks.cpp
└── docs/
    ├── SCENE_REFERENCE_MANAGEMENT.md
    ├── SCENE_REFERENCE_MANAGEMENT_ARCHITECTURE.md
    ├── SCENE_REFERENCE_MANAGEMENT_API.md
    ├── SCENE_REFERENCE_MANAGEMENT_PERSISTENCE.md
    ├── SCENE_REFERENCE_MANAGEMENT_TEST_PLAN.md
    └── SCENE_REFERENCE_MANAGEMENT_MIGRATION.md
```

### File-creation rules

- Do not create empty files, placeholder classes, fake implementations, or speculative targets.
- Keep the public facade small; implementation details belong in `src/` once the module's build integration supports it.
- If the existing repository build convention requires a header-only module, document that decision and still separate logical responsibilities without inventing unused translation units.
- Do not introduce a second copy of the manager in SceneManager or elsewhere.
- Update this module's README and the Level 3 architecture index whenever ownership or public integration changes.
- Keep module tests registered with the repository's established CMake/CTest conventions.

---

## 15. Phased implementation roadmap

### Phase 0 — Contract and repository integration audit

- Map every current reference-manager call site.
- Confirm the exact ECSWorld entity identity and reuse guarantees.
- Confirm SceneManager scene IDs versus instance IDs.
- Inspect every entity destruction entry point.
- Inspect scene save/load and streaming lifecycle hooks.
- Confirm current CMake target and CTest registration.
- Record compatibility constraints and baseline tests.

**Exit criteria:** approved identity model, ownership map, dependency graph, and list of all bypass paths.

### Phase 1 — Correctness foundation

- Introduce typed endpoint identity and typed error/result contract.
- Define duplicate, self-reference, weak/strong, and stale-link semantics.
- Resolve entity ID reuse risk.
- Make deletion enforcement a single documented and enforceable path.
- Define resolver lifetime and mutation-thread contract.
- Add regression tests for every rule.

**Exit criteria:** no known silent identity aliasing; strong-reference policy is enforceable through all supported deletion paths.

### Phase 2 — Indexed reference store

- Introduce primary record storage and reverse indexes.
- Add atomic index maintenance and debug consistency checks.
- Add safe Find/query result semantics.
- Add batch operations and deterministic query behavior.
- Benchmark against the current vector implementation.

**Exit criteria:** correctness tests pass and measured query/removal improvements meet agreed targets without index divergence.

### Phase 3 — Lifecycle integration

- Integrate entity create/destroy notifications through neutral contracts.
- Handle source deletion, target deletion, scene unload, reload, replacement, and streaming.
- Add pending/unavailable/permanently-missing states.
- Add safe scene-instance remapping.
- Add lifecycle integration tests.

**Exit criteria:** no stale pointer retention, no silent reference loss, and lifecycle behavior is deterministic.

### Phase 4 — Persistence and recovery

- Add versioned reference snapshot/DTO.
- Integrate with scene persistence transaction.
- Add save/load ordering and staged restore.
- Add migration and recovery reports.
- Add round-trip, corrupt-data, and compatibility tests.

**Exit criteria:** references survive supported save/load cycles and restore atomically with explicit diagnostics.

### Phase 5 — Diagnostics and editor workflows

- Add structured validation and dry-run cleanup.
- Add editor graph/inspector/navigation integration.
- Add blocker explanation and repair workflows.
- Add import/duplicate-scene remapping tools.

**Exit criteria:** designers can inspect, understand, and safely repair references without editing internal data manually.

### Phase 6 — Production hardening

- Run stress, fuzz, fault-injection, and benchmark suites.
- Review allocation behavior and memory limits.
- Finalize threading and shutdown contracts.
- Audit dependency direction and public API compatibility.
- Publish operational documentation and measurable performance budgets.

**Exit criteria:** agreed quality gates are met on supported build configurations and target runtime platforms.

---

## 16. Definition of done — production acceptance gates

The system should not be declared production-complete until all applicable gates below are satisfied with recorded evidence.

- [ ] Stable scene-instance and entity identity contract is approved.
- [ ] Entity ID reuse cannot silently retarget references.
- [ ] Strong/weak semantics are documented and tested for all lifecycle cases.
- [ ] Every supported entity-destruction route enforces the same policy.
- [ ] Scene unload, streaming, replacement, and reload behavior is deterministic.
- [ ] Persistent references use versioned stable identities.
- [ ] Save/load and restore are transaction-safe.
- [ ] Primary storage and indexes remain consistent under all mutations.
- [ ] Threading and resolver lifetime contracts are documented and enforced.
- [ ] Typed diagnostics identify every unresolved or blocking reference.
- [ ] Editor inspection and repair use the public service API.
- [ ] Unit, integration, persistence, stress, and fault tests are added and executed.
- [ ] Benchmarks demonstrate agreed scale/performance budgets.
- [ ] CMake/CTest integration is correct for supported configurations.
- [ ] No duplicate authoritative implementation exists elsewhere.
- [ ] Build, tests, and runtime verification are reported separately and truthfully.

---

## 17. Non-goals and scope boundaries

To keep this subsystem cohesive:

- It does not own scene creation, scene switching, or scene instancing.
- It does not own ECS entity allocation or component storage.
- It does not own the scene file format or general World persistence.
- It does not become a general-purpose object graph database.
- It does not own gameplay-specific meaning such as quests, inventory, or mission logic; these are reference purposes/types supplied by clients.
- It does not require network replication unless a separate GPlatform requirement establishes it.
- It does not store raw pointers to entities or Worlds.

---

## 18. Final engineering recommendation

The best path is **not** to replace the current manager wholesale. Preserve its useful behavior and public integration while evolving it in controlled stages.

The highest-value order is:

1. Fix identity and deletion correctness first.
2. Define scene-instance and lifecycle semantics.
3. Introduce typed contracts and enforceable integration boundaries.
4. Add indexed storage only with consistency tests and benchmarks.
5. Implement versioned persistence and atomic restore.
6. Add diagnostics and editor workflows.
7. Complete stress, failure, performance, and runtime verification.

The two most urgent architectural risks are **references that are not persisted** and **strong-reference deletion protection that can be bypassed by direct World destruction**. The two most important long-term foundations are **stable endpoint identity** and **a deterministic lifecycle/concurrency contract**.

A high-quality implementation is not measured by the number of classes or files. It is measured by whether references remain correct through scene transitions, streaming, entity destruction, save/load, recovery, and large workloads—and whether failures are explicit, diagnosable, and recoverable.

## 19. Review evidence and inspected files

Reviewed on the `main` baseline listed above:

- `SceneReferenceManagement/README.md`
- `SceneReferenceManagement/include/GPlatform/Scene/SceneReferenceManager.hpp`
- `SceneReferenceManagement/tests/SceneReferenceManagementTests.cpp`
- `SceneReferenceManagement/docs/SCENE_REFERENCE_MANAGEMENT.md`
- Level 3 directory structure, including SceneManager, ECSWorld, and SceneInstancing module boundaries.

The existing module documentation confirms the in-memory-only persistence boundary and the absence of automatic entity-destruction hooks. The current public header and test establish the operations and behaviors described in Sections 2 and 3.

**Verification status for this review:** source inspection performed; build not run; tests not executed; runtime not verified; benchmarks not run. No implementation work is implied by this architecture document.


---

## 11. Implementation update — 2026-12-18

The implementation following the historical review baseline adds generation- and World-aware endpoint identity to each in-memory reference:

- Each reference captures source and target EntityHandle values at insertion. Resolution checks those handles with World::IsAlive, so replacing a scene World or reusing a numeric EntityId cannot make an old link resolve to a different entity.
- Strong deletion protection is scoped to the exact target handle and requires a live source handle. A stale source no longer blocks deletion of an otherwise live target; a stale target cannot protect a replacement entity.
- The managed entity-destruction path destroys through the live entity handle and removes all inbound and outbound links only after successful destruction.
- SceneManager exposes the reference service and invokes RemoveAllForScene for its active-scene replacement/reload/close paths and owned scene-instance destruction. External scene owners must invoke the same cleanup before unregistering or destroying scenes.
- Focused tests cover Strong versus Weak deletion behavior, entity cleanup, scene cleanup, and stale source/target references after World replacement, plus same-World EntityId generation reuse.

These changes do not add persistence, automatic lifecycle subscriptions, thread safety, or global interception of direct World::DestroyEntity calls. Those remain separate integration and architecture work. The root CMake test target was already registered and remains unchanged.

This implementation update is source-reviewed only. A Windows/MSVC build and CTest execution have not been run as part of this change.
