# Level 6 — Game Runtime and Execution

## Purpose and ownership

Level 6 is the sole owner of EngineRuntime, game execution, play-session lifecycle and the canonical GPlatform input contract. It orchestrates Level 1 execution services, Level 2 project/assets, Level 3 World/Scene and Level 5 rendering without redefining their domain types.

## Systems present in this level

| System directory | Actual responsibility | Canonical owner boundary |
|---|---|---|
| `EngineRuntime/` | Engine subsystem lifecycle host, deterministic engine ticks, fault isolation and snapshots; contains CoreEngineRuntime and the standalone Engine support package | Sole Level 6 EngineRuntime owner; not a project/session or frame-loop replacement |
| `GameSessionController/` | Disposable play-session scene, session lifecycle, plugin/synchronization coordination and Editor/Game context transitions | Sole play-session coordinator |
| `RuntimeExecution/` | GPlatform GameRuntime host facade, FrameExecutionPipeline, fixed timestep and canonical InputSystem | Sole game-frame pipeline and input-state owner; GameRuntime delegates session/frame work |
| `RuntimeDiagnostics/` | Runtime-specific diagnostics, health and observability integration | Consumes engine/runtime state; does not own lifecycle |
| `RuntimePluginArchitecture/` | Runtime plugin contracts, registration, loading and capability enforcement | Plugins participate in session lifecycle; do not own it |
| `AndroidGameRuntime/` | Android host/runtime adapters, Android lifecycle and rendering host integration | Platform adapter consuming Level 6 runtime contracts; not a second runtime core |

## Resolved runtime contract

- `Engine::EngineRuntime` (CoreEngineRuntime) owns engine-wide subsystem registration and initialize/start/tick/stop/shutdown.
- `GPlatform::Runtime::GameRuntime` is the application-facing host facade for project/scene loading and audio/worker integration. It delegates play-session creation and frame execution; it is not a second frame loop.
- `GameSessionController` owns one disposable runtime scene and session-scoped scheduler/plugin/synchronization state. It does not own engine-wide lifecycle or input device state.
- `FrameExecutionPipeline` owns the canonical per-frame phase order and fixed-step execution. It does not create or destroy sessions.
- `InputSystem` under RuntimeExecution is the one canonical GPlatform input state/action contract. The host owns the native window/message pump and forwards messages; the session requests context changes.

## Dependency direction

Level 6 consumes Level 1 foundational services, Level 2 project/asset contracts, Level 3 World/Scene contracts, Level 5 rendering contracts and Level 7 audio contracts. It must not duplicate those owners' public interfaces or internal state models.

Only the six system directories listed above are declared as Level 6 systems in this snapshot.

## Audio integration boundary

Level 6 owns engine-wide and game/session lifecycle, frame execution and input. Level 7 owns audio engine internals, device streams, voices, mixing, audio clock and recovery. Level 6 orchestrates the audio service through its public contract and must not duplicate audio state or block the frame loop on audio work. See [Level 7 cross-level integration contracts](../Level_7_Audio_Engine_and_Audio_Workstation/INTEGRATION_CONTRACTS.md).
