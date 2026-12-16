# SceneManager — Official Architecture, Gap Analysis & Production Roadmap

> **System:** GPlatform / Level 3 — 3D World and Scenes  
> **Canonical module:** `Levels/Level_3_3D_World_and_Scenes/SceneManager/`  
> **Document type:** Architecture specification, repository audit, gap analysis, implementation plan and acceptance criteria  
> **Status:** Design and static source review; this document does not claim that proposed work has been implemented or runtime-validated.

---

## 1. Executive definition

SceneManager is the orchestration authority for the lifecycle of editable/runtime scenes. It coordinates creation, opening, activation, replacement, saving, Save As, reload, close, lifecycle events, scene-level dependency plans, and the hand-off to dedicated systems for asynchronous loading, instancing, persistence transactions, recovery, cross-scene references and world transitions.

It must **not** become a second ECS, world serializer, asset manager, streaming engine, transaction engine, scene-reference database, command parser, or editor UI. Those capabilities have their own owners. SceneManager should coordinate them through stable public contracts.

The target is a deterministic, failure-safe, observable, testable scene lifecycle service suitable for:
- Large 3D projects with many scenes and substantial world/entity counts.
- Desktop and Android runtime constraints.
- Single-scene replacement and multi-scene/additive workflows.
- Editor isolation, previews and safe commit/discard.
- Long-running sessions, recovery after interruption, and forward-compatible scene files.
- Future multiplayer, collaborative editing and distributed content workflows without prematurely coupling the core manager to networking.

**Professional quality means measurable guarantees, not a large API or a long list of classes.** Every capability must have a clear owner, a documented contract, integration evidence, failure behavior, tests and performance limits.

## 2. Current repository inventory (observed)

The module currently contains:
- `README.md`
- `include/GPlatform/Scene/`
- `src/Scene/`
- `tests/`
- `docs/`

### 2.1 Public headers observed

- `Scene.hpp`
- `SceneManager.hpp`
- `SceneDependencyGraph.hpp`
- `AdditiveSceneManager.hpp`
- `AsyncSceneSaver.hpp`
- `SceneCommandProcessor.hpp`
- `SceneCommandScheduler.hpp`
- `SceneCommandValidation.hpp`
- `CommandParameterExtractor.hpp`
- `SceneRecoverySystem.hpp`
- `StructuralChangeCommandBuffer.hpp`
- `RayIntersection.hpp`

The SceneManager public interface currently exposes scene creation/open/save/save-as/reload/restore/replace/close, lifecycle state and generation, error/dirty state, editor sandbox operations, dependency graph operations, scene template/instance operations, profiling hooks and scheduler observation.

### 2.2 Implementation files observed

- `src/Scene/SceneManager.cpp`
- `src/Scene/SceneCommandProcessor.cpp`

The inspected implementation shows:
- Lifecycle states: `Empty`, `Creating`, `Loading`, `Active`, `Saving`, `Closing`, `Failed`.
- Lifecycle generation tracking and event publication.
- Candidate-scene parsing before replacing the current scene in the synchronous open path.
- Editor sandbox creation through a scene instance, with base-scene/generation/change-cursor checks before access/commit.
- Dependency graph delegation.
- Scene template and instance delegation.
- Save operations delegated to a transactional store, with a recovery checkpoint attempt before overwriting an existing scene file.
- Runtime profiling and scheduler phase observation.
- A dependency graph that rejects self-dependencies and cycles when adding an edge, and can build load/unload orders.

These are source-level observations only. The existence of a method or test does not prove that every caller is wired, that every failure mode is correct, or that the full build passes.

### 2.3 Tests observed

- `AdditiveSceneLoadingTests.cpp`
- `AsyncSceneSavePipelineTests.cpp`
- `SceneCommandParserTests.cpp`
- `SceneIntegrationStressTests.cpp`
- `ScenePickingTests.cpp`

The stress test exercises multiple scene copies, entity isolation, scheduler updates, profiling samples and instance teardown. This is a useful baseline, but not a complete production qualification suite.

### 2.4 Documentation observed

- `ADDITIVE_SCENE_LOADING.md`
- `ASYNC_SCENE_SAVE_LOAD_PIPELINE.md`
- `SCENE_COMMANDS.md`
- `SCENE_RECOVERY_SYSTEM.md`
- `SCENE_SCHEMA_MIGRATION.md`

The module README also defines important ownership boundaries and identifies sibling owners for asynchronous loading, scene references, scene/world transitions, instancing, recovery, transactional save, differential snapshots and transactional command execution.

## 3. Critical architecture and ownership rules

The following ownership rules are mandatory:

| Capability | Canonical owner | SceneManager responsibility |
|---|---|---|
| Entity/component storage and world mutation | `ECSWorld/` | Coordinate scene lifecycle; do not duplicate ECS |
| Transform hierarchy and transforms | `TransformSystem/` | Preserve valid scene/world hand-off |
| Asynchronous scene parsing/loading | `AsyncSceneLoading/` | Request work and activate validated results on the owner thread |
| Additive scene operations | `SceneManager` public orchestration + documented additive contract | Coordinate lifecycle and failure-safe activation; avoid competing loaders |
| Cross-scene references | `SceneReferenceManagement/` | Consume stable reference APIs |
| Scene/world transition choreography | `SceneWorldTransition/` | Expose lifecycle hooks/events and delegate transition policy |
| Scene instancing | `SceneInstancing/` | Own template/instance lifecycle only through its public API |
| Recovery points | `SceneRecovery/` | Request checkpoint/restore; do not reimplement recovery |
| Atomic file commit and rollback | `TransactionalSceneSave/` | Submit save requests and interpret results |
| Differential snapshots | `DifferentialSceneSnapshots/` | Request snapshot services through public contracts |
| World serialization/persistence | `WorldPersistence/` | Coordinate the scene-level persistence boundary; do not serialize ECS internals twice |
| Runtime synchronization | `SceneRuntimeSynchronization/` and `WorldStateSynchronization/` | Publish stable lifecycle events; do not embed transport logic |
| World streaming | `WorldStreaming/` | Coordinate scene identity/lifecycle only; streaming owns cell/region residency |
| Command parsing | `Level_11_Control_Commands_and_Automation/CommandParser/` | Consume typed, validated commands; do not maintain a second parser |
| Transactional command execution | `Level_11_Control_Commands_and_Automation/TransactionalCommandExecution/` | Delegate command batch commit/rollback |
| Editor UI | Level 10 editor modules | Publish APIs/events; no UI dependencies in this module |
| Rendering and GPU resources | Rendering/graphics owners | No graphics API calls or GPU resource ownership in SceneManager |

**Dependency direction:** Level 3 may depend on Level 3 public contracts and lower levels. It must not depend on higher-level editor/UI or automation modules. Same-level dependencies must be documented, public-contract based and acyclic.

### 3.1 Existing ownership inconsistency to resolve

The module README says parsing, parameter extraction and command validation belong exclusively to Level 11's `CommandParser`, and that SceneManager must not maintain a parallel parser or parser tests. However, the observed module inventory still contains `CommandParameterExtractor.hpp`, `SceneCommandValidation.hpp`, `SceneCommandProcessor.hpp`, `SceneCommandProcessor.cpp`, `SceneCommandScheduler.hpp`, `SCENE_COMMANDS.md` and `SceneCommandParserTests.cpp`.

This is an **ownership/documentation conflict**, not proof that all these files are redundant. Audit their actual responsibilities and dependencies. Move only parser/parameter extraction/validation implementation and parser-specific tests to the canonical Level 11 owner. Keep scene-domain command execution adapters here only if they consume typed Level 11 contracts and are explicitly documented as SceneManager integration. Do not create a second parser.

## 4. Gap analysis — priorities

The table below distinguishes confirmed inventory from work that still requires implementation-level verification.

| Priority | Area | Current evidence | Required outcome |
|---|---|---|---|
| P0 | Build/API consistency | Static inspection found a possible declaration/definition mismatch: `SceneManager.cpp` constructor refers to `m_references`, while the inspected `SceneManager.hpp` excerpt does not declare it. | Verify the complete header and build target; fix the real owner/member/API mismatch without adding duplicate ownership. |
| P0 | Command ownership | README ownership rule conflicts with parser-related files/tests in this module. | Establish one canonical parser and one test owner; remove duplication safely. |
| P0 | Lifecycle correctness | State enum, generation, events and candidate activation exist. | Formal transition table, legal-transition enforcement, re-entrancy policy, cancellation semantics, event ordering and invariant tests. |
| P0 | Failure atomicity | Synchronous Open parses a candidate before replacing current scene. | Prove old scene remains usable after every parse/validation/activation failure; make all public operations obey a consistent result contract. |
| P0 | Save correctness | Transactional store and recovery checkpoint are called. | Verify crash consistency, durable flush, atomic replacement semantics per platform, rollback, permissions, disk-full and concurrent-save behavior. |
| P1 | Thread ownership | Async loading is delegated by README. | Explicit owner-thread contract for world mutation, activation, events and GPU/editor consumers; reject stale completions by request/generation token. |
| P1 | Additive lifecycle | Additive manager and tests exist. | Define active vs loaded vs resident vs visible scenes; support partial failure, dependency ordering, unload safety and memory budgets. |
| P1 | Scene identity | String IDs and paths are exposed. | Stable UUIDs, canonical asset identity, path relocation policy, duplicate-ID detection and identity/version separation. |
| P1 | Schema evolution | Schema migration documentation exists. | Versioned schema contract, migration registry, deterministic migrations, validation reports and compatibility fixtures. |
| P1 | Dependency graph | Graph API supports dependency registration and topological order. | Validate stale references, deterministic tie-breaking, removal semantics, graph persistence policy and large-graph complexity. |
| P1 | Editor sandbox | Isolated instance plus source generation/change cursor checks exist. | Explicit conflict result, merge/rebase policy, cancellation, resource lifetime and tests for every invalidation case. |
| P1 | Observability | Lifecycle events and profiler hooks exist. | Structured diagnostics, operation IDs, timings, counters, trace correlation and redacted actionable errors. |
| P1 | Resource lifetime | Scene pool and instance system are used. | Ownership proof, RAII, leak/use-after-free tests, allocator exhaustion behavior and bounded teardown latency. |
| P2 | Performance | Stress test covers 1,200 entities × 8 instances × 30 frames. | Reproducible benchmarks at several scales, memory high-water tracking, load/save latency percentiles and regression budgets. |
| P2 | Security/robustness | Not fully established by inspected files. | Path traversal protection, file-size limits, parser bounds, malformed input fuzzing and safe external asset references. |
| P2 | Platform parity | Repository targets desktop and Android. | Filesystem abstraction, atomic-save capability matrix, path encoding tests and device-class memory/performance budgets. |
| P2 | Developer experience | Several docs exist. | Public API reference, sequence diagrams, troubleshooting, ownership map and runnable examples. |

## 5. Target production architecture

Keep SceneManager as a small orchestration facade over explicit services. Avoid turning it into a monolithic "god object".

### 5.1 Recommended internal responsibilities

1. **SceneRegistry** — stable scene IDs, metadata, canonical locations and duplicate detection. Only add as a separate owner if no existing module already owns this registry.
2. **SceneLifecycleCoordinator** — legal state transitions, operation generation, cancellation and lifecycle invariants.
3. **SceneOperation** — typed result for create/open/activate/save/reload/close; includes operation ID, scene ID, status, diagnostics and timing.
4. **SceneActivationCoordinator** — validates a fully built candidate, checks generation/cancellation, performs owner-thread swap, binds services and publishes events in a defined order.
5. **ScenePersistenceFacade** — thin adapter to WorldPersistence and TransactionalSceneSave; never duplicates serialization or atomic-write logic.
6. **SceneDependencyGraph** — metadata and deterministic load/unload plans; execution belongs to the relevant lifecycle/streaming owner.
7. **SceneEventAdapter** — stable, versioned event contracts; event delivery must not be allowed to corrupt lifecycle state.
8. **SceneDiagnostics** — structured errors, operation tracing and profiling correlation.
9. **EditorSandboxAdapter** — optional editor-only integration through a lower-level interface; core runtime must not depend on Level 10.

If an existing sibling module already implements one of these responsibilities, **reuse its public API rather than adding a duplicate file or subsystem**.

### 5.2 Lifecycle contract

Define and test legal transitions, including failure recovery. Suggested logical flow:

- Empty → Creating → Active
- Empty/Active → Loading → candidate validation → Active
- Active → Saving → Active
- Active → Closing → Empty
- Active → replacement candidate validation → Closing/activation commit → Active
- Any operation failure → structured failure result while preserving the last valid active scene whenever the operation promises atomicity.

Do not use a generic `Failed` state as a substitute for restoring a usable prior state. Record the failed operation in diagnostics, then return the manager to the correct stable state. Define whether `Failed` is transient, observable, or terminal; make that policy explicit.

**Invariants:**
- At most one scene is the primary editable active scene unless a separately documented multi-active model is introduced.
- A failed candidate load never destroys the last valid active scene.
- A stale async completion cannot activate over a newer request.
- World/entity structural mutation occurs only on the owning thread or through the world's supported command buffer.
- Every successful activation increments generation exactly once.
- Every operation has one terminal result and cannot publish contradictory success/failure events.
- Closing a scene invalidates outstanding operations and editor sandboxes tied to its generation.
- No event callback may re-enter lifecycle mutation in an undefined intermediate state.

### 5.3 Typed result model

Replace ambiguous booleans over time with a shared result contract, while preserving compatibility adapters during migration:

- `SceneOperationStatus`: Success, Rejected, Cancelled, NotFound, InvalidData, Conflict, IoError, ResourceExhausted, StaleRequest, InternalError.
- `SceneOperationResult`: status, operationId, sceneId, generation, diagnosticCode, human-readable message, optional path and timing.
- `SceneValidationReport`: errors, warnings, repaired fields (only when repair is explicitly allowed), schema version and source identity.

Never report success merely because a request was queued. Distinguish **accepted**, **completed**, **activated**, **persisted** and **durably committed**.

## 6. Missing contracts and candidate files

These are recommended additions **only after checking for an existing equivalent in SceneManager or sibling modules**. Do not add empty placeholders.

| Candidate path | Purpose | Priority |
|---|---|---|
| `include/GPlatform/Scene/SceneOperationResult.hpp` | Shared typed operation results and diagnostic codes. | P0 |
| `include/GPlatform/Scene/SceneLifecycleContract.hpp` | State transition table, invariants and request/generation tokens. | P0 |
| `docs/SCENE_LIFECYCLE_STATE_MACHINE.md` | Authoritative lifecycle rules and event ordering. | P0 |
| `docs/SCENE_FAILURE_AND_RECOVERY_MATRIX.md` | Failure scenarios, preserved state, rollback and user-visible outcome. | P0 |
| `docs/SCENE_THREADING_AND_CANCELLATION.md` | Thread affinity, async completion, cancellation and stale-request rules. | P0 |
| `tests/SceneLifecycleStateMachineTests.cpp` | Exhaustive legal/illegal transitions and event ordering. | P0 |
| `tests/SceneFailureAtomicityTests.cpp` | Prove old active scene survives failed operations. | P0 |
| `tests/SceneAsyncRaceAndCancellationTests.cpp` | Out-of-order completion, cancellation, close during load, stale generations. | P0 |
| `tests/ScenePersistenceFaultInjectionTests.cpp` | Disk full, permission denied, partial write, crash boundary, failed rename/replace. | P0 |
| `tests/SceneSchemaCompatibilityTests.cpp` | Old-version fixtures, migration chains, unsupported future version. | P1 |
| `tests/SceneDependencyGraphPropertyTests.cpp` | Cycles, deterministic ordering, unregister and large graph behavior. | P1 |
| `tests/SceneSandboxConflictTests.cpp` | Source changes, generation invalidation, commit/discard and conflict reporting. | P1 |
| `tests/SceneResourceLifetimeTests.cpp` | Repeated create/open/close, allocator exhaustion and leak checks. | P1 |
| `tests/SceneMalformedInputFuzzTests.cpp` | Bounded parsing and malformed scene files. | P2 |
| `benchmarks/SceneManagerBenchmarks.cpp` | Repeatable open/save/activation/teardown benchmarks. | P2 |
| `docs/SCENE_MANAGER_API.md` | Public API, ownership and examples. | P2 |
| `docs/SCENE_MANAGER_PERFORMANCE_BUDGETS.md` | Target latency, memory and regression thresholds by platform. | P2 |

A file is considered complete only when it contains a real implementation or meaningful test/documentation content and is wired into the relevant build/test target.

## 7. Persistence and data integrity requirements

SceneManager must rely on the persistence owners while enforcing scene-level guarantees:

- Every saved scene has a stable schema version and stable scene identity.
- Validate required fields, bounds, entity/component references and external resource references before activation.
- Unknown optional fields should be handled according to a documented forward-compatibility policy; unknown required features must fail clearly.
- Migration is deterministic, ordered and testable against real historical fixtures.
- Save must not clear the dirty flag until the persistence owner confirms a successful commit.
- Save As must not change the current path or identity until the destination commit succeeds.
- Concurrent saves to the same scene must be serialized or rejected with an explicit conflict.
- A failed save must preserve the previous valid file and keep the scene dirty.
- Atomic replacement and durable flush semantics must be tested on Windows, Linux and Android storage providers; do not assume identical filesystem behavior.
- Recovery checkpoint creation must have a retention/size policy and must not silently delete the last known-good recovery point.
- Large scene files require bounded memory use; prefer streaming/chunked persistence where the owning persistence module supports it.
- Never load arbitrary external paths without canonicalization, access policy and resource limits.

## 8. Async loading, additive scenes and streaming integration

SceneManager should coordinate, not implement, the async loader or world streamer.

Required behavior:
- Separate CPU parsing/decompression from owner-thread world creation/activation.
- Use operation IDs and generation tokens; ignore stale completions.
- Cancellation must release temporary allocations and references safely.
- Progress must report meaningful stages (resolve, read, decode, validate, dependency resolve, prepare, activate), not invented percentages.
- Define additive semantics: loaded, initialized, active, visible, resident and unload-pending are distinct concepts.
- Additive activation must have a rollback/cleanup plan if one dependency fails.
- Unload order must respect reverse dependencies and active references.
- Streaming must obey explicit memory budgets, prioritization, hysteresis and back-pressure in its own module.
- Avoid blocking the render/game thread for file I/O, parsing or decompression.
- Activation and world structural changes must be scheduled at a safe frame boundary.

## 9. Scene dependency graph requirements

The existing graph already offers registration, dependency insertion/removal, cycle detection and load/unload ordering. Strengthen it with:

- A documented edge meaning and direction.
- Deterministic ordering independent of hash-map iteration.
- Explicit handling of unknown/stale dependencies.
- Safe unregister rules for both incoming and outgoing edges.
- Graph validation before execution, not just at edge insertion.
- Large graph tests and complexity measurements.
- Optional dependency types (hard, soft, editor-only, runtime-only) only if actual product requirements demand them.
- Clear separation between dependency metadata and actual load/unload execution.

## 10. Editor isolation and sandbox contract

The existing sandbox approach is valuable: clone the source scene, track source identity/generation/change cursor, then commit or discard. It must be hardened:

- Return a typed conflict if the source changed; do not silently overwrite.
- Preserve sandbox data after a rejected commit so the editor can export, retry or discard it.
- Define merge/rebase behavior separately; never attempt an implicit lossy merge.
- Validate the candidate before commit.
- Commit must be atomic from the editor's perspective.
- Sandbox destruction must release all owned resources and profiler registrations.
- A closed/reloaded/replaced source scene invalidates its sandbox deterministically.
- Runtime builds must not acquire a dependency on editor UI code.

## 11. Performance and scalability qualification

The existing stress test is a starting point, not a performance certification. Establish a repeatable benchmark matrix:

| Scenario | Suggested test scale |
|---|---|
| Small scene | 100 entities |
| Medium scene | 10,000 entities |
| Large scene | 100,000 entities |
| Very large stress fixture | 500,000+ entities, subject to device memory |
| Instances | 1 / 8 / 32 / 64 where memory permits |
| Repeated lifecycle | 1,000 create/open/close/save cycles |
| Dependency graph | 100 / 1,000 / 10,000 nodes |
| Async races | Many overlapping requests with deterministic completion reordering |

Measure:
- p50/p95/p99 open, validate, activate, save and close latency.
- Peak and retained memory per scene and per instance.
- Allocations and copies per operation.
- Main-thread time and frame-time spikes.
- Save throughput and recovery overhead.
- Cancellation latency and cleanup completeness.
- Resource leaks and allocator high-water marks.

Do not hard-code one universal budget for desktop and Android. Define device classes and budgets based on actual target hardware, then enforce regression thresholds in local/CI tests as configured by the repository owner.

## 12. Security and malformed-data resilience

- Canonicalize paths and prevent traversal outside permitted project/content roots.
- Bound file size, nesting depth, string length, entity count, component count and collection sizes before allocation.
- Reject integer overflow, NaN/Inf values where invalid, duplicate IDs and invalid references.
- Use safe parsing APIs; avoid unsafe deserialization of arbitrary object graphs.
- Fuzz the parser and migration layer with malformed/truncated/oversized files.
- Treat scene metadata and external asset paths as untrusted input.
- Produce diagnostic codes without leaking sensitive filesystem details to user-facing surfaces.
- Define trusted vs untrusted scene packages and integrity verification if scenes can be downloaded/shared.

## 13. Observability and diagnostics

Every scene operation should be traceable with:
- Operation ID and parent request ID.
- Scene ID, generation and source/destination path (redacted where necessary).
- Requested operation and lifecycle transitions.
- Start/end timestamps and stage durations.
- Result status and stable diagnostic code.
- Cancellation/failure reason.
- Resource counts and memory deltas when profiling is enabled.

Events must be versioned, documented and published only after the corresponding state invariant is true. Event-bus exceptions must not roll back or corrupt a completed scene operation. Avoid publishing references to short-lived stack objects or mutable internal pointers.

## 14. Platform and integration requirements

### Desktop
- Native filesystem path handling and Unicode path tests.
- Atomic replace and durable write behavior verified on supported filesystems.
- Large-scene memory and I/O benchmarks.
- Editor sandbox and undo/redo integration through public contracts only.

### Android
- Scoped-storage/content-URI handling through a platform storage adapter; do not assume every scene is a normal filesystem path.
- Cancellation on activity/lifecycle shutdown and safe background worker ownership.
- Low-memory callbacks and memory-budget-aware load/instance policies.
- No graphics context or UI thread dependency in parsing/persistence.
- Device tests for interrupted writes, app backgrounding and storage permission changes.

### Cross-platform
- Same scene schema and lifecycle semantics.
- Platform-specific storage adapters behind a stable interface.
- Explicit capability reporting where atomic replace, durable flush or file locking differs.
- No platform-specific behavior hidden behind silent fallback.

## 15. Implementation roadmap (ordered)

### Phase 0 — Audit and correctness gate
1. Inspect the full SceneManager header/source and all build target declarations.
2. Resolve the possible `m_references` declaration/ownership mismatch.
3. Build the SceneManager target and its direct dependents locally; record exact commands/results.
4. Reconcile the command-parser ownership conflict with Level 11.
5. Map every public method to implementation, caller, owner and tests.
6. Verify sibling module contracts before adding any new class.

**Exit criteria:** no unresolved compile/API mismatch; one parser owner; documented dependency graph; no duplicate subsystem ownership.

### Phase 1 — Lifecycle correctness
1. Specify legal state transitions and invariants.
2. Introduce typed operation results without breaking consumers abruptly.
3. Make candidate validation and activation atomic.
4. Define event ordering and re-entrancy restrictions.
5. Add failure-atomicity, transition and event-order tests.

**Exit criteria:** every operation has deterministic success/failure behavior; failed candidate operations preserve the previous active scene.

### Phase 2 — Async and additive reliability
1. Formalize async request tokens and cancellation.
2. Add stale completion/race tests.
3. Define additive loaded/active/resident states and partial-failure cleanup.
4. Integrate safe frame-boundary activation.
5. Connect streaming only through its public contract.

**Exit criteria:** no stale activation, no leaked temporary scene, no undefined partial additive state.

### Phase 3 — Persistence and recovery qualification
1. Verify save transaction implementation and platform guarantees.
2. Add fault injection and crash-boundary tests.
3. Complete schema migration fixtures and compatibility policy.
4. Add bounded/streaming persistence if measurements justify it.
5. Validate recovery retention and restoration behavior.

**Exit criteria:** prior valid data survives every simulated failed commit; dirty/path state changes only after successful commit.

### Phase 4 — Editor sandbox and references
1. Harden conflict reporting and candidate validation.
2. Define preserve/retry/discard behavior after conflicts.
3. Verify reference fix-up through SceneReferenceManagement.
4. Test close/reload/replacement invalidation.
5. Keep editor-specific code out of runtime dependencies.

**Exit criteria:** no silent lost edits, dangling references or stale sandbox commit.

### Phase 5 — Performance, security and release qualification
1. Add benchmark matrix and platform budgets.
2. Add fuzzing, resource-limit and malformed-file tests.
3. Test desktop and Android storage adapters.
4. Add diagnostics/tracing and operational documentation.
5. Run all relevant local tests and report exact evidence.

**Exit criteria:** measured performance, bounded resource use, documented platform behavior and reproducible regression tests.

## 16. Definition of Done

SceneManager is not production-ready merely because it compiles or exposes APIs. A feature is complete only when all applicable conditions are met:

- [ ] Canonical ownership is documented; no duplicate implementation exists.
- [ ] Public contract and dependency direction are documented.
- [ ] Real implementation is integrated into the actual runtime/editor call path.
- [ ] Invalid input and all failure paths have explicit outcomes.
- [ ] Failure atomicity is demonstrated by tests.
- [ ] Thread ownership, cancellation and object lifetime are proven.
- [ ] Persistence behavior is tested under injected I/O failures.
- [ ] Schema compatibility and migration are tested with fixtures.
- [ ] Desktop and Android behavior is verified where applicable.
- [ ] Performance and memory are measured at representative scales.
- [ ] Diagnostics identify the failing operation and stage.
- [ ] No placeholder, fake success path or unconnected UI/API is presented as complete.
- [ ] Build/test/runtime claims are reported only when actually executed.
- [ ] Documentation reflects the code that is truly integrated.

## 17. Repository execution and change-control rules

These project rules are mandatory for all future GPlatform changes:
- Official repository: `https://github.com/melissaslimane2020/GPlatform`.
- Make all changes directly on `main` only.
- Do not create, switch to, push to, or merge from another branch.
- After pushing any change, do not run, trigger, rerun or otherwise initiate GitHub Actions or any workflow. The repository owner starts workflows manually.
- Do not claim a build, test, runtime check or visual validation unless it was actually performed and its result is known.
- Do not call work implemented unless it is integrated and reachable from the real application/runtime path.
- Prefer a real source-code correction over a workflow-only action.

## 18. Final architectural recommendation

The best design is **a thin, deterministic Scene Lifecycle Coordinator with explicit typed operations**, delegating specialized work to the canonical sibling modules. Prioritize correctness and ownership before adding more features. The highest-risk items from this review are (1) the possible header/source member mismatch, (2) the command parser ownership contradiction, and (3) proving failure atomicity and async race safety.

Do not add every candidate file at once. First audit the existing equivalent contracts, then implement one phase at a time, with tests and measured evidence. This avoids architecture inflation, duplicate managers and fragile coupling.

---

## Review scope and limitations

This document is based on repository tree inspection, the module README, selected public headers, selected implementation code and selected tests available during this review. It is not a full repository build, full code review, runtime profiling session, Android device test or filesystem fault-injection run. Items marked as gaps are requirements to verify or implement, not assertions that the feature is definitely absent. Update this document whenever implementation evidence changes.
