# Scene & World Transition — Architecture Audit and Production Roadmap

**System:** 28 — Scene & World Transition  
**Canonical owner:** `Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition/`  
**Repository:** `melissaslimane2020/GPlatform`  
**Target branch:** `main` only  
**Document status:** Architecture assessment and implementation specification; not a claim that the roadmap is implemented.

---

## 1. Executive assessment

SceneWorldTransition is the orchestration boundary that moves the application from one active scene or world to another without allowing partially loaded content, failed persistence, or lifecycle errors to corrupt the currently usable experience.

The current module is a meaningful functional foundation, not an empty placeholder. It already has two complementary paths:

1. **Resident-world switching** through `WorldTransitionSystem`, coordinating `MultiWorldManager`, world lifecycle, optional outgoing-world snapshots, activation, and transition events.
2. **Asynchronous scene transition** through `SceneTransitionFramework`, coordinating `AsyncSceneLoader`, worker-side preparation, owner-thread activation in `Tick()`, fade phases, cancellation, progress snapshots, and events.

The implementation should not be described as a complete production-grade transition platform yet. The most important remaining work is to formalize the transaction and lifecycle guarantees, unify the two paths behind one request/diagnostic contract, harden cancellation and lifetime safety, define policy for concurrent world/scheduler activity, and complete renderer/audio/UI integration contracts with deterministic automated coverage.

**Overall assessment:** solid initial orchestration and test foundation; production hardening and cross-system integration remain.

## 2. What the system owns

This module is the sole authority for the *workflow* of scene/world transitions:

- Transition request validation and admission.
- Transition state machine and phase progression.
- Coordination of outgoing and incoming scene/world lifecycle.
- Snapshot/save preconditions required by a transition.
- Asynchronous load request coordination and owner-thread commit timing.
- Cancellation and failure outcomes.
- Transition progress and status snapshots.
- Transition-specific events and diagnostics.
- The contract presented to rendering, audio, UI, gameplay, and higher-level editor/runtime consumers.
- Transition-specific tests, documentation, and compatibility policy.

It must **not** duplicate the underlying responsibilities of neighboring systems.

### Ownership boundaries

| System | Owns | SceneWorldTransition may do |
|---|---|---|
| SceneManager | Scene data, scene serialization/open/save, candidate-scene activation | Request a handoff and coordinate when activation is allowed |
| AsyncSceneLoading | Background parsing/preparation, request status, cancellation and owner-thread commit primitive | Drive and observe the loader through its public API |
| ECSWorld / MultiWorldManager | World storage, entity/component data, resident-world registry and active-world primitive | Coordinate lifecycle and active-world changes |
| WorldLifecycle | Initialize/start/pause/resume/stop/destroy semantics | Apply a transition policy using lifecycle APIs |
| WorldPersistence | Durable snapshots and restore guarantees | Request snapshots and react to their result |
| SystemScheduler | System ordering, ticking and owner-thread scheduling | Request safe-point coordination; never replace scheduler ownership |
| Renderer / UI | Drawing, compositing, widgets and presentation | Publish visual state such as overlay opacity and transition status |
| Audio | Audio device/mixer and playback | Publish transition cues or request fades through its own public API |

The module must not introduce a reverse dependency from any lower-level owner to this Level 3 module.

## 3. Existing implementation observed

The following assessment is based on the current `main` source files inspected for this document. It is a source review, not a build or runtime validation.

### 3.1 Public interfaces

**`include/GPlatform/Scene/WorldTransitionSystem.hpp`**

Observed capabilities:

- `TransitionToWorld(targetId, options)` validates the target and its lifecycle resources.
- Handles a no-op transition to the already-active world.
- Supports optional outgoing-world snapshot through `WorldPersistenceSystem`.
- Initializes/starts a Created or Ready target and resumes a Paused target.
- Optionally pauses a running outgoing world.
- Calls `MultiWorldManager::SetActiveWorld` and attempts rollback when activation fails.
- Publishes Preparing, SnapshotSaved, TargetActivated, Completed and Failed events.
- `TransitionToScene(...)` protects dirty outgoing scene data by saving or snapshotting before opening the target.

**`include/GPlatform/Scene/SceneTransitionFramework.hpp`**

Observed capabilities:

- Defines Idle, FadeOut, WaitingForLoad, FadeIn, Completed, Failed and Cancelled phases.
- Validates target path and finite, non-negative fade durations.
- Rejects a second active transition.
- Uses `AsyncSceneLoader` for background scene preparation.
- Performs loader pumping/scene activation from `Tick()`, documented for the SceneManager owner thread.
- Exposes request ID, phase, progress, overlay alpha, target path, error and terminal status.
- Supports cancellation while fading out or waiting for loading.
- Publishes `SceneTransitionChangedEvent` snapshots.
- Preserves the current scene when the target load fails, relying on the loader's candidate/commit contract.

### 3.2 Tests observed

The module contains:

- `tests/WorldTransitionSystemTests.cpp`
- `tests/SceneTransitionFrameworkTests.cpp`

The world tests visibly exercise resident ECS state preservation, lifecycle switching, transition events and non-destructive invalid-target behavior. The framework test file is present and registered in CMake. The full test contents should be expanded into the coverage matrix in section 10.

### 3.3 Build integration observed

The module has a `CMakeLists.txt` defining:

- `GPlatformWorldTransitionTests`
- `GPlatformSceneTransitionFrameworkTests`
- CTest entries `GPlatform.WorldTransitions` and `GPlatform.SceneTransitionFramework`

The targets use the module include directory, SceneManager include directory and `GPlatformRuntime`.

**Integration verification still required:** confirm that the root CMake configuration includes this module exactly once, that all consumers include the module's public headers rather than legacy copies, and that all test targets compile and run on the supported Windows/MSVC configuration.

## 4. Important gaps and risks to resolve

The points below are engineering review findings and recommended work. They are not assertions that every listed defect has already manifested in production.

### P0 — Correctness and safety

1. **One explicit transition transaction.** The two public paths currently expose different result and status models. Define one canonical request/result/diagnostic vocabulary and make world and scene transitions adapters over it without merging their distinct ownership responsibilities.
2. **Lifecycle rollback completeness.** Specify and test every failure point: snapshot failure, target initialization failure, target start/resume failure, outgoing pause failure, active-world switch failure, loader failure, cancellation and owner invalidation. Restore the previous active world and its prior lifecycle state whenever the underlying owners permit it.
3. **Scheduler safe point.** Define exactly when the outgoing world stops receiving gameplay ticks and when the incoming world begins. Prevent a frame in which both worlds are unintentionally simulated, or neither is updated indefinitely. Integrate through SystemScheduler's public contract.
4. **Thread-affinity enforcement.** Owner-thread-only operations should be asserted or rejected with a structured error, not merely documented. Worker threads may parse and prepare immutable candidate data; they must not mutate SceneManager/ECS state.
5. **Lifetime safety.** The framework retains a non-owning SceneManager pointer during an active request. Specify the lifetime contract and add a safe invalidation/shutdown path so destruction of the manager, loader, job system, or event bus cannot leave a dangling operation.
6. **Cancellation race semantics.** Define cancellation before worker start, during parsing, after preparation, while awaiting owner-thread commit, during fade-in, and after commit. Cancellation after the irreversible commit must have an explicit result (for example, rejected/too-late), not pretend to roll back an already activated scene.
7. **Commit atomicity.** A candidate scene/world must become visible only after all required validation and resource preparation succeed. A failed commit must leave the outgoing scene/world usable and its active identity unchanged.
8. **Exception and allocation safety.** Cover exceptions from loader submission, persistence, lifecycle providers, event publication and callbacks. A failed diagnostic/event callback must never corrupt the transaction.
9. **Dirty-data policy.** Replace implicit save behavior with an explicit policy: Save, Snapshot, Discard (only with explicit caller authorization), or Reject. Report which policy was applied and the resulting durable path/version.
10. **Re-entrancy.** Prevent event subscribers or callbacks from starting conflicting transitions while the current transaction is between state changes. Queue or reject re-entrant requests deterministically.

### P1 — Production capability

11. **Unified transition request identity.** Use monotonic request IDs and correlation IDs across scene, world, loader, persistence, event and log records.
12. **Structured diagnostics.** Provide stable error codes, phase, recoverability, source subsystem, request ID and safe user-facing message; do not rely on free-form strings alone.
13. **Progress semantics.** Document whether progress measures loading, transition phases or total work. Avoid reporting a false 50% plateau as meaningful load progress. Expose separate preparation and presentation progress when accurate loader progress is available.
14. **Transition policies.** Support configurable policies for pause/freeze, save, snapshot, preload, activation and cleanup, with conservative defaults.
15. **Preloading and warm-up.** Allow destination assets/resources to be prepared before the visible handoff, while keeping activation on the required owner thread.
16. **Timeouts and watchdogs.** Add configurable preparation/commit deadlines and clear timeout outcomes. Timeouts must not free resources still owned by workers.
17. **Memory/resource budget.** Define peak-memory rules when outgoing and incoming scenes coexist, including temporary asset duplication and GPU resource readiness.
18. **Presentation contract.** Define overlay ownership, alpha/color/easing, aspect ratio, reduced-motion behavior, accessibility text, loading indicators, failure screen and input blocking. The renderer draws; this module only exposes stable presentation state.
19. **Audio transition contract.** Publish lifecycle events or commands for mixer-owned crossfades and transition cues; do not directly own audio implementation.
20. **Input and gameplay gating.** Define which input is accepted during transition, what happens to pause/menu/system input, and how input focus is restored on success/failure/cancel.
21. **Multi-world policy.** Define whether inactive resident worlds remain paused, suspended, or eligible for background simulation, and how scheduler registrations, timers, physics and subscriptions behave.
22. **Observability.** Add transition counters, duration histograms, phase timings, cancellation/failure counts, loader queue wait, commit latency and peak-memory telemetry.
23. **Versioned public contract.** Document compatibility, event evolution, serialized transition metadata (if any), and migration expectations for higher-level consumers.

### P2 — Scale and advanced features

24. **Additive transitions.** Support additive scene layers only if the SceneManager contract supports them; define ownership, duplicate IDs, unload order and shared services.
25. **Portal/streaming handoff.** Coordinate with WorldStreaming for prefetch hints and seamless region/portal transitions without moving streaming ownership here.
26. **Transition graph.** Optional validated transition graph with named destinations, guards, priorities and fallback routes. Keep gameplay rules outside the core state machine.
27. **Network-aware transitions.** If multiplayer is introduced, add authority, readiness barriers, synchronized transition IDs and rollback/timeout policy in a separate adapter.
28. **Replay/determinism.** Record deterministic transition decisions and request metadata for replay/debugging without serializing transient pointers or platform handles.

## 5. Recommended target architecture

Adopt a small, explicit orchestration core with adapters to existing lower-level owners. Avoid a giant manager that takes ownership of loading, persistence, rendering, audio, ECS and scheduling.

### 5.1 Logical architecture

```text
Gameplay / Editor / Application
          |
          v
  ITransitionService
          |
          v
 TransitionCoordinator  ---- TransitionPolicy
          |
          +---- TransitionStateMachine
          |
          +---- ITransitionDiagnostics
          |
          +---- ITransitionEventSink
          |
          +---- ISafePointScheduler
          |
          +---- ITransitionPresentation (state contract only)
          |
          +---- ISceneTransitionAdapter
          |          |
          |          +---- SceneManager
          |          +---- AsyncSceneLoader
          |
          +---- IWorldTransitionAdapter
                     |
                     +---- MultiWorldManager
                     +---- WorldLifecycle
                     +---- WorldPersistence
```

The interfaces above are proposed contracts, not existing files or implemented classes.

### 5.2 Core request model

A request should carry:

- `requestId` and optional parent/correlation ID.
- Target kind (scene or resident world).
- Stable target identifier/path.
- Transition policy (save/snapshot/discard/reject; pause/freeze; preload; timeout).
- Presentation profile (fade durations, easing, overlay style key, reduced-motion behavior).
- Caller/source metadata (gameplay, editor, menu, portal, recovery).
- Cancellation token/handle with clearly defined commit boundary.

Do not store raw pointers in serialized requests. Runtime adapters may hold short-lived references under explicit lifetime rules.

### 5.3 Canonical state machine

Recommended states:

```text
Idle
  -> Validating
  -> PreparingOutgoing
  -> PreparingIncoming
  -> WaitingForSafePoint
  -> Committing
  -> Activating
  -> Presenting
  -> Completed

Any pre-commit state -> Cancelling -> Cancelled
Any recoverable failure -> RollingBack -> Failed
Any non-recoverable host shutdown -> Aborted
```

State changes must be validated by a transition table. Terminal states must be immutable for a request. A new request receives a new ID. Define whether a new request queues, replaces, or is rejected while another is active; default recommendation: reject by default and allow explicit queue/replace policy.

### 5.4 Transaction boundaries

Separate the operation into three boundaries:

- **Prepare:** validate target, resolve dependencies, save/snapshot outgoing data according to policy, parse destination and prepare resources. No active-scene/world mutation.
- **Commit:** execute at the owner-thread safe point; swap active identity and lifecycle state atomically through existing owners.
- **Present/cleanup:** run fade-in, publish completion, release temporary resources, and record diagnostics.

A failed Prepare must not alter active state. A failed Commit must restore the previous usable state or return a structured fatal recovery result. A presentation failure must not undo an already committed scene.

### 5.5 Public result and diagnostics

Use typed status and error codes. At minimum distinguish:

- InvalidRequest
- TargetNotFound
- TargetNotReady
- OutgoingSaveFailed
- SnapshotFailed
- PreparationFailed
- CancelledBeforeCommit
- CancellationTooLate
- SafePointUnavailable
- CommitFailed
- RollbackFailed
- OwnerExpired
- TimedOut
- ResourceBudgetExceeded
- InternalFailure

Each result should include request ID, source/target identity, terminal state, whether commit occurred, whether rollback succeeded, elapsed durations and any snapshot/save reference. Avoid reporting success solely because a fade animation finished.

## 6. Recommended module layout

Keep all transition-owned implementation, tests and docs in this directory. Add real files only when their contracts and consumers are ready; do not create empty placeholder files.

```text
SceneWorldTransition/
├── README.md
├── CMakeLists.txt
├── include/GPlatform/Scene/Transition/
│   ├── TransitionTypes.hpp
│   ├── TransitionRequest.hpp
│   ├── TransitionResult.hpp
│   ├── TransitionPolicy.hpp
│   ├── TransitionSnapshot.hpp
│   ├── ITransitionService.hpp
│   ├── ITransitionDiagnostics.hpp
│   └── TransitionEvents.hpp
├── include/GPlatform/Scene/
│   ├── WorldTransitionSystem.hpp              # existing; retain compatibility facade
│   └── SceneTransitionFramework.hpp            # existing; retain compatibility facade
├── src/
│   ├── TransitionCoordinator.cpp
│   ├── TransitionStateMachine.cpp
│   ├── TransitionDiagnostics.cpp
│   ├── SceneTransitionAdapter.cpp
│   └── WorldTransitionAdapter.cpp
├── tests/
│   ├── WorldTransitionSystemTests.cpp           # existing
│   ├── SceneTransitionFrameworkTests.cpp        # existing
│   ├── TransitionStateMachineTests.cpp
│   ├── TransitionCoordinatorTests.cpp
│   ├── TransitionFailureInjectionTests.cpp
│   ├── TransitionConcurrencyTests.cpp
│   ├── TransitionLifetimeTests.cpp
│   ├── TransitionPersistenceIntegrationTests.cpp
│   └── TransitionPerformanceTests.cpp
└── docs/
    ├── SCENE_WORLD_TRANSITION_ARCHITECTURE.md
    ├── SCENE_TRANSITION_STATE_MACHINE.md
    ├── SCENE_TRANSITION_FAILURE_AND_RECOVERY.md
    ├── SCENE_TRANSITION_INTEGRATION_CONTRACTS.md
    ├── SCENE_TRANSITION_PERFORMANCE_BUDGETS.md
    └── SCENE_WORLD_TRANSITION_SYSTEM_AUDIT_AND_ROADMAP.md
```

This is a target layout. The existing public headers/tests remain authoritative until a deliberate compatibility-preserving migration is implemented.

## 7. Runtime integration sequence

The recommended runtime sequence is:

1. Caller submits a validated transition request.
2. Coordinator allocates a request ID and rejects/queues according to concurrency policy.
3. Outgoing-state policy is resolved (save/snapshot/discard/reject).
4. Destination preparation starts asynchronously where safe.
5. Renderer/UI receives presentation state; input policy is applied.
6. Coordinator waits for the scheduler/SceneManager owner-thread safe point.
7. Candidate activation or world activation is committed through the owning subsystem.
8. On commit failure, the coordinator invokes the documented rollback path.
9. On success, presentation completes and the destination receives normal runtime ticks.
10. Temporary resources are released only after no worker, renderer or ECS consumer can reference them.
11. A terminal result and diagnostics record are published exactly once.

No renderer, audio, UI or gameplay subsystem should directly mutate transition internals.

## 8. Failure and recovery requirements

Every failure must have a defined user-visible outcome and a machine-readable diagnostic.

| Failure point | Required behavior |
|---|---|
| Invalid/empty target | Reject before changing outgoing state |
| Target missing/unreadable | Keep outgoing scene/world active |
| Dirty outgoing scene cannot be saved | Reject unless caller explicitly chose another permitted policy |
| Snapshot write/verification fails | Do not commit destination |
| Worker parse/validation fails | Keep outgoing scene active; present recoverable error |
| Cancellation before commit | Cancel worker safely, release staged resources, restore input/presentation |
| Cancellation after commit | Return CancellationTooLate or complete; never claim rollback |
| Target initialization/start fails | Restore outgoing lifecycle/active identity |
| Safe point not reached before deadline | Time out without unsafe cross-thread mutation |
| Active-world swap fails | Restore outgoing pause/running state and target prior state |
| Rollback fails | Emit fatal recovery diagnostic and preserve enough state for recovery tooling |
| Event subscriber throws | Isolate subscriber failure; transaction continues |
| Renderer unavailable | Complete or fail according to explicit headless/presentation policy; do not corrupt world state |
| Application shutdown | Cancel/abort outstanding work and join/retire worker-owned resources safely |

## 9. Performance and quality targets

Establish measured budgets per platform instead of hardcoding unsupported universal numbers.

Measure at least:

- Request-to-worker-start latency.
- Scene parse and validation duration.
- Resource preparation and upload duration.
- Safe-point wait duration.
- Commit duration.
- Total blackout/fully-covered duration.
- Peak additional CPU and GPU memory while old and new content coexist.
- Frame-time spikes during activation.
- Cancellation latency.
- Cleanup and resource-retirement duration.

Targets should be set from representative project scenes on minimum-spec Windows hardware and the intended future platforms. The transition coordinator must not block the render/game thread on file I/O, asset decoding or unbounded worker waits.

## 10. Required test and verification matrix

### State-machine unit tests

- Every allowed transition and every forbidden transition.
- Terminal-state immutability.
- Duplicate request and re-entrant request policy.
- Zero-duration fades, large delta time, zero delta time and invalid/non-finite delta time.
- Progress monotonicity and phase-specific progress semantics.
- Exactly-once terminal event publication.

### World lifecycle integration tests

- Created, Ready, Paused and Running target states.
- Missing target and missing lifecycle resources.
- Same-world no-op behavior.
- Outgoing pause enabled/disabled policy.
- Initialization/start/resume failure injection.
- Active-world switch failure and complete rollback.
- Entity/component state, scheduler registrations and subscriptions preserved.
- Snapshot success/failure and outgoing world with no active source.

### Scene-loading integration tests

- Worker success/failure/cancel.
- Target deleted or changed during preparation.
- Owner-thread commit enforcement.
- Current scene remains active until commit.
- Failed candidate does not partially replace current scene.
- Dirty outgoing scene policies.
- Save/snapshot failure.
- SceneManager destruction/shutdown during outstanding request.
- JobSystem shutdown and worker completion races.

### Concurrency and robustness

- Cancel at every phase and at commit boundary.
- Re-entrant requests from event subscribers.
- Event sink throwing.
- Multiple simultaneous callers.
- Repeated rapid transitions.
- Lifetime invalidation and shutdown.
- Fault injection for allocation, filesystem, loader, lifecycle and commit failures.
- Thread sanitizer / address sanitizer where supported by the toolchain.

### End-to-end and performance

- Real game loop with renderer overlay and input gating.
- Audio fade integration through the audio owner.
- Transition from menu to gameplay and gameplay to menu.
- Resident world switch while preserving outgoing world.
- Large scene with measured frame-time and peak-memory.
- Long-running repeated transitions with leak/resource-retirement checks.

**Verification reporting rule:** distinguish source inspection, compile, unit test, integration test, runtime validation and performance measurement. Never report a level as verified when only its source was reviewed. This document's creation does not execute tests or workflows.

## 11. Phased implementation roadmap

### Phase A — Contract and correctness (highest priority)

- Define typed request/result/error/state contracts.
- Document transaction and commit boundary.
- Add owner-thread checks and explicit safe-point integration.
- Complete lifecycle rollback and cancellation semantics.
- Add lifetime-safe shutdown/invalidation behavior.
- Add failure-injection tests for every transaction boundary.

**Exit criteria:** no known transition path can partially replace the active scene/world on a preparation failure; cancellation and rollback outcomes are explicit and tested.

### Phase B — Unified coordinator and adapters

- Introduce coordinator/state machine behind compatibility facades.
- Add scene and resident-world adapters.
- Add correlation IDs, structured diagnostics and exactly-once terminal events.
- Preserve current public entry points until all consumers migrate.

**Exit criteria:** one canonical state/result contract; existing callers continue to compile through documented compatibility APIs.

### Phase C — Runtime presentation and input integration

- Connect overlay state to the renderer's real frame pipeline.
- Add input gating/restoration and loading/failure UI contract.
- Add audio transition event integration.
- Define headless mode and reduced-motion behavior.

**Exit criteria:** end-to-end transitions work in the actual application loop; no mock-only UI or unconsumed presentation properties.

### Phase D — Performance and advanced workflows

- Add preloading/resource warm-up, budgets, timeouts and telemetry.
- Coordinate with WorldStreaming for prefetch.
- Add optional additive/portal/network adapters only when their owner contracts are ready.

**Exit criteria:** measured performance budgets, stable repeated transitions, and no ownership duplication.

## 12. Definition of done

The system is production-ready only when all applicable criteria are demonstrated:

- [ ] One authoritative implementation exists in this module; no duplicate transition owner remains elsewhere.
- [ ] Public contracts and ownership boundaries are documented.
- [ ] Scene and world transitions share a coherent request/result/diagnostic model.
- [ ] State machine rejects invalid transitions and re-entrancy safely.
- [ ] Worker preparation and owner-thread commit are enforced.
- [ ] Save/snapshot/discard/reject policy is explicit and auditable.
- [ ] Commit is atomic from consumers' perspective.
- [ ] Every failure and cancellation point has deterministic behavior.
- [ ] Rollback restores active identity and lifecycle state, or emits an explicit fatal recovery result.
- [ ] Manager/job/event lifetimes are safe during active work and shutdown.
- [ ] Scheduler, renderer, input and audio integration are real and exercised.
- [ ] Tests cover unit, failure injection, concurrency, integration and stress paths.
- [ ] Windows/MSVC build and CTest results are recorded from an actual run.
- [ ] Performance and memory budgets are measured on representative scenes.
- [ ] Higher-level consumers and compatibility impact are documented.

## 13. Repository and implementation governance

- This module remains at `Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition/` as its sole authoritative home.
- Do not create a parallel implementation under legacy `src/`, `include/`, `tests/` or another level. Shared dependencies remain owned by their existing modules.
- Keep dependency direction acyclic: Level 3 can consume its own level and lower levels, never higher levels.
- Add CMake targets and tests in the module's CMake file; root CMake should include the module once.
- Preserve compatibility through explicit adapters/deprecation periods, not duplicate state machines.
- Every new feature must be connected to its real runtime consumer; no UI-only controls, empty classes, fake success paths or placeholder implementations.
- Record exact build/test commands and outcomes. If not run, state that clearly.
- All repository changes for this project are to be committed directly to `main`; do not create or switch branches.
- After a push, do not run, dispatch, rerun or otherwise trigger GitHub Actions/workflows. The repository owner runs workflows manually.

## 14. Source files reviewed for this assessment

- `README.md`
- `Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition/README.md`
- `Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition/CMakeLists.txt`
- `Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition/include/GPlatform/Scene/WorldTransitionSystem.hpp`
- `Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition/include/GPlatform/Scene/SceneTransitionFramework.hpp`
- `Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition/tests/WorldTransitionSystemTests.cpp`
- `Levels/Level_3_3D_World_and_Scenes/SceneWorldTransition/tests/SceneTransitionFrameworkTests.cpp`
- Root `CMakeLists.txt` (module integration requires a focused confirmation)

**Repository baseline observed before this documentation commit:** `368928bd2e5b2bb35b8ac369efe02bcec2682357` on `main`.

**Validation status:** source review only. No configure, compile, CTest, runtime, benchmark, or GitHub Actions workflow was run for this assessment.
