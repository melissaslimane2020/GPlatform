# Game Session Controller — Master Architecture, Gap Analysis & Professional Roadmap

> **Document type:** System master plan and implementation contract  
> **System:** Game Session Controller  
> **Level:** Level 6 — Game Runtime and Execution  
> **Canonical module:** `Levels/Level_6_Game_Runtime_and_Execution/GameSessionController/`  
> **Repository:** `melissaslimane2020/GPlatform`  
> **Baseline reviewed:** `main` at commit `6b02e54ecc7de9f739f6c5571e247dbb3eae6f84`  
> **Status:** Architecture and gap analysis. This document does not claim that planned capabilities are implemented.

---

## 1. Executive purpose

The Game Session Controller is the authoritative coordinator of a playable game session. It must own the lifecycle and orchestration of a runtime session while consuming lower-level engine services through explicit contracts.

It is not the renderer, editor, scene database, asset registry, generic job system, or gameplay rules implementation. Its responsibility is to coordinate those capabilities into one coherent, observable, recoverable and deterministic-enough execution session.

The intended result is a production-grade session runtime for desktop and Android, with consistent lifecycle semantics, explicit ownership, safe transitions, testable failure handling, and clear integration contracts.

### Primary mission

Transform authored game content into an isolated runtime session, execute it under controlled timing and input, expose runtime state to engine consumers, and terminate or recover the session without corrupting editor-authored data or leaking runtime resources.

### Success criteria

- Editor-authored scene data is never accidentally mutated by Play mode.
- Session lifecycle transitions are explicit, validated and observable.
- Every resource acquired during preparation has a defined owner and cleanup path.
- Frame/tick timing, pause, resume, time scale and overload behavior are documented and tested.
- Runtime systems and plugins are changed only at safe points.
- Desktop and Android use the same platform-neutral session contract.
- A failure cannot silently become a successful session or leave the controller in an ambiguous state.
- Diagnostics identify the session, scene generation, frame/tick, phase and failing subsystem.
- Public contracts are stable, versioned where needed, and consumed without circular dependencies.
- Dedicated unit, integration, stress and fault-injection tests protect the behavior.

---

## 2. Current repository baseline — verified facts

The canonical module currently contains:

- `GameSessionController.hpp`
- `README.md`

The controller is currently header-only. The module directory did not expose a dedicated `CMakeLists.txt` or a dedicated `tests/` directory in the reviewed tree. This does not mean the repository has no related tests: a separate `tests/Core/FrameExecutionPipelineTests.cpp` exists for the frame pipeline.

### 2.1 Current controller responsibilities

The inspected `GameSessionController.hpp` currently provides:

- Construction of a fixed-timestep frame pipeline.
- A scene system scheduler.
- Registration of core gameplay systems.
- Runtime plugin manager ownership.
- Scene runtime synchronization ownership.
- A runtime-scene-synchronized event bridge.
- Start by serializing the editor scene to a temporary `.gscene` snapshot and loading a separate runtime scene.
- Switching the input context to Game after successful startup.
- Stop by unloading plugins, unregistering scene synchronization, releasing the runtime scene and restoring Editor input.
- Frame advancement through `FrameExecutionPipeline`.
- A convenience `Advance` method.
- Accessors for play state, runtime scene, scheduler, plugins, interpolation alpha and diagnostics.
- A monotonically incremented scene-generation value.

### 2.2 Existing supporting systems

The repository already has relevant systems outside this module:

| Capability | Current repository location / evidence | Ownership |
|---|---|---|
| Fixed timestep | `include/GPlatform/Runtime/FixedTimestepLoop.hpp` | Runtime timing support; ownership must be normalized |
| Frame execution | `include/GPlatform/Runtime/FrameExecutionPipeline.hpp` | Frame phase orchestration |
| Gameplay systems | `Level_6_Game_Runtime_and_Execution/RuntimeSystemScheduler/include/GPlatform/Runtime/GameplaySystems.hpp` | Level 6 RuntimeSystemScheduler |
| System scheduler | `Level_6_Game_Runtime_and_Execution/RuntimeSystemScheduler/include/GPlatform/Scene/SystemScheduler.hpp` | Level 6 RuntimeSystemScheduler |
| Runtime plugin manager | `Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/include/GPlatform/Runtime/RuntimePluginManager.hpp` | Level 6 RuntimePluginArchitecture |
| Scene synchronization | `Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/include/GPlatform/Scene/SceneRuntimeSynchronization.hpp` | Level 3 scene/world ownership |
| Scene serialization | `Level_3D_World_and_Scenes/WorldPersistence/include/GPlatform/Scene/SceneSerializer.hpp` | Level 3 persistence ownership |
| Input | `include/GPlatform/Input/InputSystem.hpp` | Shared input capability; current implementation is Win32-specific |
| Runtime diagnostics | `Level_6_Game_Runtime_and_Execution/RuntimeDiagnostics/` | Level 6 diagnostics integration |

The exact include roots, target dependencies and public include propagation must be verified in the build integration. A file's existence in a module does not automatically make its old include path available to every consumer.

### 2.3 Implemented versus not yet proven

The presence of a method or dependency is not proof of production readiness. The following labels must be used in future reports:

- **Implemented:** code exists and is integrated into the actual runtime path.
- **Partial:** a limited behavior exists but important contract or edge cases remain.
- **Planned:** architecture is described but implementation is absent.
- **Unverified:** code exists, but the relevant build, test, platform or runtime behavior has not been verified.
- **Blocked:** a dependency or defect prevents safe integration.

Current source review establishes the listed methods and dependencies. It does not establish successful compilation, Android compatibility, runtime correctness, performance, or complete fault recovery.

---

## 3. Gap analysis and required corrections

### 3.1 Lifecycle state machine — critical

The current public interface primarily infers playing state from whether a runtime scene pointer is non-null. That is too weak for a lifecycle with preparation, pause, recovery and asynchronous operations.

Introduce an explicit state model:

```cpp
enum class GameSessionState {
    Uninitialized,
    Idle,
    Preparing,
    Ready,
    Running,
    Pausing,
    Paused,
    Resuming,
    Stopping,
    Stopped,
    Recovering,
    Failed,
    ShuttingDown,
    Shutdown
};
```

The exact final state set may be refined during implementation, but every transition must be explicit and validated.

Required transition rules:

- Invalid transitions return a structured error; they must not silently succeed.
- Start is not equivalent to successful preparation.
- Pause freezes simulation according to a documented policy, without accidentally disabling required platform services.
- Resume restores the previous valid runtime state.
- Stop is idempotent or returns a documented already-stopped result.
- Reset restores a defined initial runtime snapshot, not an undocumented partial state.
- Restart is an explicit stop/prepare/start sequence with rollback rules.
- Shutdown rejects new work and releases resources in dependency-safe order.
- A failed transition records the previous state, requested transition, cause and recovery outcome.

Add a transition table and tests for every allowed and rejected transition.

### 3.2 Transactional startup — critical

Current startup serializes the editor scene to a temporary file and loads a second scene. This provides a useful isolation foundation, but the operation needs a formal transaction.

Required sequence:

1. Validate the request and controller state.
2. Acquire a unique session ID and generation.
3. Validate scene identity and source revision.
4. Create a runtime snapshot using the Level 3 persistence contract.
5. Validate the snapshot and report serialization/load failures.
6. Construct runtime-owned scene/world state.
7. Attach required event, diagnostics and synchronization services.
8. Prepare gameplay systems and plugin dependencies.
9. Register runtime synchronization consumers/systems.
10. Initialize input routing and platform session hooks.
11. Publish the session as Ready.
12. Enter Running only after all required preparation succeeds.
13. Emit lifecycle events after the state transition commits.

On any failure, roll back in reverse acquisition order. The editor scene must remain untouched. Temporary files and partially created resources must be cleaned up, with cleanup failures recorded separately.

Do not expose a half-prepared runtime scene as an active session.

### 3.3 Transactional shutdown and safe-point control — critical

The current Stop method returns early if a frame is executing. A caller receives no structured explanation and no queued stop request.

Required behavior:

- Provide a structured stop result.
- Support a safe-point stop request when a frame is active.
- Stop accepting new frame work after shutdown begins.
- Drain or cancel owned runtime tasks according to a documented policy.
- Unregister synchronization before destroying the world it references.
- Stop gameplay systems before destroying their dependencies.
- Unload plugins only when no plugin callback can still execute.
- Release runtime resources in reverse dependency order.
- Restore platform input/focus state even when one cleanup stage fails.
- Preserve all cleanup errors in a shutdown report.
- Make repeated Stop/Shutdown calls safe.

No destructor should depend on an unsafe assumption that no callback or frame is active. Explicit shutdown must be the normal path; destructors are a final non-throwing safety net.

### 3.4 Pause, resume, reset and restart — critical

Add explicit semantics for:

- User pause.
- Application background/suspend.
- Focus loss.
- System pause.
- Debugger pause.
- Single-step debugging.
- Resume after pause.
- Reset to initial runtime state.
- Restart after failure or normal completion.

Define whether audio, input, timers, asynchronous loading, network services and UI continue, pause or drain in each mode. Do not assume that pausing the simulation means pausing every platform service.

### 3.5 Timing and frame orchestration — critical

The controller must coordinate, not duplicate, the frame pipeline.

Required contract:

- One authoritative monotonic clock.
- Fixed simulation timestep.
- Separate presentation/render cadence.
- Explicit maximum accepted frame delta.
- Explicit maximum catch-up steps.
- Documented accumulator overflow/drop policy.
- Time scale and pause behavior.
- Interpolation alpha constrained to its documented range.
- Frame/tick counters with well-defined reset and persistence semantics.
- No simulation dependence on render frame rate.
- Optional deterministic/replay mode with controlled sources of nondeterminism.

**Existing issue to verify and correct:** the inspected frame pipeline calculates a clamped `acceptedDelta` for the Update callback, but passes `safeDelta` to the fixed-timestep loop. Confirm the intended contract and ensure the same documented clamp/overload policy governs all relevant phases. Add regression tests.

Also define what happens if input processing, update, task execution, simulation or rendering fails. A failed render must not automatically imply that simulation state should be rolled back; the recovery policy must be phase-specific.

### 3.6 Input and platform abstraction — critical

The inspected `InputSystem.hpp` includes `Windows.h` and processes Win32 messages. This cannot be treated as a platform-neutral Android/Desktop contract.

Introduce a stable Level 1 input abstraction or a platform-neutral input service with platform adapters:

- Win32 desktop adapter.
- Android adapter for touch, gestures, keyboard/gamepad where supported.
- Game action mapping independent of physical devices.
- Context stack or explicit context ownership.
- Focus loss and device disconnect handling.
- Input buffering and frame/tick consumption semantics.
- Configurable bindings and user profiles.
- Rebinding and validation.
- Input recording/replay for tests and deterministic sessions.

The Game Session Controller should depend on an abstract input/session interface, not Win32 headers or platform event structures.

### 3.7 Runtime world and scene ownership — critical

Keep Level 3 as the owner of world and scene representation. Level 6 owns the active gameplay session and coordinates which runtime world is active.

Define:

- Runtime scene identity and generation.
- Runtime world ownership and lifetime.
- Snapshot source revision.
- Scene activation/deactivation.
- Scene transition request/result contracts.
- Additive scene loading and unloading policy.
- Entity/reference validity across transitions.
- Runtime-only components and data.
- Synchronization consumer registration lifetime.
- Full resynchronization after generation changes.
- Behavior when one consumer fails or falls behind.

Do not create a second scene database inside GameSessionController.

### 3.8 Scheduler and gameplay system lifecycle — high

The existing RuntimeSystemScheduler owns system scheduling and core gameplay system registration. GameSessionController should coordinate its lifecycle rather than absorb its implementation.

Required capabilities and contracts:

- System registration validation and duplicate detection.
- Stable ordering and explicit priorities.
- Optional declared read/write resource access.
- Safe registration/removal points.
- System initialization, start, pause, resume, stop and shutdown callbacks.
- Per-system failure policy.
- Dependency ordering and cycle detection where dependencies are declared.
- Metrics per system and per phase.
- System-set configuration per session/game mode.
- Clear separation between generic worker scheduling (Level 1) and gameplay system scheduling (Level 6).

### 3.9 Runtime plugins — high

The current controller owns a RuntimePluginManager and unloads plugins during stop/destruction. Plugin loading itself is exposed through the manager; it is not automatically a complete session plugin policy.

Required integration:

- Session-specific plugin manifest/profile.
- Plugin dependency graph and load ordering.
- Capability allowlist and least-privilege policy.
- Compatibility/API version validation.
- Safe-point load, unload and reload.
- Plugin startup/shutdown callbacks.
- Fault isolation and quarantine policy.
- Timeout and hung-callback policy where feasible.
- Resource and event subscription cleanup.
- Plugin crash/failure diagnostics.
- Explicit statement that native in-process plugins are not a security sandbox.

The controller should not permit arbitrary plugin lifecycle mutation while a scheduler callback is running.

### 3.10 Diagnostics, telemetry and observability — high

Reuse Level 6 RuntimeDiagnostics and Level 1 logging/tracing facilities. Do not implement a competing logging or metrics subsystem.

Every session should expose:

- Session ID.
- Scene ID and generation.
- Lifecycle state and transition history.
- Current frame and simulation tick.
- Current frame phase.
- Frame time, update time, simulation time and render time.
- Fixed-step backlog and dropped/capped time.
- Active system and plugin counts.
- System/plugin health.
- Synchronization lag/failures.
- Runtime memory/resource counters where available.
- Startup and shutdown duration.
- Structured error and recovery history.

Provide a session diagnostic snapshot and a machine-readable export contract. Avoid unbounded per-frame allocations or synchronous disk writes in the hot path.

### 3.11 Persistence, checkpoints and recovery — high

GameSessionController must not become a second save system. It should coordinate runtime snapshots through the Level 3 persistence and Level 2 asset/content contracts.

Plan:

- Versioned runtime snapshot metadata.
- Checkpoint creation and restore.
- Session restart from initial snapshot.
- Save/load boundary validation.
- Stable IDs and reference validation.
- Explicit policy for transient, non-serializable and platform-owned resources.
- Recovery after a subsystem failure.
- Compatibility checks for snapshot schema versions.
- Corruption detection and actionable errors.

### 3.12 Threading and concurrency — critical

Document and enforce:

- Which thread owns the session state machine.
- Which thread owns the runtime world.
- Which thread executes simulation systems.
- Which operations may be requested from other threads.
- Which operations are deferred to safe points.
- How task completion and cancellation are handled.
- How plugin callbacks are synchronized.
- How shutdown waits for or cancels in-flight work.
- Which APIs are thread-safe and which are owner-thread-only.

Do not add atomics or mutexes indiscriminately. Choose a clear ownership model and enforce it. If the runtime is single-owner-thread, document that and marshal requests to it.

---

## 4. Target architecture

### 4.1 Architectural role

The target controller is a small orchestration facade over dedicated lifecycle, startup, shutdown, timing, input, scene activation and diagnostics contracts.

It must not become a giant class that owns every game engine subsystem implementation.

### 4.2 Proposed internal structure

The following is the recommended target layout. These files are proposals, not claims that they already exist.

```text
GameSessionController/
├── CMakeLists.txt
├── README.md
├── GAME_SESSION_CONTROLLER_MASTER_PLAN.md
├── include/
│   └── GPlatform/Runtime/Session/
│       ├── GameSessionController.hpp
│       ├── GameSessionTypes.hpp
│       ├── GameSessionConfig.hpp
│       ├── GameSessionState.hpp
│       ├── GameSessionResult.hpp
│       ├── GameSessionContext.hpp
│       ├── GameSessionEvents.hpp
│       ├── IGameSessionService.hpp
│       ├── IRuntimeInputBridge.hpp
│       ├── IRuntimeSceneProvider.hpp
│       ├── ISessionClock.hpp
│       └── SessionDiagnosticsSnapshot.hpp
├── src/
│   ├── GameSessionController.cpp
│   ├── GameSessionLifecycle.cpp
│   ├── GameSessionStartup.cpp
│   ├── GameSessionShutdown.cpp
│   ├── GameSessionTransitions.cpp
│   ├── GameSessionRecovery.cpp
│   ├── GameSessionContext.cpp
│   └── SessionDiagnostics.cpp
├── internal/
│   ├── SessionResourceLedger.hpp
│   ├── SessionTransitionValidator.hpp
│   ├── SessionRollback.hpp
│   └── SessionSafePointQueue.hpp
├── tests/
│   ├── CMakeLists.txt
│   ├── Unit/
│   │   ├── GameSessionStateTests.cpp
│   │   ├── GameSessionTransitionTests.cpp
│   │   ├── GameSessionConfigTests.cpp
│   │   └── SessionResourceLedgerTests.cpp
│   ├── Integration/
│   │   ├── GameSessionStartupTests.cpp
│   │   ├── GameSessionShutdownTests.cpp
│   │   ├── EditorRuntimeIsolationTests.cpp
│   │   ├── RuntimeSceneSynchronizationTests.cpp
│   │   ├── SessionInputIntegrationTests.cpp
│   │   └── PluginLifecycleIntegrationTests.cpp
│   ├── FailureRecovery/
│   │   ├── StartupRollbackTests.cpp
│   │   ├── PartialShutdownTests.cpp
│   │   ├── PluginFaultRecoveryTests.cpp
│   │   └── SceneLoadFailureTests.cpp
│   ├── Stress/
│   │   ├── RepeatedSessionLifecycleTests.cpp
│   │   ├── LongRunningSessionTests.cpp
│   │   └── ConcurrentRequestStressTests.cpp
│   └── Platform/
│       ├── DesktopSessionContractTests.cpp
│       └── AndroidSessionContractTests.cpp
├── docs/
│   ├── ARCHITECTURE.md
│   ├── LIFECYCLE_STATE_MACHINE.md
│   ├── STARTUP_AND_SHUTDOWN.md
│   ├── THREADING_AND_SAFE_POINTS.md
│   ├── PLATFORM_INTEGRATION.md
│   ├── ERROR_AND_RECOVERY_POLICY.md
│   ├── API_CONTRACTS.md
│   ├── TESTING_STRATEGY.md
│   └── PERFORMANCE_BUDGETS.md
└── examples/
    └── BasicGameSession.cpp
```

Create only files that have a real implementation or a clearly identified documentation purpose. Do not add empty placeholder classes or fake tests merely to make the tree look complete.

### 4.3 Component responsibilities

| Component | Responsibility |
|---|---|
| GameSessionController | Public facade and orchestration |
| Lifecycle/state machine | State validation and transition serialization |
| Startup coordinator | Transactional preparation and rollback |
| Shutdown coordinator | Safe, ordered and observable teardown |
| Session context | Owns session identity, runtime references and configuration |
| Scene provider | Requests runtime snapshots/activation through Level 3 |
| Input bridge | Platform-neutral input context and action delivery |
| Clock/timing contract | Authoritative time and fixed-step policy |
| Safe-point queue | Defers unsafe lifecycle/system/plugin operations |
| Resource ledger | Tracks acquired resources and reverse cleanup |
| Recovery coordinator | Applies documented recovery strategies |
| Diagnostics adapter | Connects session events and metrics to RuntimeDiagnostics |

### 4.4 Dependency direction

The GameSessionController module may consume:

- Level 1: event bus, job system, task coordinator, clock, logging, memory and generic diagnostics contracts.
- Level 2: runtime-ready asset/content references and content validation.
- Level 3: scene/world, serialization, scene activation and scene synchronization.
- Level 5: render-facing interfaces only where required for session presentation coordination.
- Level 6: scheduler, gameplay system contracts, runtime plugins and diagnostics.

Rules:

- Lower levels must never depend on GameSessionController.
- No circular dependency is permitted.
- Do not duplicate Level 1 job scheduling, Level 2 asset ownership, Level 3 world ownership, or Level 5 rendering.
- Do not move gameplay policy into a lower-level generic subsystem.
- Keep public headers narrow and avoid including platform-specific headers in cross-platform contracts.

---

## 5. Public API direction

The final API should be result-based and explicit. The following is a design sketch, not a committed API:

```cpp
class GameSessionController final {
public:
    SessionResult Initialize(const GameSessionConfig& config);
    SessionResult Prepare(const SessionStartRequest& request);
    SessionResult Start();
    SessionResult RequestPause(PauseReason reason);
    SessionResult Resume();
    SessionResult RequestStop(StopReason reason);
    SessionResult Reset();
    SessionResult Restart(const SessionStartRequest& request);
    SessionResult Shutdown();

    FrameExecutionResult AdvanceFrame(const FrameRequest& request);

    GameSessionState GetState() const noexcept;
    SessionId GetSessionId() const noexcept;
    SessionDiagnosticsSnapshot GetDiagnostics() const;
};
```

Design requirements:

- Avoid ambiguous bool-only lifecycle results.
- Return structured error codes, phase, message/context and recoverability.
- Keep configuration immutable for an active session unless a setting is explicitly hot-reloadable.
- Avoid exposing mutable internal subsystem ownership.
- Provide read-only snapshots for monitoring.
- Define cancellation and timeout semantics for asynchronous requests.
- Keep compatibility wrappers only when existing callers require migration time.

---

## 6. Session configuration

Create a validated `GameSessionConfig` containing only session policy, not copies of lower-level subsystem configuration.

Recommended groups:

- Session identity and mode.
- Startup scene/world reference.
- Runtime snapshot policy.
- Fixed timestep and maximum frame delta.
- Maximum catch-up steps.
- Time scale and pause policy.
- Input context/profile.
- Gameplay system profile.
- Plugin manifest and capability policy.
- Diagnostics/telemetry level.
- Checkpoint/recovery policy.
- Platform-specific options behind platform interfaces.
- Resource budgets and limits.

Validation must reject non-finite values, invalid timestep ranges, invalid scene references, duplicate plugin IDs, incompatible plugin versions and unsupported platform options.

---

## 7. Events and observability contract

Publish typed lifecycle events through the existing event infrastructure. Candidate events:

- SessionPreparing
- SessionPrepared
- SessionStarted
- SessionPauseRequested
- SessionPaused
- SessionResumeRequested
- SessionResumed
- SessionStopRequested
- SessionStopped
- SessionReset
- SessionRestarted
- SessionTransitionFailed
- SessionRecoveryStarted
- SessionRecovered
- SessionFailed
- SessionShutdown

Every event should include a stable session ID, scene generation, transition sequence and relevant result/error context. Events must be emitted after the corresponding state transition is committed, except explicitly named request events.

Do not publish references to temporary objects whose lifetime ends before subscribers can safely consume them.

---

## 8. Error handling and recovery policy

Define a central error taxonomy:

| Category | Example | Required response |
|---|---|---|
| Invalid request | Start while Running | Reject without mutation |
| Invalid state | Resume while Idle | Structured state error |
| Scene preparation | Snapshot load failure | Roll back startup |
| Dependency failure | Required service unavailable | Fail preparation |
| Plugin failure | Plugin startup/callback failure | Quarantine or abort according to policy |
| Scheduler failure | System throws or violates contract | Record fault and apply system policy |
| Synchronization failure | Consumer fails | Retry/resync or isolate consumer |
| Timing overload | Excessive frame delta/backlog | Apply documented clamp/drop policy |
| Shutdown failure | Resource refuses to stop | Continue safe cleanup and report |
| Platform loss | Focus/background/device loss | Suspend/pause according to platform policy |

Recovery must be bounded. Never retry indefinitely in a frame-critical path. Record retry count, delay/backoff policy, last error and terminal outcome.

---

## 9. Testing strategy and acceptance gates

### 9.1 Unit tests

- Every valid and invalid state transition.
- State invariants and session ID/generation behavior.
- Configuration validation.
- Resource ledger acquisition/release order.
- Rollback after failure at every startup stage.
- Idempotent stop and shutdown.
- Safe-point queue ordering and cancellation.
- Frame delta clamp, fixed-step accumulation and catch-up limits.
- Time scale, pause and resume semantics.

### 9.2 Integration tests

- Editor scene remains byte/logically unchanged after Play/Stop.
- Runtime scene is a distinct owned instance.
- Runtime-only mutations do not leak to the editor scene.
- Event bus attachment/detachment has no dangling subscriptions.
- Scene synchronization registers and unregisters correctly.
- Generation change triggers required full resynchronization.
- Gameplay systems start and stop in the correct order.
- Plugins cannot unload while callbacks are active.
- Input context returns to Editor after normal and failed shutdown.
- Desktop and Android adapters satisfy the same contract.

### 9.3 Failure-injection tests

Inject failure after each startup stage and verify:

- No partially active session remains.
- All acquired resources are released.
- Editor data remains unchanged.
- Temporary snapshot files are cleaned up.
- The original error is preserved.
- Cleanup failures are separately reported.
- A new session can be started if recovery policy says the controller remains reusable.

Inject failure during shutdown and verify cleanup continues safely without use-after-free or duplicate release.

### 9.4 Stress and soak tests

- Hundreds/thousands of start-stop cycles.
- Repeated pause/resume and reset/restart sequences.
- Long-running session with continuous scene synchronization.
- Plugin load/unload/reload under safe-point pressure.
- Task backlog and frame-time spikes.
- Background/foreground and focus-loss cycles.
- Memory/resource growth monitoring.
- Shutdown with pending task and synchronization work.

### 9.5 Acceptance gates

A phase is complete only when:

1. The code is implemented and integrated into the actual runtime path.
2. Public headers and CMake targets resolve from a clean consumer target.
3. Relevant unit and integration tests are added.
4. The tests have actually been run and their results recorded.
5. Platform claims are supported by platform-specific verification.
6. No fake implementation, silent success, or untracked cleanup path remains.
7. Documentation matches the actual implementation.
8. No unrelated level ownership or dependency direction is violated.

A test that has been written but not run must be reported as **not executed**, not passed.

---

## 10. Performance, reliability and quality requirements

Establish measurable budgets only after baseline profiling on target hardware. Do not invent performance claims.

Required design goals:

- No heap allocation in the steady-state frame path unless explicitly justified.
- No synchronous disk I/O in the frame-critical path.
- Bounded diagnostic buffering and telemetry overhead.
- No unbounded event queues or retry loops.
- No per-frame full-scene serialization.
- Runtime snapshots created at controlled lifecycle boundaries.
- Stable system ordering where deterministic behavior is required.
- Minimal cross-thread contention.
- Explicit resource budgets and leak detection.
- No dangling scene, plugin, event or task references after shutdown.

Track at least:

- Startup latency.
- Shutdown latency.
- Frame time percentiles.
- Simulation tick cost.
- Scheduler/system cost.
- Synchronization cost and lag.
- Memory/resource usage per session.
- Recovery duration and failure rate.

---

## 11. Security and plugin safety

- Treat plugin binaries and manifests as untrusted inputs.
- Validate plugin identity, version, declared dependencies and requested capabilities.
- Use a least-privilege capability model.
- Do not expose unrestricted filesystem or engine internals by default.
- Validate all external/session configuration before use.
- Bound resource use where the host can enforce it.
- Record plugin load/unload/fault events.
- Explain clearly that an in-process native plugin can compromise the host process; capability checks are not a process sandbox.
- Consider process isolation only as a separate future architecture, not as a false claim about the current plugin manager.

---

## 12. Integration and repository migration audit

The repository has undergone module migrations. The GameSessionController must be integrated against the new canonical module locations rather than relying on stale root-level assumptions.

### Required audit items

1. Inspect every include in `GameSessionController.hpp`.
2. Resolve each header to its current canonical owner.
3. Export public include directories from the owning CMake targets.
4. Link the actual owning targets rather than relying on accidental global include paths.
5. Check whether old include paths remain as intentional compatibility facades or have been removed.
6. Add a small external consumer compile test for the public controller header.
7. Add a dedicated `GPlatformGameSessionController` target.
8. Add the module's focused test target and register it with the repository's normal test configuration.
9. Verify no duplicate authoritative GameSessionController implementation exists elsewhere.
10. Search all callers before changing public API names.
11. Update call sites and compatibility headers in the same controlled migration.
12. Document any dependency that is intentionally header-only.

### Known include-location risks from the inspected tree

The current controller includes:

- `GPlatform/Runtime/GameplaySystems.hpp`
- `GPlatform/Runtime/RuntimePluginManager.hpp`
- `GPlatform/Scene/SceneRuntimeSynchronization.hpp`
- `GPlatform/Scene/SceneSerializer.hpp`

The reviewed repository tree places the corresponding files in module-owned include roots, including:

- `RuntimeSystemScheduler/include/GPlatform/Runtime/GameplaySystems.hpp`
- `RuntimePluginArchitecture/GPlatform/include/GPlatform/Runtime/RuntimePluginManager.hpp`
- `Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/include/GPlatform/Scene/SceneRuntimeSynchronization.hpp`
- `Level_3D_World_and_Scenes/WorldPersistence/include/GPlatform/Scene/SceneSerializer.hpp`

This is a build-integration risk to resolve, not proof by itself that compilation fails. The owning target include propagation and actual consumer configuration must be inspected before deciding the exact fix.

### Frame pipeline issue to test

The current `FrameExecutionPipeline` computes `acceptedDelta = min(safeDelta, maxFrameDeltaSeconds)`, passes `acceptedDelta` to the variable Update callback, and passes `safeDelta` to the fixed timestep loop. Confirm the intended timing contract and align the simulation path with the documented clamp and overload policy. Add a regression test before declaring the timing subsystem production-ready.

### Platform issue to resolve

The current input header includes `Windows.h` and handles Win32 messages directly. The controller must not claim Android support until a platform-neutral input/session contract and Android adapter are integrated and verified.

---

## 13. Recommended implementation phases

### Phase 0 — Build and ownership audit

- Resolve include paths and target ownership.
- Confirm the module's dependency graph.
- Identify every controller call site.
- Establish a clean consumer compile test.
- Record current baseline tests without triggering any repository workflow.

**Exit gate:** public controller dependencies are resolvable through explicit target contracts.

### Phase 1 — Lifecycle and result contracts

- Add explicit state enum and transition validator.
- Add session ID and generation contract.
- Add structured result/error types.
- Define pause/resume/stop/reset/restart/shutdown semantics.
- Add transition unit tests.

**Exit gate:** no ambiguous state or silent invalid transition.

### Phase 2 — Transactional startup and shutdown

- Add startup coordinator and resource ledger.
- Add reverse-order rollback.
- Add safe-point stop/shutdown requests.
- Add cleanup report and idempotency.
- Add failure injection for every startup/cleanup stage.

**Exit gate:** partial startup and shutdown failures are recoverable and observable.

### Phase 3 — Timing, input and platform contracts

- Resolve frame delta clamp behavior.
- Define clock and fixed-step policy.
- Add platform-neutral input bridge.
- Integrate desktop adapter.
- Integrate Android adapter.
- Test focus/background and input context restoration.

**Exit gate:** common session behavior on both target platforms with platform-specific evidence.

### Phase 4 — Scene, scheduler and plugin integration

- Integrate Level 3 scene snapshot/activation contracts.
- Formalize synchronization generation and consumer lifecycle.
- Formalize gameplay system lifecycle.
- Add plugin manifest, dependency and capability policy.
- Test safe-point behavior and fault isolation.

**Exit gate:** session services start, run and stop in a deterministic documented order.

### Phase 5 — Recovery, checkpoints and observability

- Add session diagnostics snapshot.
- Add lifecycle tracing and structured errors.
- Add checkpoint/restart integration.
- Add bounded recovery strategies.
- Add soak and fault-recovery tests.

**Exit gate:** failures can be diagnosed and recovery behavior is measurable.

### Phase 6 — Production hardening

- API compatibility and versioning review.
- Memory/resource leak checks.
- Performance profiling on desktop and Android hardware.
- Stress/soak testing.
- Documentation and example consumer.
- Final architecture and integration review.

**Exit gate:** all acceptance gates in Section 9.5 are met.

---

## 14. Recommended initial priority order

| Priority | Work item | Reason |
|---|---|---|
| P0 | Build/include ownership audit | Prevents integration against stale module paths |
| P0 | Explicit lifecycle state machine | Foundation for all safe transitions |
| P0 | Transactional startup/rollback | Protects editor data and resource ownership |
| P0 | Safe-point shutdown | Prevents teardown during active execution |
| P0 | Frame delta consistency | Protects simulation timing |
| P1 | Platform-neutral input | Required for Android/Desktop parity |
| P1 | Scene generation and sync lifecycle | Protects runtime consumers |
| P1 | Scheduler/plugin lifecycle policy | Prevents unsafe mutation and unloading |
| P1 | Dedicated unit/integration tests | Makes behavior verifiable |
| P2 | Checkpoints and recovery | Improves resilience |
| P2 | Deep telemetry and profiling | Enables production diagnosis and optimization |
| P2 | Replay/deterministic session mode | Enables reproducibility and advanced debugging |

---

## 15. Explicit non-goals and ownership boundaries

GameSessionController must not:

- Render frames or own GPU resources.
- Become a replacement for the Level 3 Scene/World implementation.
- Become an asset registry or content database.
- Reimplement generic job scheduling or the event bus.
- Contain editor UI or editor scene mutation workflows.
- Implement every gameplay mechanic inside the controller.
- Treat native plugins as sandboxed.
- claim Android support merely because the public API compiles on desktop.
- claim deterministic simulation without controlling relevant sources of nondeterminism.
- claim recovery unless failure-injection tests demonstrate it.

---

## 16. Definition of done

The system may be called production-ready only when all of the following are true:

- [ ] Explicit lifecycle state machine is implemented.
- [ ] All transitions are validated and tested.
- [ ] Startup is transactional and rolls back completely.
- [ ] Shutdown is safe, ordered, observable and idempotent.
- [ ] Pause/resume/reset/restart semantics are implemented.
- [ ] Editor/runtime isolation is verified by tests.
- [ ] Fixed timestep, delta clamp and overload policy are consistent.
- [ ] Platform-neutral input contract exists.
- [ ] Desktop adapter is integrated and verified.
- [ ] Android adapter is integrated and verified.
- [ ] Scene generation and synchronization lifecycle are tested.
- [ ] Gameplay scheduler lifecycle is explicit.
- [ ] Plugin lifecycle and capability policy are enforced.
- [ ] Runtime diagnostics expose session identity and lifecycle context.
- [ ] Recovery and checkpoint policy is implemented where required.
- [ ] Unit, integration, failure-injection and stress tests exist.
- [ ] Relevant tests have actually run and results are recorded.
- [ ] Clean consumer build resolves all public headers and target dependencies.
- [ ] No duplicate authoritative implementation exists.
- [ ] Documentation and implementation status agree.

---

## 17. Repository execution constraints

All work on this system must preserve the repository's mandatory operating rules:

1. The only target repository is `https://github.com/melissaslimane2020/GPlatform`.
2. All changes are committed directly to the existing `main` branch.
3. Never create a branch, switch branches, push to another branch, or merge another branch.
4. After a push, do not trigger, run, rerun, dispatch or otherwise start GitHub Actions or any workflow. The repository owner starts workflows manually.
5. Do not claim that code was built, tests passed, Android/Desktop behavior worked, or runtime validation succeeded unless that exact verification was actually performed.
6. Do not add fake stubs, placeholder success paths, empty tests or documentation that describes unimplemented features as complete.
7. Prefer a real source-code fix and direct verification over a workflow-only response.
8. Keep changes scoped to the owning module and its necessary integration points.

---

## 18. Final architectural recommendation

The strongest design is **a lifecycle orchestrator with transactional resource ownership**, not a monolithic runtime manager.

Keep the controller's public surface small. Put state validation, startup, shutdown, recovery and safe-point scheduling behind focused internal components. Reuse the existing Level 1–5 services through public contracts. Let Level 6 own gameplay-session policy, scheduler/plugin coordination and session observability. Make every important transition testable without requiring a full renderer or editor process.

The first implementation milestone should not be adding dozens of speculative features. It should be making the existing Start/Stop path correct, transactional, testable and build-integrated. Once that foundation is proven, add pause/resume, platform parity, plugin policy, checkpoints and advanced observability in controlled phases.

**No feature in this roadmap is considered implemented solely because it appears in this document.**
