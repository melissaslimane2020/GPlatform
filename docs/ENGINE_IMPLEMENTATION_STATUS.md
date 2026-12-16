# GPlatform Engine Implementation Status

This document records the repository audit and the first verified-by-inspection implementation increment. A Git commit is not evidence of a successful Windows build or test run.

## Audit baseline

- Repository: `selimansalim7/GPlatform`
- Working branch: `main`
- Audit baseline before this increment: `11d55cf3372d919f0bc68f592c0f374daf75c876`
- Language/platform: C++20, MSVC, Win32, Direct3D 11, Windows x64.
- The repository contains a Win32 editor, a D3D11 viewport, a basic scene/world implementation, core services, asset registry/import foundations, and geometry/modeling tools.
- The current project is a small foundation rather than a production-ready general-purpose game engine. The systems below must not be described as complete.

## System status

| System | Status | Audit findings |
|---|---|---|
| 3D Renderer | IN PROGRESS | D3D11 viewport, device/swap-chain path, shader-based geometry preview and interaction exist. A full material/light/shadow/render-pass/resource-recovery pipeline is not evidenced. |
| Scene System | IN PROGRESS | Active-scene manager and versioned scene serialization exist. Parent/child hierarchy, cycle rejection, on-demand world-matrix composition, and version-3 parent serialization are implemented. Full editor hierarchy manipulation, transform caching/dirty propagation, robust reference migration and multi-scene runtime transitions remain. |
| ECS | IN PROGRESS | Indexed entity lookup, typed component pools/queries, generation- and world-scoped runtime handles, and deterministic system scheduling are implemented. The runtime test target is added but has not been built or run on Windows. |
| Physics Engine | NOT STARTED | No physics subsystem is present in the audited source tree. |
| Input System | IN PROGRESS | Added a Win32 message-driven keyboard/mouse state tracker, pressed/held/released edges, named action bindings and isolated Editor/Game contexts. Main-thread message-queue integration and fixed-step Game-context consumption through the system scheduler are present; raw-input/high-resolution devices, controller support, persisted bindings and viewport capture policies remain. |
| Audio Engine | IN PROGRESS | A miniaudio-backed playback engine, streaming option, spatial source/listener controls, WAV/MP3/FLAC/Vorbis decoder path, and GameRuntime asset playback entry point have been added. Hierarchical mixer buses, per-voice bus routing and host-driven ducking have now been added. DSP effects, automatic side-chain metering, arbitrary sends/returns, capture, device management, voice chat, NPC speech, scene components and platform verification remain. |
| Animation System | NOT STARTED | No skeletal animation subsystem is present in the audited source tree. |
| Scripting | NOT STARTED | No gameplay scripting runtime or lifecycle integration is present in the audited source tree. |
| Asset Manager | IN PROGRESS | Registry, persistent IDs, OBJ/MTL and WIC texture import foundations, resource cache and native mesh registration exist. Dependency graph, async loading, full format support, reimport/watch and complete GPU resource integration remain. |
| Terrain System | NOT STARTED | No terrain subsystem is present in the audited source tree. |
| Runtime UI System | NOT STARTED | Win32 editor panels are not a serialized in-game UI/canvas system. |
| Game Runtime | IN PROGRESS | Fixed-timestep simulation, scheduler/input hand-off, and editor Play/Stop sessions with isolated runtime scene snapshots exist. A standalone editor-independent executable bootstrap, full game lifecycle hooks, and packaged runtime remain. |
| Export System | NOT STARTED | No validated Windows game packaging/export pipeline is present in the audited source tree. |

## Implemented in this increment

### ECS indexed entity lookup and component queries

- Added an entity-ID-to-vector-index map so `FindEntity` no longer scans the entity vector.
- Changed entity removal to swap-remove and update the moved entity's index.
- Added `EntityCount()` and `ReserveEntities()`.
- Added `World::ForEach<First, Rest...>()`, driven by the first component pool and filtered by the remaining component pools.
- Made entity creation roll back its entity/index entries if component-pool allocation throws.
- Added regression coverage creating 4,096 entities, validating indexed lookup, one-component iteration, two-component intersection, and swap-removal consistency.

Query callback contract: do not add/remove the first queried component or destroy the current entity from inside the callback. The World remains single-threaded; component mutation during queries is not thread-safe. Entity IDs are monotonically allocated by default; explicitly requested IDs can be reused after destruction, with a new generation.

### Runtime identity and system scheduling increment

- Added `EntityHandle` containing the legacy numeric entity ID, a per-ID generation, and a unique World identity. A destroyed entity invalidates its old handle; re-creating the same requested numeric ID receives a newer generation.
- Handles from another World are rejected even when the numeric ID and generation happen to match. Moving a World transfers its identity and assigns a fresh identity to the moved-from World.
- Entity handles remain runtime-only; the persisted identity remains the legacy numeric entity ID. The serializer now writes scene version 3 for hierarchy while retaining version 1 and 2 loading.
- Added `SystemScheduler`: systems register by unique name, execute by ascending priority, and retain registration order for equal priorities. Enable/disable and unregister are supported.
- Scheduler mutation and recursive updates are rejected during iteration; exceptions propagate while restoring the scheduler's updating state. Execution is deliberately single-threaded.
- Added `GPlatformRuntimeSystemsTests` covering generation invalidation, numeric-ID reuse, cross-world isolation, World move behavior, scheduler ordering, enable/disable, mutation guards and exception cleanup.

### Scene hierarchy and transform increment

- Added `World::SetParent`, `GetParent` and `GetChildren` with missing-entity, self-parent and ancestor-cycle rejection. Passing parent ID `0` detaches an entity to root.
- Destroying an entity destroys its descendants child-first, invalidating their handles and removing all parent/child references.
- Added `GetWorldTransform`, which composes a row-major 4x4 world matrix from ancestor-to-descendant local transforms. Local Euler rotations are interpreted in radians and composed as `Rz * Ry * Rx` with translation and scale.
- Scene serialization now writes `GPLATFORM_SCENE 3` and emits `PARENT <childId> <parentId>` records after entity/component records. Loading still accepts versions 1 and 2; these legacy files load all entities as roots. Version-3 parent links are applied only after all entities have been created, so record order does not constrain parent order. Duplicate child-parent records and invalid/cyclic links reject the candidate scene without replacing the active scene.
- Added runtime regression cases for parent-child-grandchild composition, cycle prevention, detach/reparent, descendant destruction, version-3 round-trip, and version-2 compatibility.

## Input system increment

- Added header-only `GPlatform::Input::InputSystem` with separate keyboard, mouse-button, pointer and wheel state for `Editor` and `Game` contexts.
- Added `Pressed`, `Down/Held` and `Released` transitions. Repeated `WM_KEYDOWN` messages do not generate repeated press edges; transitions accumulate until `EndFrame()` is called after frame consumption.
- Added named action bindings for keyboard keys and five mouse buttons, with aggregate action down/pressed/released transitions (an action stays held while any alternative binding remains down) and duplicate-binding protection.
- Handles `WM_KEYDOWN/UP`, system key messages, left/right/middle/X mouse button messages, `WM_MOUSEMOVE`, `WM_MOUSEWHEEL`, `WM_KILLFOCUS` and `WM_ACTIVATEAPP`. Focus loss releases all held controls and clears pointer deltas/wheel accumulation.
- Editor and game action maps/states are independent. Switching active contexts releases the previous context to prevent stuck keys. The Win32 message loop observes queued input before dispatch, including messages addressed to child editor controls, and maps mouse coordinates into the main editor client space.
- Added regression cases for keyboard transitions and auto-repeat, aggregate alternative-key transitions, mouse-button actions, pointer delta/wheel accumulation, context isolation/switching, and focus-loss reset.
- This is the first input layer: no Raw Input registration, gamepad/controller support, text/IME input, configurable persisted bindings, or gameplay action consumers are implemented yet.

## Fixed timestep game loop increment

- Added `FixedTimestepLoop` with a configurable fixed delta (default 1/60 s), finite/negative delta sanitization, frame-delta clamping, an accumulator, and a configurable maximum catch-up count.
- Fixed simulation steps call `SystemScheduler::Update(World&, fixedDelta, input)`. During each scheduled system callback, `SystemScheduler::GetInputSystem()` exposes the game input source so systems can query named actions in `InputContext::Game` without changing the existing system callback signature.
- Input transitions and pointer deltas are consumed after the first fixed step in a frame, so press/release edges are not replayed across catch-up ticks. If no fixed step occurs, input edges remain available for the next simulation tick.
- Rendering is invoked once after simulation with interpolation alpha in [0, 1). If the catch-up budget is exhausted, excess whole steps are dropped while the fractional remainder is retained; dropped time is reported.
- Added tests for sub-step accumulation, exact update counts, render separation, interpolation, max frame clamp/catch-up, dropped-time reporting, invalid deltas/configuration, scheduler input visibility, and one-shot input edges.
- Added `GameSessionController`: Play serializes the authored scene to a unique temporary snapshot, loads a separate runtime `Scene`, and switches input to `Game`; Stop destroys the runtime copy, resets fixed-step accumulation, and restores the `Editor` input context. Temporary snapshot files are removed after loading.
- Added editor Game menu commands for Play and Stop. The timer measures real frame delta, advances the runtime session at fixed steps, and renders the runtime scene while playing; editor scene rendering, hierarchy, and autosave remain tied to the authored scene. Scene/project replacement stops an active session first, and saving the editor scene is blocked during Play.
- Added session regression coverage for snapshot isolation, runtime-only entity changes, fixed-step system execution, dirty-state preservation, and input-context restoration.
- Added header-only `TransformSystem`, `MovementSystem`, and `CameraSystem`, registered in deterministic dependency order through `RegisterCoreGameplaySystems`. TransformSystem composes hierarchy-aware world matrices into a runtime cache; MovementSystem integrates velocity and optional Game-context named actions; CameraSystem builds view/perspective matrices from camera transforms with parameter validation. The systems operate only on the `World&` supplied by the runtime scheduler and are not attached to the editor World.
- Connected the D3D11 viewport to runtime `CameraComponent` matrices and `RuntimeTransformComponent` world matrices. Runtime camera view matrices now use the composed hierarchy world position and orientation (with scale removed from the camera basis); runtime entity draws use composed world transforms, while editor scenes retain the existing orbit camera and local-transform fallback.
- Added explicit primary-camera selection: only enabled cameras marked `isPrimary` are eligible, highest integer priority wins, and equal priorities resolve by smallest entity ID. The renderer and runtime selection helper share this policy; there is no implicit first-camera fallback.
- Added runtime regression assertions for inherited camera translation and yaw, camera view basis, explicit primary-camera eligibility, priority and deterministic tie-breaking.
- Added regression coverage proving input-driven movement changes only the runtime snapshot, runtime transform-cache creation, camera matrix generation, and authored transform/dirty-state preservation after Stop.

## Audio playback increment

- Added a miniaudio-backed audio engine to the editor-independent GPlatformRuntime library. The miniaudio dependency is provided by the vcpkg manifest and its types remain private to the implementation translation unit.
- Added explicit AudioEngine initialization/shutdown, file playback, streaming opt-in, looping, volume, pitch, 3D source position/distance, listener transforms, master volume, stop-all, error reporting and lifetime-safe voice handles.
- Integrated optional audio initialization and audio asset playback into GameRuntime. Runtime initialization remains usable without an audio device; audio is explicitly enabled by the host. PlayAudioAsset resolves existing AssetRegistry Audio records and uses the existing project root/resource identity rather than introducing a parallel registry.
- Added a headless WAV playback/lifecycle test target. This test is configured but has not been built or run in the current environment. It does not verify audible Windows output or MP3 decoding from a test fixture.
- Backend selection: miniaudio 0.11.26 vcpkg port, available under Unlicense or MIT No Attribution. miniaudio's decoder layer includes WAV/PCM, MP3, FLAC and Ogg Vorbis. Opus and AAC/M4A are not claimed.
- Added a named hierarchical bus graph backed by miniaudio sound groups. Voices can target named buses; child buses inherit parent gain. The Master bus is created during engine initialization.
- Added configurable ducking rules with threshold, attenuation, attack and release. The host supplies source level in dBFS and delta time through UpdateDucking; there is not yet a built-in bus meter or automatic side-chain detector. Multiple ducking rules on a target combine multiplicatively.
- Remaining: EQ, reverb, compressor, limiter and arbitrary send/return DSP graph; device enumeration/switch/reconnect; recording/capture API; voice chat and network transport; NPC speech/STT/TTS; audio scene components; audio import/cooking metadata; and Android/iOS/Linux/macOS validation.

## Verification

- Source and CMake configuration inspected from the current `main`.
- Regression tests added to `GPlatformCoreSystemsTests` and `GPlatformRuntimeSystemsTests`, including scene hierarchy serialization and input-state cases.
- Windows/MSVC build: NOT RUN in this environment.
- Tests: ADDED, NOT RUN. Runtime tests are registered with CTest but have not been executed.
- GitHub Actions/workflows: NOT triggered.

## Next engineering priorities

1. Add lifecycle hooks and gameplay component serialization policies, including a defined persistence policy for runtime-only components.
2. Validate camera matrix conventions, parented camera orientation, and active-camera changes in a Windows D3D11 runtime session.
3. Extend input with persisted binding profiles, raw mouse input and game-controller support when the runtime target requires them.
4. Continue renderer/asset integration only after their resource ownership and material interfaces are explicit.
5. Add physics, audio, animation, scripting, terrain and runtime UI as independently tested modules, then integrate them through the runtime.


## Game Runtime/editor separation increment

- Added the separately buildable static CMake target `GPlatformRuntime`. It compiles the shared ECS World, versioned SceneSerializer, ProjectManifest, and ProjectManager implementation once; the editor executable now links the library instead of compiling those sources into its own target.
- Moved the persistent AssetRegistry implementation into `GPlatformRuntime`; project loading scans the manifest asset directory and the facade exposes GUID-based raw-byte loading through its ResourceManager cache. Importer UI and source-asset import remain editor-side.
- Added the public `GPlatform::Runtime::GameRuntime` facade with explicit `Uninitialized`, `Ready`, `SceneLoaded`, `Playing`, and `Failed` state values; Initialize, LoadProject, LoadScene, Start, Tick, Stop, Shutdown, state/error access, and current/runtime scene access.
- Project loading validates the existing project manifest and loads its configured startup scene using the existing serializer. Scene/project replacement is transactional: a candidate is loaded before replacing the currently loaded runtime data.
- The facade reuses the existing GameSessionController, fixed timestep, system scheduler, ECS, gameplay systems and InputSystem. Editor Play/Stop now goes through GameRuntime rather than constructing GameSessionController directly.
- Added `GPlatformRuntimeApiTests` covering invalid lifecycle calls, project startup-scene loading, fixed-step Tick/render callback, Editor/Game input context hand-off, isolated editor Play snapshots, standalone scene loading and shutdown.
- The Runtime library does not link Editor panels, WinMain, D3D11 viewport code, or Win32 Editor UI libraries. It links the Windows GUID support required by the existing project manager. Its public API accepts a host render callback and leaves window/message-pump ownership with the host.
- **Boundary still intentionally incomplete:** the current D3D11 viewport and GPU asset/preview pipeline remain editor-owned. A standalone Win32 Player host, runtime-owned D3D11 renderer/presentation path, runtime GPU asset loading, and packaged game export are not implemented by this increment. Do not describe the entire rendering/player stack as independent yet.
- **Build/tests:** CMake target and tests are configured but Windows/MSVC build and CTest have NOT RUN in this environment. GitHub Actions/workflows were not triggered.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
