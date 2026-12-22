# GPlatform Build, Dependency and Test Matrix — Phase 1 continuation

**Repository:** \`melissaslimane2020/GPlatform\`  
**Branch:** \`main\`  
**Inspected baseline:** \`4755d60d797331c02be18f796be63ca51d8fa6e7\`  
**Purpose:** extend the initial structural audit with a per-level build/test inventory, documented dependency direction, and the CoreEngineRuntime CMake namespace correction.

> Static repository analysis only. Counts below describe tracked paths and CMake declarations. They are not proof that a target compiles, a test passes, or a system is production-complete.

## 1. Repository-wide build topology

The root \`CMakeLists.txt\` is a build coordinator, not a complete list of all system dependencies. It has **93 \`add_subdirectory\` calls** and enters one of three materially different paths:

1. **Android native:** requires the official Android NDK toolchain, configures the native product graph and returns before the desktop graph.
2. **Audio-only:** configures Level 7 and returns; it explicitly guards against pulling in Rendering, Level 6 runtime and Studio.
3. **Windows desktop:** the full Studio/Player graph; the root explicitly rejects non-Windows hosts before adding the full desktop product graph.

C++20 is the repository language contract. \`GPLATFORM_BUILD_TESTS\` is opt-in and defaults OFF. The root adds test owners only when the global test option is enabled, while several systems also have scoped test options (for example EventBus and Engine).

### Repository-wide static inventory

| Measure | Count |
|---|---:|
| \`CMakeLists.txt\` files | 173 |
| Test-specific \`CMakeLists.txt\` files | 44 |
| C++ test-source paths below \`tests/\` or \`Tests/\` | 329 |
| Root \`add_subdirectory\` calls | 93 |
| Level directories | 11 |

The 329 count is a raw path count. It includes copied/duplicated sources and multiple test modes implemented by one executable. It must not be reported as 329 unique tests or 329 passing tests.

## 2. Per-level build and test inventory

Counts were derived from the recursive Git tree at the inspected baseline.

| Level | Files | CMakeLists | Test CMakeLists | C++ test-source paths | README files |
|---|---:|---:|---:|---:|---:|
| 1 — Foundation | 653 | 35 | 8 | 125 | 18 |
| 2 — Project/Asset/Content | 214 | 24 | 9 | 16 | 14 |
| 3 — World/Scenes | 127 | 23 | 12 | 31 | 17 |
| 4 — 3D Content Creation | 27 | 6 | 0 | 6 | 5 |
| 5 — Rendering | 138 | 19 | 0 | 22 | 18 |
| 6 — Runtime/Execution | 177 | 11 | 3 | 68 | 8 |
| 7 — Audio | 109 | 11 | 1 | 21 | 10 |
| 8 — Video Editing | 58 | 17 | 8 | 11 | 9 |
| 9 — Screen Recording | 16 | 3 | 0 | 4 | 3 |
| 10 — Studio UI/UX | 103 | 15 | 2 | 18 | 14 |
| 11 — Commands/Automation | 30 | 8 | 1 | 7 | 7 |
| **Total** | **1,652** | **173** | **44** | **329** | **123** |

The level file total above is the sum of the 11 Level trees, not the complete repository file total. README counts include module-level and other README files within each Level.

### Test CMake inclusion audit

There are 44 test-specific CMake files. Thirty-nine are directly included by the root build/test coordinator; five are included through their owning system's CMake file. The five nested cases were inspected:

| Owner | Parent CMake integration | Test CMake path |
|---|---|---|
| Level 1 Configuration | \`Configuration/CMakeLists.txt\` adds \`Tests\` when configuration/global tests are enabled | \`Configuration/Tests/CMakeLists.txt\` |
| Level 1 EventBus | \`EventBus/CMakeLists.txt\` adds \`tests\` under its scoped test option | \`EventBus/tests/CMakeLists.txt\` |
| Level 1 LoggingDiagnostics | \`LoggingDiagnostics/CMakeLists.txt\` adds \`tests\` under its scoped test option | \`LoggingDiagnostics/tests/CMakeLists.txt\` |
| Level 2 AssetCooking | \`AssetCooking/CMakeLists.txt\` adds \`tests\` when global tests are enabled | \`AssetCooking/tests/CMakeLists.txt\` |
| Level 6 AndroidGameRuntime | \`AndroidGameRuntime/CMakeLists.txt\` adds \`Tests\` | \`AndroidGameRuntime/Tests/CMakeLists.txt\` |

Therefore, absence from the root's direct \`add_subdirectory\` list does not mean these five test suites are orphaned. Conversely, the presence of a test CMake file does not prove its option is enabled in every build profile.

Level 4 and Level 5 have C++ test-source paths but no separate \`CMakeTests/\` or \`tests/CMakeLists.txt\` path under the counting rule. Their test registration must be traced through their owning module CMake files and root test integration (Level 5 includes the BackendParity test directory). Do not infer missing tests solely from the absence of a dedicated test CMake folder.

## 3. Documented dependency direction by level

This is the architectural direction established by the repository's ownership/runtime contract and level overviews. It is not a substitute for a complete per-target \`target_link_libraries\` graph.

| Level | Owns | Documented consumers / dependencies |
|---|---|---|
| 1 — Foundation | Shared contracts, JobSystem, EventBus, MemoryResources, Configuration, diagnostics/tracing, DependencyGraph, Foundation composition/security/health, platform lifecycle host, SDK | Base service layer consumed by all higher levels; must not absorb their domain models |
| 2 — Project/Asset/Content | Project identity, AssetReference/AssetRegistry, import, metadata, dependency extraction, cooking and asset resource pipelines | Consumes Level 1; publishes project/asset contracts to World/Scene, Runtime, media, Studio and command workflows |
| 3 — World/Scenes | ECS World, Scene identity/orchestration, persistence/recovery, streaming, scheduling and scene transitions | Consumes Level 1 execution/services and Level 2 asset identity; publishes canonical World/Scene contracts to Runtime, Rendering and Studio |
| 4 — 3D Content Creation | Mesh editing/operations/serialization, primitives and undo/redo | Consumes foundation and asset/content contracts; produces authored geometry/content for asset and rendering workflows. Exact target edges still require module-level CMake tracing |
| 5 — Rendering | Backend contract, D3D11/D3D12/Vulkan/OpenGLES backends, render graph, materials, lighting, visibility, LOD, streaming and viewport rendering | Consumes Level 2 asset and Level 3 world/scene/render snapshots; integrates with Level 6 runtime and Level 10 viewport/editor presentation |
| 6 — Runtime/Execution | Engine subsystem lifecycle, GameRuntime host facade, frame pipeline, sessions, input, localization/runtime build and plugins | Consumes Level 1 services, Level 2 project/assets, Level 3 World/Scene, Level 5 rendering and Level 7 audio contracts |
| 7 — Audio | Audio engine, DSP, mixing, voice management, automation, device recovery, diagnostics and workstation session model | Consumes foundation and resolved media/assets; serves runtime, timeline/video, recording and Studio through Level 7-owned contracts |
| 8 — Video Editing | Timeline clips/playback, media decoding, composition, color, temporal automation and A/V synchronization | Consumes Level 2 media/assets and Level 7 audio clock/sample semantics; integrates with Level 9 capture/media and Level 10 authoring UI |
| 9 — Screen Recording | Screen capture orchestration, frame timing, media encoding/container validation and MP4 validation | Uses platform/render capture and Level 7-owned audio capture; publishes recorded media to project/content and Studio workflows |
| 10 — Studio UI/UX | Editor/application composition, document and viewport UI, Content Browser, Theme/Widget styling, Audio Editor and Windows host | Consumes Level 2/3/5/6/7/8/9 domain contracts; presentation must not create duplicate domain state. Creator Studio and Audio Mixer workspaces remain separate |
| 11 — Commands/Automation | Command history, permissions, dependency graph, scheduling, conditional and transactional execution, entity target resolution | Orchestrates operations over owned project/scene/runtime/editor services; command infrastructure must not become the owner of those domain models |

### Normative ownership constraints

- Level 2 is the sole owner of canonical asset identity and \`AssetReference\`.
- Level 3 is the sole owner of World and Scene models/lifecycle.
- Level 6 is the sole owner of EngineRuntime/game execution lifecycle, with EngineRuntime, GameRuntime, GameSessionController and FrameExecutionPipeline kept distinct.
- Level 7 is the sole owner of audio-domain behavior and audio runtime resources.
- Level 10 owns application/editor composition and presentation, not the state of Level 2/3/6/7 domains.
- Level 8 owns project timeline and A/V synchronization policy; Level 7 owns audio sample/device clock semantics.
- Level 9 owns recording orchestration, encoding/container assembly and MP4 validation; Level 7 owns native audio capture.

## 4. CoreEngineRuntime collision — implementation correction

### Before

Both of these CMake files declared the same build-tree alias:

- Level 1: \`GPlatform::CoreEngineRuntime\` → \`GPlatformLevel1CoreEngineRuntime\`
- Level 6: \`GPlatform::CoreEngineRuntime\` → \`GPlatformCoreEngineRuntime\`

Both also set \`EXPORT_NAME CoreEngineRuntime\`. Root CMake adds Level 1 Foundation and Level 6 CoreEngineRuntime in the Windows desktop path. This violates the single-alias namespace and creates an export-name collision in the shared runtime export set.

### After

| Contract | Level 1 platform lifecycle host | Level 6 engine subsystem runtime |
|---|---|---|
| Internal target | \`GPlatformLevel1CoreEngineRuntime\` | \`GPlatformCoreEngineRuntime\` |
| Build-tree public alias | \`GPlatform::Level1CoreEngineRuntime\` | \`GPlatform::CoreEngineRuntime\` |
| Export name | \`Level1CoreEngineRuntime\` | \`CoreEngineRuntime\` |
| Ownership | Foundation application/platform service lifecycle | Engine subsystem registration, lifecycle, tick, snapshots and fault isolation |

The existing additional build-tree alias \`GPlatform::Level1::CoreEngineRuntime\` remains for Level 1 namespaced source compatibility. The install/export identity is \`GPlatform::Level1CoreEngineRuntime\`.

Updated consumers and documentation:
- \`Levels/Level_1_Foundation/CoreEngineRuntime/CMakeLists.txt\`: unique alias/export name; Level 1 lifecycle test links the Level 1 alias.
- \`Levels/Level_1_Foundation/CMakeLists.txt\`: Foundation aggregate links the Level 1 alias.
- \`Levels/Level_1_Foundation/README.md\` and \`CoreEngineRuntime/README.md\`: public target spelling updated.
- \`Levels/Level_1_Foundation/FoundationSDK/CMakeLists.txt\`: documents the distinct installed target names; SDK still links the canonical Level 1 implementation target.

Level 6 remains the only provider of \`GPlatform::CoreEngineRuntime\`. No runtime implementation was merged or moved.

## 5. Verification

| Check | Result |
|---|---|
| Re-read latest \`main\` before edits | PASS — baseline SHA recorded above |
| Recursive tree inventory | PASS — not truncated |
| Per-Level CMake/test path counts | PASS — derived from tree |
| Root \`add_subdirectory\` inventory | PASS — 93 calls |
| Five non-root-direct test CMake integrations | PASS — parent CMake references inspected |
| Level 1/Level 6 alias and export names | PASS — source declarations and consumers updated |
| Isolated CMake 3.31.6 configure | PASS — both aliases coexist |
| Isolated CMake install/export | PASS — generated both \`GPlatform::Level1CoreEngineRuntime\` and \`GPlatform::CoreEngineRuntime\` imported targets in the same export file |
| Full GPlatform Windows desktop configure/build | NOT RUN — no supported Windows/MSVC environment |
| GPlatform CTest | NOT RUN |
| FoundationSDK install-consumer test | NOT RUN |
| Android NDK build / hardware tests | NOT RUN |
| GitHub Actions | NOT RUN |

The isolated CMake fixture validates CMake alias/export semantics only. It does not compile GPlatform sources or validate all real target dependencies.

## 6. Remaining work — Phase 1 stays PARTIAL

1. Complete the target-level dependency graph by reading each owning CMake target's \`target_link_libraries\`, include roots, compile definitions, source list and install/export set. This report gives the level-level direction and inventory, not every target edge.
2. Reconcile all 329 test-source paths against actual \`add_executable\` / \`add_test\` registration, options and owner target; identify unregistered sources, duplicate test code and tests whose executable is invoked under multiple modes.
3. Trace the Android native graph independently from the Windows desktop graph and prove the required Level 2/6/7 modules are present in the Android build.
4. Audit install/export closure for every public package, including transitive \`find_dependency\` requirements and relocated consumer builds.
5. Run full supported Windows/MSVC configure, build, CTest and install-consumer tests in a real Windows environment. The isolated fixture is not a substitute.
6. Resolve remaining static findings from the Phase 1 report, including the suspicious StandaloneEngine include path and duplicated JobSystem/StandaloneEngine test sources after confirming owner contracts.

**Status: PARTIAL.** The CoreEngineRuntime alias/export collision is corrected in source and the CMake namespace/export behavior is isolated-tested. The complete per-target dependency/test audit and full platform validation remain open.


## 2026-12-22 — Target/link, test ownership, package closure and Android follow-up

### Confirmed target/link and test-registration findings

- The root desktop graph configures Level 6 `EngineRuntime/StandaloneEngine` after Level 1 Foundation and before the Level 6 `CoreEngineRuntime`; the Level 6 runtime lifecycle target publicly links `Engine::Engine`. The Engine support target publicly links `EngineMemory::EngineMemory`, `Threads::Threads`, and `GPlatformDiagnostics`, and on Windows/Android also links `GPlatform::Configuration`.
- `StandaloneEngine/CMakeLists.txt` contained invalid relative references to Level 1 from its nested directory. The diagnostics Engine include path and external test source paths resolved under `Level_6.../EngineRuntime/Levels`, which does not exist. The ContinuousPerformance source was additionally assigned to the wrong owner path: the actual file is under Level 1 `TracingProfiling/tests/Engine`, not `LoggingDiagnostics/tests/Engine`.
- The Engine test graph compiled five Level 1 MemoryResources unit/security/integration sources a second time as Engine-owned test executables, although the MemoryResources owner CMake already registers those same sources against `GPlatformLevel1MemoryResources`. Those duplicate Engine-side test targets were removed; the distinct `EngineResourceGovernanceTests.cpp` cross-module integration executable remains linked to `Engine::Engine`.
- The MemoryResources benchmark source was being added inside the Engine test block. It is now gated by the explicit `ENGINE_BUILD_BENCHMARKS` option, not by the correctness-test switch.

### Package export closure findings — still open

- `EngineConfig.cmake.in` currently resolves only Threads and EngineMemory. The Engine exported target has additional public dependencies on Diagnostics and, for Windows/Android configurations, Configuration. The installed Engine package must resolve those targets before consumers use `Engine::Engine`.
- `GPlatformRuntimeConfig.cmake.in` currently resolves Assimp, nlohmann_json and Threads, but the runtime export set includes the Level 6 CoreEngineRuntime target whose public interface references `Engine::Engine`. The Engine package is not currently found by the runtime package config.
- The RuntimeBuild export set installs `GPlatformAudio` and `GPlatformLevel1EventBus` while their public interfaces depend on module-owned targets exported by their own packages. The complete imported-target closure must be reconciled as a single coherent package strategy; simply adding `find_dependency` without eliminating duplicate imported target names can cause collisions. No speculative package-config change was made in this pass.

### Android native graph findings — still open

- The Android root returns before the Windows desktop/editor graph and configures JobSystem, Level 7 audio, Vulkan, OpenGLES, LocalizationRuntime, AndroidGameRuntime, and the Level 2 Android asset provider. `GPlatformAndroidNative` is an interface aggregation target over those native components.
- `AndroidGameRuntime/CMakeLists.txt` currently defines only interface targets for lifecycle/host coordination; it does not compile a concrete game-session host or produce `libgplatform_runtime.so`. The readiness workflow's APK/emulator gate explicitly requires that shared object, so native-library compilation alone cannot prove an Android application runtime is complete.
- The Android workflow remains manual-only. No workflow was executed.

### Validation limits

- The source-path corrections were checked against the recursive `main` tree and every corrected Level 1 source path exists at its owner location. The duplicate MemoryResources source registrations were removed from the Engine test list.
- This is static path/ownership validation only. Full Windows/MSVC configure, build, CTest, install and external consumer validation remain unrun in this environment. The package export closure and full 173-file CMake target graph remain incomplete; Phase 1 remains PARTIAL.
