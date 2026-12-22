# GPlatform Domain Ownership and Runtime Contracts

**Status:** Normative ownership contract  
**Branch:** `main`  
**Scope:** Level 2 Asset identity, Level 3 World/Scene, Level 6 Runtime/Game execution and Input, and Level 7 Audio ownership with its Level 2/6/8/9/10/11 integration boundaries.

This document resolves ownership boundaries. It does not claim that every future capability described in the system vision documents is already implemented.

## 1. Single-owner rule

A domain has one canonical owner for its data model, public API, state transitions and lifecycle. Consumers may hold references, issue commands or adapt a host API, but may not define a second authoritative representation or lifecycle for the same responsibility.

Public C++ interfaces remain under the owning system's `Public/` or `include/` tree. A stable namespace or include spelling is not a reason to maintain a duplicate copy in another level or at the repository root.

## 2. Level 6 — Engine and game execution

**Level 6 is the sole owner of the GPlatform EngineRuntime and game execution lifecycle.**

### 2.1 Canonical responsibilities

| Component | Sole responsibility | Owns state | Does not own |
|---|---|---|---|
| `EngineRuntime` (`Engine::EngineRuntime`, CoreEngineRuntime) | Engine subsystem host: subsystem registration, dependency ordering, initialize/start/tick/stop/shutdown, fault isolation and engine snapshots | Engine state, subsystem health/order, engine tick and deterministic clock state | Project/asset identity, authored Scene/World data, editor UI, an individual game session |
| `GameRuntime` (`GPlatform::Runtime::GameRuntime`, RuntimeExecution internal host facade) | Application-facing game runtime facade: load project/start scene, coordinate audio and worker services, expose host-facing Start/Tick/Stop/Shutdown | Loaded project/asset view, loaded scene reference, host runtime state, audio runtime resources | A second frame loop, a second session scene, a second scheduler or a second InputSystem |
| `GameSessionController` | One disposable play session: snapshot authored scene into a runtime scene, own session scheduler/plugin/synchronization state, switch input context on session transitions | Runtime scene copy, session generation, plugin/session registrations, session interpolation state | Engine-wide lifecycle, project registry identity, authored scene ownership, input device state, frame phase algorithm |
| `FrameExecutionPipeline` | Execute one frame in the canonical order: input phase, variable update, declared parallel tasks, fixed-step simulation/system schedule, render callback; report timing/failure | Frame counter, fixed-step accumulator, current phase, frame diagnostics/trace | Session creation/destruction, project loading, scene identity, input device state, engine subsystem lifecycle |
| `InputSystem` | Canonical input state and action mapping for supported host messages, with Editor/Game contexts | Device/button/action state, pointer/wheel deltas, active context and bindings | Window creation/message pump, game session lifecycle, frame scheduling or scene state |

### 2.2 Required call direction

```text
Platform / Studio host
  └─> GameRuntime (host-facing GPlatform runtime facade)
        ├─> project + asset services (Level 2)
        ├─> audio services (Level 7)
        └─> GameSessionController (Level 6)
              ├─> disposable runtime Scene (Level 3)
              ├─> InputSystem (Level 6)
              ├─> RuntimePluginManager (Level 6)
              └─> FrameExecutionPipeline (Level 6)
                    ├─> Level 3 World + SystemScheduler
                    ├─> Level 1 JobSystem / RuntimeTaskCoordinator
                    └─> host render callback / Level 5 renderer

Engine::EngineRuntime (CoreEngineRuntime, Level 6)
  └─> registered engine subsystems in dependency order
```

The arrows describe orchestration/dependency direction, not transfer of ownership. The Level 6 engine subsystem host and the GPlatform game host facade are distinct layers: the former owns engine-subsystem lifecycle; the latter loads project/game content and delegates each play session and frame to their dedicated owners. Neither may reimplement the other's lifecycle.

### 2.3 State and lifecycle boundaries

- EngineRuntime transitions its engine state and subsystem health. It does not own a particular game's Playing/Stopped state.
- GameRuntime owns host-facing project-loaded and game-runtime state. Its session work is delegated to GameSessionController; its frame order is delegated to FrameExecutionPipeline.
- GameSessionController owns whether a disposable runtime scene exists and the session resources registered against it. The authored editor scene remains owned by Level 3/editor workflow and is never the simulation world for Play.
- FrameExecutionPipeline is non-reentrant. It owns only frame execution state and resets its fixed-step accumulator/frame counter when explicitly reset. It does not start or stop a game session.
- InputSystem owns input state. Session transitions may request a context switch, but may not create another input-state store. The platform host owns the native message pump and forwards supported messages to this single contract.
- Stop/shutdown ordering must prevent frame execution while session-owned world/plugin resources are being unregistered or destroyed.

### 2.4 Compatibility and duplicate-contract prohibition

- `GameRuntime` is the host facade, not an alternate frame pipeline: it must delegate frame execution to `GameSessionController::AdvanceFrame` and `FrameExecutionPipeline::Execute`.
- `GameSessionController` is a session coordinator, not a second EngineRuntime and not a second input system.
- `FrameExecutionPipeline` is the only owner of the GPlatform game-frame phase order. No host loop may independently duplicate input/update/simulation/render scheduling.
- `EngineRuntime` is the only owner of engine subsystem lifecycle. Do not add a second engine-wide state machine to GameRuntime, GameSessionController or RuntimeExecution.
- The standalone `Engine` support library under Level 6 EngineRuntime supplies reusable threading/configuration/serialization/platform services. It is not a second GPlatform game-session controller or frame pipeline.
- The seven byte-identical task scheduler/thread-pool files previously mirrored under Level 1 JobSystem and Level 6 EngineRuntime belong only to Level 6's standalone Engine support package. The Level 1 JobSystem remains the canonical GPlatform job execution service; it is not the owner of EngineRuntime.

### 2.5 Canonical public interface locations

The public API surface is physically located with its owner; the build graph exports those owner include roots instead of a repository-wide `include/` tree.

| Contract | Canonical public header | Exporting owner |
|---|---|---|
| Engine lifecycle | `Level_6.../EngineRuntime/CoreEngineRuntime/Public/Engine/Runtime/Engine.hpp` | `GPlatformCoreEngineRuntime` |
| Game host, frame pipeline and fixed timestep | `Level_6.../RuntimeExecution/include/GPlatform/Runtime/` | `GPlatformRuntimeExecution` |
| Input state and actions | `Level_6.../RuntimeExecution/include/GPlatform/Input/InputSystem.hpp` | `GPlatformRuntimeExecution` |
| Play-session lifecycle | `Level_6.../GameSessionController/include/GPlatform/Runtime/GameSessionController.hpp` | Level 6 session contract, consumed by RuntimeExecution |
| World/ECS | `Level_3.../ECSWorld/include/GPlatform/Scene/` | `GPlatformRuntimeExecution` exposes the ECSWorld owner include root; ECSWorld remains the domain owner |
| Scene orchestration | `Level_3.../SceneManager/include/GPlatform/Scene/` | `GPlatformRuntimeExecution` exposes the SceneManager owner include root; SceneManager remains the domain owner |
| Asset identity | `Level_2.../AssetRegistry/include/GPlatform/Project/AssetReference.hpp` | `GPlatformRuntimeExecution` exposes the AssetRegistry owner include root; AssetRegistry remains the domain owner |

There is no repository-root `include/GPlatform` publication tree. RuntimeExecution's interface target exposes only the canonical owner include roots required by its consumers. Existing `GPlatform/...` include spellings are resolved through those owner roots, not through a shadow copy. Any new consumer must link the exporting owner target or explicitly consume that owner's public include root; it must not add the old repository-root include directory.

## Level 10 — Application composition boundary

`ApplicationComposition` is the sole owner of application-wide startup ordering,
partial-initialization rollback, reverse-order shutdown, and session restart.
It composes Level 6 engine/runtime services, Level 3 scene services, Level 2
project/asset services, and Level 10 editor document/UI services through their
existing public interfaces. It does not move domain implementation into Level 10.
The Windows process entry point owns only COM setup/teardown and invokes the
Level 10 Windows editor host. The host owns the Win32 message loop and delegates
application service startup/shutdown to the Composition Root.

The application startup dependency order is Level 6 Core Engine Runtime, Level 6
Game Runtime, Level 3 Scene Services, then Level 10 editor document services.
Shutdown runs in reverse order. Each stage must clean up its own partial work if
its initialization callback fails; completed earlier stages are rolled back by
the Composition Root. The lifecycle contract is covered by
`GPlatform.ApplicationCompositionRoot`.

## 3. Level 3 — World and Scene

**Level 3 is the sole owner of World and Scene domain data and lifecycle.**

| System | Owns | Explicit boundary |
|---|---|---|
| ECSWorld | World, entity/component identity and storage, component queries, structural mutation rules | Does not own project asset identity, game session lifecycle, rendering or persistence policy |
| SceneManager | Scene identity/metadata, scene composition and orchestration of scene operations | Does not replace ECSWorld, AssetRegistry, renderer or persistence implementation |
| WorldPersistence | Serialization format, schema migration and persistent World/Scene data operations | Does not own live World/Scene identity or asset registry identity |
| AsyncSceneLoading | Asynchronous loading orchestration and cancellation/progress for scene requests | Does not own the scene model or project asset registry |
| SceneRecovery | Recovery of scene state after interrupted/failed scene operations | Does not own project-level recovery or asset identity |
| TransactionalSceneSave | Atomic/transactional scene-save workflow | Does not become a second persistence format or project transaction store |
| SceneReferenceManagement | Scene-to-scene references and their validation | Does not own AssetReference or AssetRegistry identities |
| SceneRuntimeSynchronization | Synchronization of runtime World changes with registered consumers | Does not own the World, Scene or GameSession lifecycle |
| SystemScheduler | Ordering/execution of systems over a World | Does not own the game frame loop or generic job worker pool |
| Other Level 3 systems | Their named scene/world responsibilities as listed in the Level 3 README | Must consume ECSWorld/Scene contracts rather than define parallel world or scene models |

All runtime, editor, rendering and persistence consumers use the Level 3 contracts. A session may own a disposable Scene instance, but ownership of the Scene type, World data model and their lifecycle semantics remains Level 3.

## 4. Level 2 — Asset identity and references

**Level 2 AssetRegistry is the sole owner of canonical asset identity and the `AssetReference` value contract.**

- `AssetReference`, `AssetType`, `ProjectId` and `RegistryNamespace` are defined once under `AssetRegistry/include/GPlatform/Project/AssetReference.hpp`.
- AssetRegistry owns durable asset IDs, namespace, canonical records, metadata, fingerprints, registry generations and snapshots.
- AssetReferenceResolution consumes the canonical reference and registry snapshot. It owns resolution evidence, policy, diagnostics and rebind planning/application, but does not redefine AssetReference, generate canonical asset IDs or maintain a parallel registry.
- ProjectManagement owns project identity/root/configuration and project lifecycle. RegistryNamespace associates an asset identity scope with the project; it does not make AssetReference a ProjectManagement type.
- Scene/World components and Timeline clips may store AssetReference values but do not own or redefine asset identity.
- Import, dependency extraction, cooking and resource loading consume the canonical identity and their own domain contracts. They do not create competing identity formats.

No Level 2 consumer may publish another public AssetReference, AssetId or RegistryNamespace type representing the same durable identity.

## 5. Input ownership

The only canonical GPlatform `InputSystem` is:

`Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Input/InputSystem.hpp`

RuntimeExecution owns the input state/action contract and its supported message translation. The platform host owns the window and message pump and forwards events. GameSessionController requests Editor/Game context transitions. FrameExecutionPipeline consumes the current input contract. No separate EditorInputSystem/GameInputSystem or parallel InputSystem API may be introduced for the same keyboard/mouse/action state.

If a future platform backend is required, it must implement/adapt the same owner-defined input contract; it must not publish a second authoritative state model.

## 6. Dependency direction

- Level 1 provides foundational services (JobSystem, EventBus, memory, diagnostics); it does not own game execution, World/Scene or asset identity.
- Level 2 owns project/asset content and canonical asset references; it may consume Level 1, not own Level 3 or Level 6 state.
- Level 3 owns World/Scene; it consumes Level 2 references as values and Level 1 services, but does not own their identity or runtime lifecycle.
- Level 6 orchestrates execution and consumes Level 2/3/5/7 services through their contracts. It must not copy their data models or implementation ownership.
- Level 10 owns Studio/editor interaction and host composition; it consumes Level 6 runtime and Level 3/2 contracts, not duplicate runtime, scene or asset APIs.

## 7. Verification requirements

Any future change that affects these contracts must:
1. Keep public headers under their canonical owner.
2. Update the owner system README and the owning Level README.
3. Add/adjust tests at the owning system; cross-level integration tests must remain explicitly labelled integration tests.
4. Search for duplicate type declarations, duplicate public headers and stale include/CMake references.
5. Prove dependency direction and lifecycle ordering.
6. Avoid compatibility facades unless they are thin, documented, time-bounded and have a removal condition.

## 8. Level 7 — Audio ownership and cross-level integration

**Level 7 is the sole owner of audio-domain behavior and runtime audio resources.** Its ownership includes the audio engine, DSP, mixing/routing, voice management, audio-specific automation, device recovery, audio quality diagnostics and the platform-independent Workstation session model.

The canonical detailed contract is maintained at:

`Levels/Level_7_Audio_Engine_and_Audio_Workstation/INTEGRATION_CONTRACTS.md`

The Level 7 owner overview is:

`Levels/Level_7_Audio_Engine_and_Audio_Workstation/README.md`

### 8.1 Consumer boundaries

| Consumer level | Consumer's authoritative ownership | Level 7 integration boundary |
|---|---|---|
| Level 2 — Project/Asset/Content | Project identity, AssetReference/AssetRegistry, import, metadata, dependency extraction, cooking and durable project assets | Consume resolved asset references/content; create audio runtime resources without redefining persistent asset identity |
| Level 6 — Game Runtime | EngineRuntime, GameRuntime, GameSessionController, frame pipeline and InputSystem | Provide audio subsystem/runtime service, sample clock, voices, mixing and device recovery |
| Level 8 — Video Editing | Video timeline/clips, video composition, synchronization coordinator and video/offline rendering | Provide audio streams, sample clock anchors, timestamped audio and offline audio rendering |
| Level 9 — Screen Recording | Screen capture, frame timing, recording orchestration, video encoding/muxing and MP4 validation | Provide audio capture streams, PCM format/timestamps and audio device recovery |
| Level 10 — Studio UI | AudioEditorWindow presentation, widget/interaction state and application composition | Provide Workstation session/workspace model and audio services through public APIs |
| Level 11 — Commands/Automation | Cross-level command permissions, dependency graph, command history, transactional execution and scheduling | Provide typed audio operations and audio-specific automation with safe real-time handoff |

### 8.2 Non-negotiable boundaries

- Consumers do not own or duplicate the audio engine, mixer, DSP graph, voice allocator, audio device manager or audio runtime resource registry.
- Level 7 does not own project/asset identity, game/session lifecycle, video timeline/synchronization policy, screen capture/muxing, Studio UI/composition or global command permissions/history/scheduling.
- Level 8 owns project timeline time and audio/video synchronization policy; Level 7 owns the audio sample/device clock and reports clock anchors. Offline rendering uses deterministic project-time conversion, not wall-clock/UI timing.
- Level 9 owns the complete screen-recording session and final container; Level 7 owns the audio capture stream and its sample/timestamp/device semantics.
- The current Level 9 `ScreenRecorder.cpp` consumes Level 7 `AudioCaptureStream` and no longer activates native audio capture interfaces. The Windows/WASAPI provider lives under Level 7 Engine. Automatic capture-device reconnection and a real-device end-to-end ScreenRecorder integration test remain outstanding.
- Level 10 owns presentation and interaction state; Level 7 owns the platform-independent Workstation model. The UI must not maintain a shadow authoritative track/session model.
- Level 11 owns command authorization, scheduling and durable history; Level 7 validates and applies audio-domain operations. A command is not successful until the Level 7 operation result confirms the required effect.
- Real-time audio callbacks never perform I/O, wait, call UI code, run command scheduling or execute unbounded work.
- Cross-level dependencies use public owner targets and remain acyclic. Public headers stay under their owning system; no shadow root include tree or duplicate domain types are allowed.

### 8.3 Verification

Each boundary requires owner-level unit tests and explicitly labelled integration tests for lifetime, threading, timebase, cancellation, structured failures and shutdown. The Level 7 contract's verification matrix is the acceptance checklist. The presence of an adapter or documentation does not prove that a boundary is fully implemented.

