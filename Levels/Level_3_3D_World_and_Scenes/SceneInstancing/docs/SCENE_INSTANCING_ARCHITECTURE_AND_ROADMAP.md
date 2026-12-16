# Scene Instancing — Official Architecture, Gap Analysis & Production Roadmap

> **Document type:** System specification and engineering roadmap  
> **System:** GPlatform — Level 3: 3D World and Scenes  
> **Canonical module:** `Levels/Level_3_3D_World_and_Scenes/SceneInstancing/`  
> **Status of this document:** Architecture and requirements specification; it does not claim that planned capabilities have already been implemented.  
> **Review baseline:** Repository contents inspected on 2026-12-16, branch `main`.

---

## 1. Executive definition

**Scene Instancing** is the engine capability that turns a reusable scene description (template/prefab-like scene) into one or more independently owned scene instances. Each instance must have its own scene identity, ECS World, entity identities, component storage, hierarchy, lifecycle, and explicitly defined ownership of external resources.

It is not merely copying a list of objects. A production-grade system must define:

- what is copied, shared, referenced, regenerated, or deliberately excluded;
- how entity IDs and internal references are remapped;
- how external assets and runtime resources are acquired and released;
- how templates evolve without silently corrupting existing instances;
- how instance-specific overrides survive template updates;
- how instantiation behaves under failure, concurrency, streaming, save/load, and large workloads;
- how editor, runtime, renderer, physics, audio, scripting, and networking consumers observe lifecycle changes.

### Mission

Provide deterministic, safe, observable, high-throughput creation and destruction of reusable scene content for editor workflows and runtime worlds, without aliasing mutable state or leaking resources.

### Non-goals / terminology boundary

Scene instancing and GPU rendering instancing are related but different systems:

| Capability | Responsibility |
|---|---|
| **Scene instancing (this module)** | Creates independently addressable scene/ECS instances from reusable scene templates. |
| **GPU/renderer instancing** | Draws many compatible mesh instances efficiently, reducing CPU submission and draw-call overhead. |
| **Asset instancing / shared assets** | Shares immutable mesh, material, texture, and other asset data through asset handles/references. |
| **World streaming** | Decides when spatial regions and their content are loaded, activated, deactivated, and unloaded. |
| **Scene serialization/persistence** | Stores and restores scene/template/instance state, identity, references, and overrides. |

Do not put renderer-specific batching or GPU buffer ownership into the generic scene-cloning core. Integrate through explicit downstream interfaces.

---

## 2. Current repository baseline — what exists

The inspected module currently contains:

- `include/GPlatform/Scene/SceneInstancingSystem.hpp`
- `tests/SceneInstancingSystemTests.cpp`
- `docs/SCENE_INSTANCING.md`

The current implementation is primarily header-only. The module directory listing inspected for this review exposed `docs/`, `include/`, and `tests/`; no module-local `src/` or `CMakeLists.txt` was present in that listing. Confirm the parent build's ownership and target wiring before introducing a second build target.

### 2.1 Implemented behavior visible in the current code

| Area | Observed implementation |
|---|---|
| Template registration | `RegisterTemplate` clones a source scene into a stored snapshot and rejects an empty or duplicate ID. |
| Template replacement | `ReplaceTemplate` creates a replacement snapshot for future instantiations. |
| Template removal/query | `UnregisterTemplate`, `HasTemplate`, and `GetTemplate` are present. |
| Template instantiation | `InstantiateTemplate` clones the stored template. |
| Direct scene cloning | `Instantiate` clones a supplied scene without requiring a registered template. |
| Instance registry | Instances are stored and retrieved by generated scene ID. |
| Identity isolation | A new Scene is created; entities are created in a new World and source entity IDs are remapped for hierarchy reconstruction. |
| Component copying | The World component-copy mechanism is called per entity; a non-copyable component rejects the candidate. |
| Entity state | Entity name and enabled state are copied. |
| Hierarchy | Parent links and sibling indices are reconstructed and validated with `WorldHierarchyManager`. |
| Atomic publication | The candidate is only inserted into the registry after cloning and hierarchy validation succeed. |
| Lifecycle | Individual instances can be destroyed; `ClearInstances` destroys all registered instances. |
| Events | Created, destroyed, and failed event structures exist; an optional EventBus is forwarded to instance Worlds. |
| SceneManager facade | The existing module documentation reports forwarding methods through SceneManager. |
| Threading contract | The class explicitly documents owner-thread operations. |

### 2.2 Existing tests

The current test source covers:

- template snapshot isolation from later source edits;
- creation of two distinct instances;
- unique Scene and World identities;
- entity count and entity-name lookup;
- parent hierarchy and sibling order;
- enabled/disabled state;
- copying selected Transform, Model, Material, and AudioSource component data;
- independence of edits between instances and template;
- template provenance on an instance;
- independent instance destruction;
- template removal while an existing instance remains alive;
- SceneManager-facing instantiation and destruction;
- missing-template failure diagnostics;
- direct scene instantiation and clearing the registry.

**Important:** the existence of test source is not evidence that the tests currently compile or pass. A verified build/test result must be recorded separately with toolchain, configuration, command, and outcome.

---

## 3. What is missing or not yet proven

The following are gaps in the inspected module contract, not claims that no related functionality exists elsewhere in the repository. Cross-module capabilities must be verified at integration time.

### P0 — correctness and ownership blockers

1. **Explicit component clone policy.** The current implementation delegates to `CopyEntityComponentsTo`. It needs a documented type-level policy that distinguishes value-copy, immutable shared handle, remapped reference, regenerated runtime state, reset-to-default, and forbidden clone.
2. **Internal reference remapping.** The current code remaps entity IDs for hierarchy reconstruction, but the module documentation explicitly notes that custom component payloads containing EntityIds are copied byte-for-byte. Add a supported remapping contract for all registered entity references, including arrays, maps, constraints, ownership links, and cross-entity relationships.
3. **External resource lifetime.** Renderer handles, GPU allocations, physics handles, audio voices, script VM objects, subscriptions, jobs, and other runtime-only objects must not be shallow-copied. Define acquire/release/recreate semantics and failure rollback.
4. **Clone diagnostics.** Return structured errors with stage, entity, component type, policy, and actionable cause instead of relying only on a string.
5. **Exception and event guarantees.** Specify whether event delivery is synchronous, re-entrant, ordered, and allowed to throw. Ensure one failed operation does not publish duplicate failure notifications or leave observable partial state.
6. **Stable identity policy.** Define persistent template IDs, instance IDs, entity IDs, collision handling, generation/version fields, and behavior after save/load. Random GUIDs alone do not provide deterministic reconstruction.
7. **Mutation safety.** Raw mutable pointers returned by `GetInstance` permit unrestricted changes. Define owner-thread assertions, mutation transactions, invalidation rules, and safe observer access.

### P1 — production authoring and lifecycle

8. **Instance overrides / delta state.** Store per-instance changes separately from template defaults (transform, enabled state, component values, added/removed children, material/asset overrides). Do not force every instance to become a full unrelated copy.
9. **Template versioning and migration.** Give templates a schema/version/revision and define how existing instances respond to template replacement: remain pinned, opt into migration, or receive a reviewed patch.
10. **Nested templates.** Support nested prefab/scene references with cycle detection, dependency tracking, deterministic expansion, and explicit ownership boundaries.
11. **Variant support.** Define template variants for gameplay, editor, quality tier, platform, and content configuration without duplicating the whole template.
12. **Activation lifecycle.** Separate allocated, constructed, registered, initialized, active, suspended, failed, and destroyed states. Provide hooks for dependent systems.
13. **Reset/revert operations.** Revert an instance to its template baseline, revert selected properties, and compare effective state to template state.
14. **Editor integration.** Expose source-template navigation, instance provenance, override indicators, apply/revert controls, duplicate, multi-select, and safe delete operations.
15. **Persistence.** Serialize templates and instance identity/overrides, restore references, validate missing assets, and support version migration.

### P2 — scale, streaming, and advanced runtime

16. **Bulk APIs.** Batch instantiate/destroy, reserve capacity, and avoid repeated allocations for large groups.
17. **Async preparation.** Split CPU preparation from owner-thread publication; use cancellation, progress, bounded queues, and deterministic completion. Never create or mutate GPU/engine objects from an unsupported worker thread.
18. **Streaming integration.** Support spatial cells, distance/visibility policy, warm-up, activation/deactivation, and eviction while preserving instance identity and saved state.
19. **Performance instrumentation.** Measure clone time by stage, allocations, bytes, component count, hierarchy depth, asset acquisitions, and event cost.
20. **Memory strategy.** Share immutable asset payloads and use archetype/SoA or pool-backed storage where supported; do not share mutable instance component storage.
21. **Deterministic behavior.** Define stable ordering and deterministic IDs where required for replay, network replication, and reproducible editor operations.
22. **Networking hooks.** Define authoritative creation/destruction messages, stable network IDs, ownership, late-join reconstruction, and replication of override deltas. Keep transport out of this module.
23. **Diagnostics and observability.** Add instance inspection, dependency graphs, resource accounting, leak checks, and structured trace events.

---

## 4. Target professional architecture

Adopt a layered architecture. Keep the core independent from rendering, physics, audio, scripting, UI, and platform APIs.

### 4.1 Logical pipeline

```text
Template Source / Serialized Template
              |
              v
      Template Repository
   identity + version + dependencies
              |
              v
      Instantiation Planner
 policy resolution + validation + remap plan
              |
              v
       Clone Transaction
 entity allocation + component clone policies
 references + hierarchy + overrides
              |
              v
    Resource Binding / Rehydration
 assets + renderer + physics + audio + scripts
              |
              v
       Validation Gate
 invariants + dependency checks + diagnostics
              |
              v
       Atomic Publication
 registry + lifecycle events + SceneManager
              |
              v
     Runtime / Editor / Streaming
     persistence + profiling + networking
```

### 4.2 Recommended ownership boundaries

| Layer | Owns | Must not own |
|---|---|---|
| Template repository | Immutable template snapshots, IDs, versions, dependency metadata | Live renderer/physics objects |
| Instantiation planner | Policy selection, validation plan, remap tables | Scene publication |
| Clone transaction | Candidate Scene/World and rollback | Global editor selection or GPU state |
| Component clone registry | Per-component clone policy and serializer hooks | Component-specific business state |
| Resource binder | Explicit subsystem resource acquisition/release | ECS entity identity |
| Instance registry | Published instance records and lifecycle | Asset payload ownership beyond handles |
| SceneManager adapter | Engine-facing facade and active-scene integration | Clone implementation details |
| Editor adapter | UI commands, selection, override inspection | Core storage ownership |
| Streaming adapter | Activation policy and spatial scheduling | Template schema authority |

### 4.3 Component clone policy contract

Every component type must declare exactly one explicit policy (or a well-defined combination of phases):

- **ValueCopy:** copy plain owned data.
- **SharedImmutable:** copy a ref-counted/asset handle to immutable shared data.
- **RemapReferences:** copy data and rewrite all entity references using the transaction remap table.
- **RecreateRuntime:** initialize a fresh runtime object after the entity exists.
- **ResetOnClone:** intentionally reset transient state to a documented default.
- **RejectClone:** refuse cloning with a typed diagnostic.

A component must never silently fall back to shallow copying when it owns external resources or contains entity references. The policy registry should fail closed for unregistered or ambiguous component types.

### 4.4 Transactional guarantees

Instantiation should follow an all-or-nothing contract:

1. Validate template existence, version, dependencies, and policy compatibility.
2. Allocate a private candidate World and identity map.
3. Create all entities and establish old-to-new identity mapping.
4. Clone component data using declared policies.
5. Remap all internal entity references.
6. Rebuild hierarchy and nested-template links.
7. Rehydrate external resources through subsystem adapters.
8. Validate the complete candidate.
9. Atomically publish the instance and emit the committed event.
10. On any failure, release acquired resources in reverse order, discard candidate state, and emit one structured failure result.

No observer should ever see a partially constructed instance.

---

## 5. Recommended file and module plan

Keep all authoritative SceneInstancing implementation under this module. The following is a target layout; files marked **NEW** are proposals, not existing files.

```text
SceneInstancing/
├── CMakeLists.txt                         # NEW if not owned by parent build
├── README.md                              # NEW: module entry point and quick start
├── include/GPlatform/Scene/
│   ├── SceneInstancingSystem.hpp          # existing: public facade (refactor gradually)
│   ├── SceneTemplate.hpp                  # NEW: immutable template model
│   ├── SceneTemplateRepository.hpp        # NEW: versioned template storage
│   ├── SceneInstance.hpp                  # NEW: instance identity/state/provenance
│   ├── SceneInstanceRegistry.hpp          # NEW: published instance lookup/lifecycle
│   ├── SceneInstantiationPlan.hpp         # NEW: preflight plan and remap data
│   ├── SceneClonePolicy.hpp               # NEW: component clone policy contract
│   ├── SceneClonePolicyRegistry.hpp       # NEW: policy registration/lookup
│   ├── SceneCloneContext.hpp              # NEW: transaction context and ID remapping
│   ├── SceneInstantiationResult.hpp       # NEW: typed result/diagnostics
│   ├── SceneInstanceOverride.hpp          # NEW: per-instance delta model
│   ├── SceneTemplateVersion.hpp           # NEW: schema/revision compatibility
│   ├── SceneInstanceLifecycle.hpp         # NEW: lifecycle state and hooks
│   └── SceneInstancingEvents.hpp          # NEW: committed, failed, changed events
├── src/
│   ├── SceneInstancingSystem.cpp          # NEW if implementation leaves header
│   ├── SceneTemplateRepository.cpp        # NEW
│   ├── SceneInstanceRegistry.cpp          # NEW
│   ├── SceneInstantiationPlanner.cpp      # NEW
│   ├── SceneCloneTransaction.cpp          # NEW
│   ├── SceneInstanceOverride.cpp          # NEW
│   └── SceneInstancingDiagnostics.cpp     # NEW
├── adapters/
│   ├── RendererInstanceResourceAdapter.* # NEW: renderer-owned resources
│   ├── PhysicsInstanceResourceAdapter.*  # NEW: physics-owned resources
│   ├── AudioInstanceResourceAdapter.*    # NEW: audio-owned resources
│   └── ScriptInstanceResourceAdapter.*   # NEW: script runtime resources
├── serialization/
│   ├── SceneTemplateSerializer.*          # NEW
│   ├── SceneInstanceSerializer.*          # NEW
│   └── SceneInstancingMigration.*         # NEW
├── tests/
│   ├── SceneInstancingSystemTests.cpp     # existing
│   ├── SceneClonePolicyTests.cpp          # NEW
│   ├── SceneReferenceRemapTests.cpp       # NEW
│   ├── SceneResourceLifecycleTests.cpp    # NEW
│   ├── SceneInstanceOverrideTests.cpp     # NEW
│   ├── SceneTemplateVersionTests.cpp      # NEW
│   ├── SceneInstancingFailureTests.cpp    # NEW
│   ├── SceneInstancingStressTests.cpp     # NEW
│   ├── SceneInstancingDeterminismTests.cpp# NEW
│   └── fixtures/                          # NEW: representative scenes/components
└── docs/
    ├── SCENE_INSTANCING.md                # existing
    ├── SCENE_INSTANCING_ARCHITECTURE_AND_ROADMAP.md # this document
    ├── COMPONENT_CLONE_POLICY.md          # NEW
    ├── TEMPLATE_VERSIONING_AND_MIGRATION.md# NEW
    ├── INSTANCE_OVERRIDE_MODEL.md         # NEW
    ├── RESOURCE_OWNERSHIP.md              # NEW
    └── PERFORMANCE_BENCHMARKS.md           # NEW
```

**Build-system rule:** inspect Level 3 and repository build conventions before adding `CMakeLists.txt`. If Level 3 uses a parent-owned target or source aggregation, extend that authoritative mechanism instead of introducing a duplicate target or duplicate compilation of header-only code.

---

## 6. Public API direction

The exact names should follow GPlatform naming conventions, but the contract should evolve toward result-bearing operations:

```cpp
SceneInstantiationResult Instantiate(
    const SceneTemplateHandle& templateHandle,
    const SceneInstantiationOptions& options);

SceneInstantiationResult Instantiate(
    const SceneSnapshot& source,
    const SceneInstantiationOptions& options);

SceneOperationResult Destroy(SceneInstanceHandle instance);
SceneOperationResult ResetToTemplate(SceneInstanceHandle instance);
SceneOperationResult ApplyOverrides(SceneInstanceHandle instance);
SceneOperationResult RevertOverrides(SceneInstanceHandle instance);
SceneDiffResult CompareWithTemplate(SceneInstanceHandle instance);

SceneTemplateResult RegisterTemplate(
    const SceneSnapshot& source,
    const SceneTemplateMetadata& metadata);

SceneTemplateResult ReplaceTemplate(
    SceneTemplateHandle handle,
    const SceneSnapshot& source,
    TemplateReplacementPolicy policy);
```

The existing bool/string API can remain as a compatibility facade while callers migrate. Do not break higher-level consumers in one unreviewed change.

### Required options

- target world/scene context (when supported);
- component clone policy profile;
- resource rehydration policy;
- template revision pin or migration policy;
- deterministic seed/identity policy;
- activation mode (construct only, initialize, activate);
- cancellation token and progress callback for async/bulk APIs;
- validation strictness;
- optional override payload.

### Required result data

- stable instance handle and persistent ID;
- source template ID and exact revision;
- entity/component counts;
- warnings and structured errors;
- clone/rehydration timing and allocation metrics;
- resource acquisition summary;
- whether publication committed;
- compatibility/migration status.

---

## 7. Functional requirements and acceptance criteria

A production release must satisfy all applicable criteria below.

### Correctness and isolation

- [ ] Two instances have distinct Scene, World, and entity identities.
- [ ] Mutating any instance-owned component cannot mutate the template or another instance.
- [ ] Immutable assets may be shared only through documented safe handles.
- [ ] Every entity reference in copied components is remapped or explicitly declared external.
- [ ] Hierarchy, sibling order, enabled state, and supported scene metadata are preserved.
- [ ] Unsupported components fail with precise diagnostics; no partial instance is published.
- [ ] Failed resource binding releases all acquired resources.
- [ ] Destroying one instance cannot invalidate another instance or its shared immutable assets.

### Template lifecycle

- [ ] Duplicate/empty/invalid IDs are rejected.
- [ ] Template replacement is atomic.
- [ ] Existing instances follow an explicit pin/migrate policy.
- [ ] Template version and dependency metadata are persisted.
- [ ] Nested-template cycles are detected and reported.
- [ ] Instance overrides can be compared, applied, reverted, and serialized.

### Integration

- [ ] SceneManager integration is documented and tested.
- [ ] Renderer, physics, audio, and script integrations use explicit adapters.
- [ ] Editor selection and undo/redo do not bypass core lifecycle transactions.
- [ ] Streaming can suspend/reactivate without losing persistent instance state.
- [ ] Serialization restores stable identity and all required references.

### Reliability, scale, and observability

- [ ] Stress tests cover large entity counts, deep hierarchies, and many concurrent instances.
- [ ] Repeated instantiate/destroy cycles show no unbounded memory/resource growth.
- [ ] Bulk and async operations are cancellable and have bounded memory/queue use.
- [ ] Owner-thread rules are asserted and documented.
- [ ] Performance benchmarks report median and tail latency, allocations, and bytes copied.
- [ ] Structured logs/events identify template, instance, stage, and failure cause.

---

## 8. Test strategy

Add tests in layers; do not rely on a single broad integration test.

1. **Policy unit tests:** every clone policy, unknown component, policy conflict, and forbidden shallow copy.
2. **Reference remapping:** parent/child, sibling, cross-entity references, arrays/maps, cycles, missing targets, external references.
3. **Transaction failure injection:** fail each stage and assert no registry publication and no leaked resource.
4. **Resource adapter tests:** acquire/release symmetry, partial failure rollback, repeated destruction, shared immutable handles.
5. **Template lifecycle:** duplicate IDs, replace, remove, pinned instances, migration and incompatible schema.
6. **Overrides:** property diff, apply, revert, nested changes, add/remove entities, serialization round-trip.
7. **Persistence:** save/load stable IDs, missing asset diagnostics, schema migration, corrupted input.
8. **Integration:** SceneManager, editor undo/redo, streaming, renderer/physics/audio/script adapters.
9. **Stress/performance:** thousands of instances where hardware permits; large entity/component sets; memory and latency distributions.
10. **Determinism:** repeat the same source/options/seed and compare canonicalized scene state and remap outputs.

Tests should be deterministic, isolated, and not depend on an active graphics device unless explicitly testing a renderer adapter.

---

## 9. Performance engineering

Optimize only after correctness and ownership rules are established.

- Share immutable mesh/material/texture/animation assets through asset handles; do not duplicate their payload for every scene instance.
- Use archetype-aware bulk component cloning or contiguous allocation where ECS architecture supports it.
- Pre-size entity storage, remap tables, and component buffers from known counts.
- Avoid repeated hierarchy rebuilds; construct parent relationships in a planned pass and validate once.
- Separate CPU scene construction from renderer/physics resource creation.
- Batch lifecycle notifications after successful publication.
- Provide bulk instantiate/destroy APIs for crowds, vegetation, repeated props, and modular level chunks.
- Cache immutable template dependency plans by template revision.
- Use object pools only when ownership and reset semantics are explicit; pooling must not hide stale state.
- Benchmark simple, medium, and worst-case scenes and compare cold vs warm asset caches.

### Required metrics

`planning_ms`, `entity_create_ms`, `component_clone_ms`, `reference_remap_ms`, `hierarchy_ms`, `resource_bind_ms`, `validation_ms`, `publish_ms`, total latency, peak temporary bytes, persistent bytes per instance, allocations, component counts, hierarchy depth, and resource handles acquired/released.

Do not promise a fixed instance count or frame rate without measurements on named hardware and representative content.

---

## 10. Security and robustness

- Validate all externally supplied IDs, serialized lengths, counts, nesting depth, and asset references.
- Place upper bounds on entity count, hierarchy depth, component payload size, and nested-template depth.
- Detect cyclic dependencies and malformed hierarchies before publication.
- Treat serialized scene/template content as untrusted input.
- Do not deserialize arbitrary executable script payloads as part of generic cloning.
- Ensure cancellation and destruction cannot race with publication.
- Avoid callbacks into arbitrary observers while internal registries are in a partially mutated state.
- Make resource release idempotent and safe under repeated cleanup paths.

---

## 11. Integration contract with neighboring Level 3 systems

Use the existing modules through their public APIs; do not create duplicate authorities.

| Neighboring capability | SceneInstancing integration |
|---|---|
| ECSWorld | Entity/component storage and policy-aware component creation/copy. |
| EntityRelationshipManager | Reference and hierarchy validation/remapping where its contract applies. |
| TransformSystem | Transform data copy and world/local transform invariants. |
| SceneManager | Public facade, scene ownership, active/editor/runtime scene coordination. |
| SceneReferenceManagement | External scene/asset reference resolution and validation. |
| AsyncSceneLoading | Optional asynchronous template preparation and load orchestration. |
| WorldStreaming | Instance activation, suspension, persistence, and eviction policy. |
| WorldPersistence | Stable serialization of templates and instances. |
| TransactionalSceneSave | Atomic save semantics and consistency boundaries. |
| DifferentialSceneSnapshots | Scene diff/override computation, if its public contract supports it. |
| SceneRuntimeSynchronization | Lifecycle and state propagation to runtime consumers. |
| SceneRecovery | Recovery from failed or interrupted operations. |

Respect Level 3 dependency direction: consume lower-level capabilities through public contracts; do not make lower levels depend on SceneInstancing. Same-level dependencies must remain documented and acyclic.

---

## 12. Phased implementation roadmap

### Phase 0 — audit and contract freeze

- [ ] Verify current parent build wiring and actual SceneManager integration.
- [ ] Inventory every component type that can enter a cloned scene.
- [ ] Identify component fields containing EntityIds, asset IDs, raw pointers, handles, callbacks, jobs, or subscriptions.
- [ ] Define clone policies and external resource ownership.
- [ ] Record current API consumers and compatibility constraints.

**Exit gate:** no unknown component ownership behavior remains in the supported clone set.

### Phase 1 — safe clone transaction

- [ ] Introduce clone context and complete reference-remapping registry.
- [ ] Add explicit component clone policies.
- [ ] Add typed result/diagnostic model.
- [ ] Add rollback and resource cleanup hooks.
- [ ] Make publication atomic and event semantics explicit.
- [ ] Preserve the current API through a compatibility facade.

**Exit gate:** failure injection proves no partial instance and no leaked resources.

### Phase 2 — template and instance lifecycle

- [ ] Add template metadata, version, revision, and dependency graph.
- [ ] Add explicit replacement/pinning/migration policies.
- [ ] Add instance lifecycle state machine.
- [ ] Add nested template cycle detection and variants.

**Exit gate:** template evolution cannot silently alter an existing instance.

### Phase 3 — overrides and persistence

- [ ] Add instance delta/override representation.
- [ ] Add compare/apply/revert operations.
- [ ] Add stable serialization and schema migration.
- [ ] Integrate transactional save/load.

**Exit gate:** save/load round-trip preserves instance identity, overrides, and reference integrity.

### Phase 4 — engine subsystem integration

- [ ] Add renderer, physics, audio, and script resource adapters as needed.
- [ ] Integrate editor selection, undo/redo, duplicate, apply/revert, and inspection.
- [ ] Integrate streaming activation/suspension and persistent state.
- [ ] Add diagnostics and resource accounting.

**Exit gate:** all supported subsystems can safely observe and release instance resources.

### Phase 5 — scale and production hardening

- [ ] Add bulk APIs and bounded asynchronous preparation.
- [ ] Add stress, determinism, memory, and performance suites.
- [ ] Profile representative desktop and Android workloads where supported.
- [ ] Tune allocations, caching, and hierarchy construction from measurements.
- [ ] Publish API compatibility and migration guidance.

**Exit gate:** acceptance criteria are met and results are reproducible on documented hardware/toolchains.

---

## 13. Definition of done

SceneInstancing is production-ready only when:

1. The supported component inventory has an explicit clone policy.
2. Entity references are fully remapped or explicitly external.
3. Runtime resources are recreated/released through subsystem adapters.
4. Clone operations are atomic, diagnosable, and rollback-safe.
5. Template versions and instance overrides are supported and persisted.
6. SceneManager, editor, streaming, and persistence integrations are verified.
7. Stress, failure-injection, determinism, and lifecycle tests pass.
8. Benchmarks and memory/resource reports are recorded.
9. Public contracts and migration behavior are documented.
10. No UI-only, stub, or placeholder behavior is represented as implemented.

---

## 14. Engineering rules for future changes

- Keep the single authoritative implementation in this module.
- Do not duplicate SceneInstancing types or create a parallel subsystem elsewhere.
- Prefer small, reviewable changes with tests for each contract.
- Preserve existing callers until a deliberate migration is complete.
- Do not add a component to the supported clone set until its ownership and reference policy is reviewed.
- Never shallow-copy GPU, physics, audio, scripting, thread, or subscription handles.
- Never publish an instance before validation and resource binding complete.
- Never claim a feature, build, test, benchmark, or runtime integration is complete unless it was actually implemented and verified.
- Record unsupported features and platform limitations explicitly.
- Keep the generic core independent from editor UI and graphics API specifics.

---

## 15. References inside GPlatform

- Existing module contract: `docs/SCENE_INSTANCING.md`
- Current public implementation: `include/GPlatform/Scene/SceneInstancingSystem.hpp`
- Current test suite: `tests/SceneInstancingSystemTests.cpp`
- Level architecture: `Levels/Level_3_3D_World_and_Scenes/README.md`
- Neighboring modules to inspect before integration: `ECSWorld`, `EntityRelationshipManager`, `TransformSystem`, `SceneManager`, `SceneReferenceManagement`, `AsyncSceneLoading`, `WorldStreaming`, `WorldPersistence`, `TransactionalSceneSave`, `DifferentialSceneSnapshots`, `SceneRuntimeSynchronization`, and `SceneRecovery`.

**Final assessment:** the current module already has a useful and meaningful foundation for independent scene cloning, including template snapshots, ECS World separation, hierarchy reconstruction, component-copy rejection, registry lifecycle, events, and focused tests. It should be described as a **foundational scene-instancing implementation**, not yet as a complete enterprise/AAA production instancing platform. The highest-value next step is not adding more convenience methods; it is closing the component ownership/reference-remapping/resource-lifetime gaps and making instantiation a fully transactional, versioned, observable operation.
