# Level 6 — Game Runtime and Execution Systems

## Purpose

Level 6 turns the project from an environment that can be edited and rendered into a runtime capable of executing a game. It coordinates the active game session, advances simulation, evaluates gameplay rules, processes player and system input, and manages runtime state transitions.

This directory is not merely an architectural placeholder. The repository contains several substantial Level 6 implementations, public APIs, build descriptions, and test sources. Their presence does not mean that every capability is complete, wired into the shipped application, or verified by a successful build. The execution ledger below records those distinctions explicitly.

## Ownership and scope

Level 6 is responsible for:

- Game-session lifecycle: initialize, start, pause, resume, stop, reset, and orderly shutdown.
- The game loop and frame/tick orchestration, including fixed-step simulation, variable-step presentation coordination, time scaling, and pause semantics.
- Runtime world activation: selecting and activating playable world/scene state supplied by Level 3, coordinating transitions, and defining when simulation is active.
- Gameplay entity behavior and component execution contracts, including lifecycle callbacks and safe registration/removal during simulation.
- Gameplay rules and mechanics: objectives, interactions, triggers, abilities, health/damage rules, inventory behavior, and other game-specific systems implemented against stable runtime contracts.
- Input routing for gameplay: mapping device input into contextual game actions, handling focus, and separating gameplay input from editor/tool input.
- Runtime state machines, scripted sequences, timers, and event-driven gameplay coordination.
- Runtime service orchestration and communication between gameplay systems, while consuming the shared event, job, memory, configuration, and diagnostics facilities owned by Level 1.
- Runtime state snapshots and session transitions needed for save/load or checkpoints, through explicit interfaces to the appropriate persistence and asset services rather than taking ownership of the project asset registry.
- Runtime error handling, lifecycle diagnostics, and observability for game execution.

## Boundaries with other levels

- **Level 1 — Foundation** owns generic jobs, events, memory/resource primitives, configuration, logging, tracing, and dependency services. Level 6 uses these services and does not duplicate them as gameplay-specific infrastructure.
- **Level 2 — Project and Asset Content Management** owns project assets, registries, references, storage, import, processing, and content lifecycle. Level 6 requests runtime-ready content through its contracts; it does not become a second asset database or project-content store.
- **Level 3 — 3D World and Scenes** owns world/scene structure, hierarchy, transforms, spatial organization, and scene lifecycle representation. Level 6 activates and simulates the appropriate runtime world state through explicit contracts; it does not redefine scene ownership.
- **Level 4 — 3D Content Creation and Editing** owns authoring tools and editable source geometry/content. Level 6 consumes authored gameplay definitions and runtime-ready content, not editor manipulation workflows.
- **Level 5 — Rendering Systems and 3D Engine** owns conversion of scene/content data into rendered frames, GPU resources, shaders, lighting, render passes, post-processing, and display presentation. Level 6 supplies the runtime state and render-facing scene updates; it does not own graphics pipelines or GPU rendering.

## Dependency direction

- Level 6 may depend on Levels 1 through 5 through explicit public contracts.
- Levels 1 through 5 must not depend on Level 6.
- Lower levels may expose capabilities consumed by the game runtime, but must not contain gameplay policy or depend on gameplay implementation details.
- Circular dependencies are forbidden.

## Architectural invariants

1. Game-session state and simulation state have a clearly defined owner and lifecycle; editor state must not accidentally become live game state.
2. Simulation timing is explicit. Fixed-step systems must not silently depend on render frame rate, and time scaling/pause behavior must be deterministic within the documented runtime contract.
3. Input devices are translated into semantic actions before gameplay systems consume them; editor shortcuts and gameplay actions remain appropriately isolated.
4. Gameplay systems communicate through documented interfaces/events rather than reaching into unrelated systems' private state.
5. Runtime object creation, destruction, and scene transitions occur at defined safe points so iteration and references remain valid.
6. Runtime snapshots and persistence formats are versioned and use the appropriate storage/content ownership services.
7. Failures in a gameplay subsystem are observable and handled according to an explicit policy; unsupported behavior is not represented by fake success.
8. Desktop and Android hosts may differ in platform integration, but must honor the same game-session and simulation contracts where applicable.

## System inventory

The current Level 6 tree contains four canonical system modules:

| System | Canonical module | Source-level state | Integration / verification state |
|---|---|---|---|
| System 51 — Engine Runtime | [EngineRuntime/](EngineRuntime/README.md) | Core lifecycle implementation and standalone engine implementation exist, with public headers, snapshots, observability, CMake, examples, and test sources. | Partial. The standalone engine has its own build project. The CoreEngineRuntime CMake file references paths absent from the current tree, and the top-level application build does not add this module. Tests have not been executed as part of this status review. |
| System 52 — Game Session Controller | [GameSessionController/](GameSessionController/README.md) | Header-only controller exists. It snapshots the editor scene into a disposable runtime scene, switches input context, owns a frame pipeline/scheduler/plugin manager/synchronization bridge, and exposes diagnostics and tracing. | Partial. No module-local CMake target or dedicated controller test directory exists. The controller's presence and include path do not prove that the application constructs or drives it. Lifecycle states beyond the current play/not-playing inference and their complete pause/resume/reset semantics remain work items. |
| System 53 — Runtime Diagnostics | [RuntimeDiagnostics/](RuntimeDiagnostics/README.md) | A substantial diagnostics library exists: logging/sinks, metrics, tracing, CPU profiling, telemetry, sampling, aggregation, alerts, health checks, crash reports, exporters, storage helpers, runtime adapters, editor log viewer, CMake, and test sources. | Partial. The module CMake source list contains stale/nonexistent adapter paths. The module is not added by the top-level application CMake. GPU and native crash capabilities are provider-dependent and must not be reported as universally available. Tests have not been executed as part of this status review. |
| System 54 — Runtime Plugin Architecture | [RuntimePluginArchitecture/](RuntimePluginArchitecture/README.md) | GPlatform and standalone-engine plugin implementations, ABI/security/lifecycle code, test plugins, and test sources exist. The GPlatform plugin manager source is included by the application runtime target. | Partial. The application source integration exists, but full safe-point, hot-reload, security, and cross-host guarantees require the dedicated tests and platform builds to be run. Presence of test sources is not a passing test report. |

## Execution ledger

This ledger describes observable repository evidence, not intended architecture. “Implemented” means that source-level behavior exists. “Integrated” is reserved for an evidenced build or runtime connection. “Verified” requires an actually executed check; a test file or CMake registration alone is insufficient.

### System 51 — Engine Runtime

**Implemented source behavior**

- `EngineRuntime/CoreEngineRuntime/` contains `EngineRuntime` lifecycle APIs and implementation, subsystem ordering, snapshots, and runtime observability.
- The CoreEngineRuntime tests cover deterministic ticking, snapshots, fault isolation, lifecycle orchestration, observability, and one integration path that initializes, starts, ticks, publishes an event, and shuts down an engine.
- `EngineRuntime/StandaloneEngine/` contains an independent C++20 engine library with public APIs and implementations for memory, task execution, async events, plugins, configuration, serialization, diagnostics, platform services, and crash-recovery storage. It also contains a CMake project, examples, and unit/integration/concurrency/stress/recovery test sources.
- The standalone engine's implementation-status document explicitly records limitations such as cooperative rather than forced task cancellation, trusted in-process plugins, polling-based configuration watching, and terminate-handler reporting rather than guaranteed native crash dumps.

**Integration evidence and blockers**

- The standalone engine has its own CMake entry point; it is not evidence that the main GPlatform application builds or uses every standalone-engine capability.
- `CoreEngineRuntime/CMakeLists.txt` names `Observability/RuntimeObservability.cpp`, but no file at that path exists in the current CoreEngineRuntime tree. It also adds `${PROJECT_SOURCE_DIR}/Engine/include`, while no repository-root `Engine/include` tree exists after the canonical EngineRuntime placement. These are concrete build-integration defects to resolve before claiming this target is buildable.
- The top-level `CMakeLists.txt` does not add `EngineRuntime/CoreEngineRuntime` or `EngineRuntime/StandaloneEngine` as application subdirectories. Its sanitizer target list mentioning `GPlatformCoreEngineRuntime` is conditional and does not create the missing target.
- The CoreEngineRuntime tests are gated by `ENGINE_BUILD_TESTS` and the existence of `Engine::Engine`; registration in that local CMake file is not proof that the root build reaches the tests.

**Remaining work**

1. Repair the CoreEngineRuntime source and include paths against the current canonical tree; ensure every listed source exists.
2. Decide and document the supported relationship between CoreEngineRuntime and StandaloneEngine so there is one authoritative lifecycle owner rather than competing startup/shutdown paths.
3. Wire the intended Engine Runtime target(s) into the supported application/build configuration without introducing duplicate ownership.
4. Run configure, build, CTest, and platform-specific validation for the selected targets; record actual outcomes and toolchain/platform versions.
5. Close remaining documented lifecycle, plugin, platform, recovery, packaging, and compatibility gaps before production-readiness claims.

**Current assessment:** source implementation exists; build integration is incomplete; execution and production readiness are unverified.

### System 52 — Game Session Controller

**Implemented source behavior**

- `GameSessionController/include/GPlatform/Runtime/GameSessionController.hpp` is the canonical header-only implementation.
- Construction creates a fixed-timestep frame pipeline, a Level 3 world system scheduler, a runtime plugin manager, core gameplay-system registrations, a scene-synchronization consumer, and a scheduler execution observer that records phase/system health diagnostics.
- `Start` rejects an already-active or null editor scene, serializes the authored scene to a temporary snapshot, loads a separate runtime scene, connects the event bus, registers scene synchronization, resets the frame pipeline, and switches input to the Game context.
- `AdvanceFrame` rejects calls without an active runtime scene and delegates frame execution to the frame pipeline. Successful frames update the interpolation alpha.
- `Stop` unloads plugins, detaches the event bus, unregisters scene synchronization, releases the runtime scene, resets frame state, and restores the Editor input context.
- The controller exposes the runtime scene, scheduler, plugin manager, interpolation alpha, runtime diagnostics, and trace recorder.

**Integration evidence and blockers**

- The root runtime target's include directories expose the GameSessionController header directory, but the inspected root runtime source list does not compile a dedicated controller translation unit or define a controller-specific test target.
- The module contains a master plan and README but no module-local `CMakeLists.txt` and no module-local `tests/` tree.
- `tests/Core/FrameExecutionPipelineTests.cpp` is supporting pipeline coverage, not a test of GameSessionController lifecycle, editor-scene isolation, input restoration, plugin rollback, or synchronization failure.
- The controller currently exposes play state by testing whether its runtime-scene pointer is non-null. This is not a complete explicit session state machine for Preparing, Paused, Resuming, Stopping, Recovering, Failed, and Shutdown states.
- The current source is not evidence of Android input/platform compatibility or of safe concurrent calls to Start/Stop/AdvanceFrame.

**Remaining work**

1. Add an explicit, validated session lifecycle state machine and define legal transitions, reentrancy, and thread-affinity rules.
2. Make startup transactional across scene loading, plugin event-bus attachment, scene-synchronization registration, and input-context change; propagate and test registration failures rather than treating them as success.
3. Define and implement pause/resume/reset/time-scale semantics and safe-point behavior for scene/plugin changes.
4. Add a module build target and dedicated unit/integration/failure-recovery tests for editor-scene immutability, invalid starts, failed startup rollback, frame execution, stop during execution, plugin unload, synchronization, and input-context restoration.
5. Demonstrate the controller is instantiated and driven by the intended application host; add desktop and Android contract validation.

**Current assessment:** meaningful session orchestration source exists, but controller-level build/test integration and several lifecycle guarantees remain incomplete or unverified.

### System 53 — Runtime Diagnostics

**Implemented source behavior**

- The module has a public diagnostics API and compiled implementation sources for the service lifecycle, asynchronous logging/sinks, metrics, tracing, CPU timing profiles, telemetry buffers, sampling, aggregation, alerts, health checks, crash reports, exporters, platform information, and local storage/retention helpers.
- Runtime-specific telemetry records bounded frame history, frame timing, phase timing, system health, alerts, and platform resource samples. The current runtime adapter reports GPU availability as false unless a real renderer provider is added; it does not fabricate GPU measurements.
- Engine runtime observability records bounded events and lifecycle/tick/subsystem measurements.
- Runtime, scene, renderer, event, memory, plugin, project, and audio adapter source files exist in their respective canonical modules; an adapter only provides live instrumentation when its call sites are actually reached.
- The module contains CMake test registrations for unit, observability, integration, concurrency, stress, security, failure-recovery, platform, and packaging test executables.

**Integration evidence and blockers**

- `RuntimeDiagnostics/CMakeLists.txt` currently refers to `integrations/AudioDiagnosticsAdapter.cpp`, but the audio adapter is located under Level 7 at `AudioQualityDiagnostics/Integrations/RuntimeDiagnostics/AudioDiagnosticsAdapter.cpp`.
- The same CMake file refers to a Level 2 ProjectDiagnosticsAdapter path and a RuntimePluginArchitecture diagnostics-adapter path that do not match the current tree. The corresponding adapter files are present under `RuntimeDiagnostics/integrations/project/` and `RuntimeDiagnostics/integrations/plugins/`.
- The top-level application build links a target named `GPlatformDiagnostics` from the Level 1 foundation build. It does not add this Level 6 RuntimeDiagnostics module. Do not treat that Level 1 target as proof that the Level 6 diagnostics library is built or integrated.
- The diagnostics README's historical build command uses `GPlatform/Diagnostics`, which is not this module's current canonical path. Use the module's actual path after correcting its CMake inputs.
- The diagnostics guide and assessment explicitly distinguish in-process buffers and CPU profiling from durable remote telemetry, GPU profiling, cross-platform native minidumps, and full runtime integration. Those unsupported or provider-dependent capabilities remain limitations.

**Remaining work**

1. Correct all source paths and include/build interfaces in the module CMake file; ensure the root and standalone build modes use valid, intentional paths.
2. Establish one diagnostics API/service ownership contract between Level 1 foundation diagnostics and this Level 6 runtime diagnostics module; avoid duplicate generic logging/diagnostics implementations.
3. Verify each adapter has real call sites in the corresponding runtime path and add end-to-end tests that prove events/metrics arrive from live frame, scene, renderer, plugin, audio, and project operations.
4. Complete and test bounded lifecycle, redaction, sink failure isolation, storage durability/retention, exporter behavior, and platform provider behavior.
5. Run the diagnostics configure/build/CTest and independent consumer packaging tests; record actual results.
6. Add real GPU timing only through renderer/backend timestamp providers and native crash reporting only for platforms where it is implemented and tested.

**Current assessment:** substantial in-process diagnostics functionality and test sources exist; the current module CMake integration is inconsistent with the tree; application integration and test results are unverified.

### System 54 — Runtime Plugin Architecture

**Implemented source behavior**

- The GPlatform implementation contains plugin ABI/contracts, plugin descriptors/capabilities, manager implementation, dependency handling, lifecycle operations, fault processing, and test plugin sources.
- The standalone-engine implementation contains dynamic-library loading, ABI/registry/security/manager code, and test plugin fixtures.
- The root `src/CMakeLists.txt` compiles the GPlatform `RuntimePluginManager.cpp` into `GPlatformRuntime` and exposes the module's public include directory.
- GameSessionController owns a RuntimePluginManager instance and processes pending plugin faults before advancing a frame.

**Integration evidence and blockers**

- The root CMake file includes the GPlatform plugin test plugin and manager test targets when its test configuration is enabled.
- The standalone-engine plugin tests are present in the standalone engine tree. Their presence does not prove that they were built or passed.
- The plugin architecture README defines safe-point, capability, ABI, quiescence, fault-isolation, and reload guarantees. Each guarantee remains subject to tests on the relevant host/platform; source presence alone does not validate all guarantees.
- The RuntimeDiagnostics plugin adapter is a separate adapter under the diagnostics module and must be wired through that module's corrected CMake configuration.

**Remaining work**

1. Run GPlatform plugin unit/integration/security/fault tests and standalone-engine ABI, lifecycle, security, and reload tests.
2. Verify unload/reload quiesces callbacks and releases registrations/library handles on every supported host.
3. Verify ABI/version rejection, dependency ordering, capability denial, and fault containment using negative tests.
4. Connect plugin lifecycle events to the selected diagnostics owner without creating a diagnostics dependency cycle.
5. Document which hot-reload and isolation guarantees are supported by each host; do not imply native-code sandboxing.

**Current assessment:** meaningful implementations and build/test source integration exist; platform-wide guarantees and executed test outcomes are unverified.

### Shared runtime execution support

The repository also contains `include/GPlatform/Runtime/FixedTimestepLoop.hpp` and `include/GPlatform/Runtime/FrameExecutionPipeline.hpp`, plus core frame-pipeline tests. These are important execution primitives consumed by Level 6. Their existence does not replace the GameSessionController integration work above.

The Level 3 `SystemScheduler` owns authoritative world-system scheduling. Level 6 must invoke that public contract rather than creating a parallel scheduler. Level 1 continues to own generic jobs, workers, and background scheduling.

## Verification record

**Review baseline:** branch `main`, commit `43455484e91209728e67027e8b31ada101b8fae7` (2026-12-18).

| Verification item | Result | Evidence / limitation |
|---|---|---|
| Repository tree and Level 6 module inventory inspected | Complete | Four canonical system directories and their source/documentation/test files were enumerated. |
| Engine Runtime APIs, CMake, implementation-status document, and test sources inspected | Source review only | Concrete missing CoreEngineRuntime CMake paths identified. |
| GameSessionController header, README, master plan, and supporting frame-pipeline evidence inspected | Source review only | No dedicated controller CMake or test tree found. |
| Runtime Diagnostics API, sources, CMake, adapters, README, and test registrations inspected | Source review only | CMake adapter paths do not match current canonical locations. |
| Runtime Plugin Architecture implementation, README, and application source wiring inspected | Source review only | Test execution and platform guarantees remain unverified. |
| CMake configure | Not run | No configure result is claimed. |
| Compilation | Not run | No successful build is claimed. |
| CTest / unit / integration / stress / security tests | Not run | Test source presence is not a passing test report. |
| Desktop/Android runtime execution | Not run | No platform runtime result is claimed. |
| Production readiness | Not established | Build wiring and controller/diagnostics integration gaps remain. |

## Next execution order

1. Repair Engine Runtime and Runtime Diagnostics CMake paths and establish their canonical integration with the application build.
2. Complete GameSessionController lifecycle and transactional startup/stop behavior, then add dedicated tests and wire the controller into the host.
3. Execute the focused tests for Engine Runtime, session lifecycle, diagnostics, and plugins; fix failures before recording success.
4. Run the supported desktop build and the Android-compatible contract/build checks; record exact commands, toolchain, and results.
5. Revisit each row in the execution ledger and change status only when source, build integration, and test evidence justify it.

## World-update scheduling boundary

Level 3 owns the authoritative `SystemScheduler` API, implementation, built-in world-update systems, module build integration, and focused scheduler tests. Level 6 owns the game-session lifecycle and fixed-step game-loop orchestration; it invokes the Level 3 scheduler for simulation ticks and may register runtime-owned systems through the published contract, but it must not maintain a parallel scheduler implementation or scheduler test suite. Level 1 remains the owner of generic jobs, workers, and background scheduling.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.

## Android native game host

[AndroidGameRuntime](AndroidGameRuntime/README.md) is the platform-host module for adapting Android application, input, surface, lifecycle, storage, and service events to the existing Level 6 runtime/session contracts. It does not own rendering, asset cooking, or studio UI. The initial lifecycle-state contract and focused host-side test are present; Android Activity/GameActivity integration, runtime composition, build wiring, and device validation remain outstanding.
