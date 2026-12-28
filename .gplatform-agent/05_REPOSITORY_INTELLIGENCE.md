# GPlatform Repository Intelligence — Phase 1

**Snapshot branch:** `main`  
**Snapshot commit:** `e74cfb3721fecc0ac156013eb6e80268af099c7e`  
**Repository:** `melissaslimane2020/GPlatform`  
**Scope:** structural inventory, architecture ownership, CMake/test registration, workflow policy, and evidence-backed risk identification.

> This is a repository snapshot and audit map, not a claim that all systems are complete. File presence, README descriptions, CMake target declarations, and test source files are not proof of runtime correctness.

## 1. Executive findings

1. The recursive Git tree contained **2,675 entries**: **1,678 blobs/files** and **997 tree/directory entries**. GitHub reported `truncated: false`.
2. All **11 architecture level directories** are present.
3. The immediate child-directory inventory contains **110 candidate system/module directories** after excluding known structural/support directories such as `DOC`, `Integrations`, `include`, `src`, `tests`, and `Tests`. This is not yet an official system count: Level 9's `ScreenRecorder` implementation is built directly from the Level 9 root rather than a dedicated child directory, and nested subsystems require ownership reconciliation.
4. The current Level 2 README explicitly declares **9 systems**, while the earlier architecture target discussed 11 Level 2 system links. This is a concrete inventory/target discrepancy; do not fill it with placeholder directories.
5. **P0 — full Windows configure blocker:** Level 1 and Level 6 both declare the global CMake alias `GPlatform::CoreEngineRuntime`. Root CMake adds both owning directories in the full desktop configuration. A separate minimal CMake 3.31.6 reproduction of the duplicate-alias declaration failed with the same duplicate-target error. The GPlatform root configure itself was not run.
6. **P0 — agent metadata allowlist regression:** the previous bootstrap added `.gplatform-agent/`, but `cmake/VerifyRepositoryLayout.cmake` did not allow that directory or its five bootstrap files. This phase explicitly adds the metadata directory and the five bootstrap files plus this intelligence report to the allowlist. Product source remains restricted to `Levels/`.
7. Thirteen C++ test files under Level 1 JobSystem are byte-identical to corresponding Level 6 StandaloneEngine test files. JobSystem's dedicated `CMakeTests/CMakeLists.txt` registers five JobSystem-owned test executables; the duplicated scheduler/thread-pool test copies are registered by StandaloneEngine, not by JobSystem's five-target test file.
8. The two currently listed GitHub workflows both declare `workflow_dispatch`; no automatic push trigger was observed. No workflow was run or triggered.

## 2. Snapshot inventory

### Repository totals

| Measure | Observed value |
|---|---:|
| Recursive tree entries | 2,675 |
| Files/blobs | 1,678 |
| Directories/tree entries | 997 |
| `.cpp` files | 611 |
| `.hpp` files | 574 |
| `.h` files | 5 |
| Python files | 44 |
| Markdown files | 170 |
| CMakeLists files | 173 |
| Recursive tree truncated | No |

The counts describe the checked-in tree at the snapshot SHA only. They do not count compiled translation units, active CTest cases, completed systems, or runtime capabilities.

### Level inventory

The “module directories” column excludes structural/support directories and files. File counts include every file below that level.

| Level | Candidate module directories | Files | .cpp | .hpp/.h |
|---|---:|---:|---:|---:|
| 1 — Foundation | 13 | 653 | 249 | 309 |
| 2 — Project/Asset/Content | 9 | 214 | 55 | 38 |
| 3 — World/Scenes | 17 | 127 | 39 | 48 |
| 4 — 3D Content Creation | 5 | 27 | 11 | 5 |
| 5 — Rendering | 19 | 138 | 52 | 38 |
| 6 — Runtime/Execution | 7 | 177 | 97 | 54 |
| 7 — Audio | 8 | 109 | 32 | 32 |
| 8 — Video Editing | 9 | 58 | 19 | 13 |
| 9 — Screen Recording | 2 child modules + root ScreenRecorder | 16 | 7 | 3 |
| 10 — Studio UI/UX | 14 | 103 | 43 | 31 |
| 11 — Commands/Automation | 7 | 30 | 7 | 8 |

### Candidate module directory names

- **Level 1:** Configuration, CoreEngineRuntime, DependencyGraph, EventBus, FoundationComposition, FoundationContracts, FoundationHealth, FoundationSDK, FoundationSecurity, JobSystem, LoggingDiagnostics, MemoryResources, TracingProfiling.
- **Level 2:** AssetCooking, AssetImportPipeline, AssetReferenceResolution, AssetRegistry, AsyncMediaProcessing, DependencyExtraction, MediaMetadataExtraction, ProjectManagement, ResourceManagementPipeline.
- **Level 3:** AsyncSceneLoading, DifferentialSceneSnapshots, ECSWorld, EntityRelationshipManager, SceneInstancing, SceneManager, SceneRecovery, SceneReferenceManagement, SceneRuntimeSynchronization, SceneWorldTransition, SystemScheduler, TransactionalSceneSave, TransformSystem, WorldPersistence, WorldRuntimeManagement, WorldStateSynchronization, WorldStreaming.
- **Level 4:** GeometryUndoRedo, MeshEditing, MeshOperations, MeshSerialization, PrimitiveFactory.
- **Level 5:** Diagnostics, Direct3D11RenderCore, Direct3D12Backend, Instancing, LOD, Lighting, Materials, ModelRendering, OpenGLESBackend, RenderGraph, RenderQuality, ResourceStreaming, RuntimeRenderer, SceneRendering, ShaderPipeline, Submission, Viewport3D, Visibility, VulkanBackend. The structural `Tests/` directory is not counted as a system.
- **Level 6:** AndroidGameRuntime, EngineRuntime, GameSessionController, LocalizationRuntime, RuntimeBuild, RuntimeExecution, RuntimePluginArchitecture.
- **Level 7:** AudioAutomation, AudioDSP, AudioDeviceRecovery, AudioMixing, AudioQualityDiagnostics, Engine, VoiceManagement, Workstation.
- **Level 8:** AudioVideoSynchronization, ColorCorrection, ColorGrading, KeyframesAndTemporalAutomation, MediaFoundationDecoder, TimelineClips, TimelineOfflineRenderer, TimelinePlaybackRuntime, VideoComposition.
- **Level 9:** FrameTiming, MP4Validation. `ScreenRecorder` is a real root-level Level 9 target built from `src/ScreenRecorder.cpp`; it should be included in the official system catalog even though it is not a child directory.
- **Level 10:** ApplicationComposition, AudioEditorWindow, ContentBrowser, EditorUI, Hierarchy, LocalizationEditor, SceneChangeHistory, ThemeDesigner, ThemeProfilesRepository, ThemeSystem, ViewportTools, WidgetStylingEngine, WindowsEditorHost, WorldEditorWindow.
- **Level 11:** CommandDependencyGraph, CommandHistoryStore, CommandPermissionSystem, CommandScheduling, ConditionalCommandExecution, EntityTargetResolution, TransactionalCommandExecution.

## 3. Architecture and ownership map

The following repository documents are normative inputs for subsequent implementation work:

- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — single-owner rule, Level 2 asset identity, Level 3 World/Scene ownership, Level 6 engine/game execution ownership, Level 7 audio ownership, Level 10 application composition, and cross-level dependency direction.
- `Levels/TEST_OWNERSHIP.md` — active test placement, suite classification, retired root test paths, and owner-target linking.
- `Levels/CMake.md` — repository build and target conventions; must be read alongside the actual current CMake files.
- `cmake/VerifyRepositoryLayout.cmake` — root allowlist, Level placement, duplicate immediate system-directory names, and retired root-path checks.
- `cmake/VerifyDomainPublicInterfaceOwnership.cmake` — canonical public headers and prohibition on a repository-root public include tree.
- `cmake/VerifyTestOwnership.cmake` — active test ownership guard.

Important distinctions in the current ownership contract:

- Level 2 owns canonical asset identity and `AssetReference`.
- Level 3 owns World and Scene models and their lifecycle.
- Level 6 owns the EngineRuntime/game execution lifecycle, session and frame orchestration.
- Level 7 owns audio-domain runtime behavior and audio resources.
- Level 10 owns editor/UI composition and presentation, not duplicate Level 2/3/6/7 domain state.
- Level 8 owns project timeline and audio/video synchronization policy; Level 7 owns audio sample/device clock semantics.
- Level 9 owns recording orchestration, video encoding/container assembly and MP4 validation; Level 7 owns native audio capture.

The Level 1 README explicitly identifies itself as a **vision/requirements document**, not an implementation inventory. Its capability statements must not be used as evidence that a subsystem is implemented.

## 4. P0 findings

### P0-1 — duplicate global CoreEngineRuntime CMake alias

Evidence:

- `Levels/Level_1_Foundation/CMakeLists.txt` adds Level 1's `CoreEngineRuntime`.
- `Levels/Level_1_Foundation/CoreEngineRuntime/CMakeLists.txt` creates `GPlatform::CoreEngineRuntime` as an alias of `GPlatformLevel1CoreEngineRuntime`.
- `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/CoreEngineRuntime/CMakeLists.txt` also creates `GPlatform::CoreEngineRuntime` as an alias of `GPlatformCoreEngineRuntime`.
- Root `CMakeLists.txt` adds Level 1 Foundation, then adds Level 6 StandaloneEngine and Level 6 CoreEngineRuntime in the full desktop configuration.
- Both targets also use the export name `CoreEngineRuntime` in the shared `GPlatformRuntimeTargets` export set.

An isolated CMake 3.31.6 test with two libraries declaring the same alias failed at the second `add_library(... ALIAS ...)` call: the alias already exists. This confirms the CMake language behavior, not a completed GPlatform build.

**Required resolution:** preserve the intended Level 1 application/Foundation lifecycle host and the Level 6 engine-subsystem runtime as distinct contracts, but give them distinct public target aliases and export names. Update all consumers and documentation consistently. Do not merge the two implementations or silently transfer ownership.

### P0-2 — root repository-layout verifier rejects the agent package

Evidence:

- `cmake/VerifyRepositoryLayout.cmake` originally allowed only `.git`, `.github`, `cmake`, and `Levels` as root directories.
- The bootstrap package exists under `.gplatform-agent/`.
- The same verifier's exact file allowlist did not include the six agent Markdown files.
- Root `CMakeLists.txt` executes this verifier before configuring product targets.

**Correction in this Phase 1 delivery:** add `.gplatform-agent` as a metadata-only approved root directory and explicitly allow only these six files:
`00_CHATGPT_PROJECT_INSTRUCTIONS.md`,
`01_AGENT_CONSTITUTION.md`,
`02_REPOSITORY_MAP.md`,
`03_ARCHITECTURE_AND_ENGINEERING_STANDARDS.md`,
`04_EXECUTION_LEDGER.md`, and `05_REPOSITORY_INTELLIGENCE.md`.
No product source/header/test directory is permitted there.

## 5. P1/P2 findings and follow-up work

### P1 — Level 2 system-count discrepancy

The current Level 2 README declares exactly nine system directories. The earlier target discussed for Level 2 was 11 system links. Reconcile the two missing planned entries against the actual product scope and ownership map before adding systems. No placeholder directories should be created to satisfy a count.

### P1 — duplicate JobSystem/StandaloneEngine test sources

The tree contains 13 pairs of byte-identical C++ test files under:

- `Levels/Level_1_Foundation/JobSystem/Tests/`
- `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/StandaloneEngine/tests/`

The JobSystem `CMakeTests/CMakeLists.txt` registers five JobSystem-owned executables (JobSystem, JobSynchronization, JobContinuation, JobSystemFailureRecovery, JobSystemStress). The 13 copied scheduler/thread-pool files are not part of those five JobSystem registrations; corresponding files are registered by StandaloneEngine.

**Required resolution:** map each duplicate to its owning API and active target. Retain only the canonical owner copy or document a justified distinct test contract. Do not delete files until CMake references, test ownership and historical intent are checked.

### P1 — Level 1 / Level 6 runtime naming boundary

The Level 1 CoreEngineRuntime README describes an application/platform lifecycle host delegated to FoundationComposition and FoundationHealth. The ownership contract separately names Level 6 as the sole owner of the EngineRuntime and game execution lifecycle. Those are distinguishable responsibilities, but the current generic CMake alias/export name collapses them. The P0 target-name fix must preserve this distinction.

### P1 — Level-level README coverage

Root README files were present for Levels 1, 2, 3, 6, 7 and 9. Root-level README files were not present for Levels 4, 5, 8, 10 and 11 in this snapshot. The systems may have their own README files, but the missing level entry points make level-wide ownership, scope, dependencies and verification harder to audit.

### P2 — module documentation gaps

No module README was found in this tree for:
- Level 3: `WorldRuntimeManagement`.
- Level 5: `Diagnostics`, `OpenGLESBackend`, `Submission`, `Visibility`.
- Level 6: `RuntimeBuild`.

These are documentation gaps, not proof that the code is absent. Document only after tracing the actual public API, build target, callers and tests.

### P2 — Level 7 VoiceManagement test gap

The Level 7 README explicitly states that VoiceManagement has no separate CMake test executable today and that voice behavior is exercised through the audio engine tests. The next audit must decide whether those tests provide sufficient owner-level coverage or whether a focused VoiceManagement contract test is required.

### P2 — Level 9 ScreenRecorder layout

Level 9's CMake builds `GPlatformScreenRecorder` from root-level `src/ScreenRecorder.cpp`, with public headers under root-level `include/` and tests under root-level `tests/`. This is a valid Level-owned location but differs from the child-module pattern used by most other systems. The official system catalog should record ScreenRecorder explicitly.

The Level 9 integration test is hardware-oriented and opt-in. The Level 9 README says it had not been executed in the change it documents. No hardware integration test was run during this audit.

### P2 — byte-identical forwarding headers are not automatically duplicate implementations

The tree contains groups of identical tiny headers in LoggingDiagnostics/TracingProfiling and DependencyGraph. Representative files are forwarding headers such as `#pragma once` plus an include of the authoritative aggregate API. Do not bulk-delete or rewrite these based only on identical blob hashes; first check include compatibility and install/export behavior.

### P2 — StandaloneEngine include path needs validation

`EngineRuntime/StandaloneEngine/CMakeLists.txt` adds a relative include directory ending in `../Levels/Level_1_Foundation/LoggingDiagnostics/Engine/include`. Relative to that CMake file, this resolves under Level 6's `EngineRuntime/Levels/` subtree, not the repository's Level 1 tree. The Engine target also links `GPlatformDiagnostics`, which publishes its own include directories, so this is a suspicious stale include path rather than a proven compile failure. Validate and remove/correct it only after confirming no consumer relies on it.

## 6. Build, test and workflow policy

- Root CMake requires CMake 3.25 and C++20.
- The full desktop editor/player configuration explicitly requires Windows 10/11 x64; a non-Windows full desktop configure is rejected.
- Separate Android-native and audio-only configuration paths exist.
- `GPLATFORM_BUILD_TESTS` defaults to OFF unless explicitly enabled.
- The repository root registers owner test CMake files only under the opt-in test configuration.
- The two workflow files present in `.github/workflows/` are `android-platform-readiness.yml` and `manual-windows-build.yml`; both declare `workflow_dispatch` in the inspected versions.
- No GitHub Actions workflow was run, dispatched, rerun, cancelled, or otherwise triggered during Phase 1.
- No GPlatform CMake configure, C++ compilation, CTest suite, Windows/MSVC build, Android NDK build, hardware test, or package-consumer test was run.

## 7. Verification record for this phase

| Check | Result |
|---|---|
| Latest remote `main` ref and SHA | Inspected |
| Recursive Git tree | 2,675 entries; not truncated |
| All 11 level directories | Present |
| Immediate system/module directory inventory | Derived from tree; naming caveats recorded |
| Ownership/runtime contracts | Read |
| Test ownership policy | Read |
| Root CMake and repository layout verifier | Read |
| Root workflow directory and both workflow trigger declarations | Inspected |
| Duplicate blob SHA scan | Executed; exact duplicate groups reviewed |
| Duplicate CMake alias semantics | Reproduced in isolated CMake 3.31.6 test; expected configure failure observed |
| Full GPlatform CMake configure/build | NOT RUN |
| GPlatform CTest execution | NOT RUN |
| Windows/MSVC/Android/hardware validation | NOT RUN |
| GitHub Actions | NOT RUN |

## 8. Recommended next sequence

1. Resolve the Level 1/Level 6 CoreEngineRuntime alias and export-name collision without merging their responsibilities.
2. Reconcile the 13 duplicated scheduler/thread-pool test files and ensure each active test is registered by its actual owner.
3. Produce a canonical Level/System catalog that accounts for Level 9's root-owned ScreenRecorder and reconciles the Level 2 nine-versus-eleven discrepancy.
4. Add missing level-level README entry points and module documentation based on implementation evidence.
5. Trace CMake target/source/test registration across all 11 levels; verify every public header, implementation, consumer, install/export rule and test target.
6. Only after the P0 configure blockers are corrected, perform supported build/test validation in the appropriate environment. Do not trigger GitHub Actions; the user runs workflows manually.

**Phase 1 status: PARTIAL — structural inventory and initial forensic findings are recorded; complete target/source/test dependency mapping and resolution of the P0 CMake alias collision remain outstanding.**


## Current-main status note — Phase 7 baseline (2026-12-29)

This file's snapshot commit, counts, module inventory, and issue list above are **historical evidence**, not a live description of current `main`. The repository has since received additional commits, including test ownership cleanup and Engine installed-package consumer work. Do not reuse the historical numeric totals as current counts without a fresh recursive-tree scan.

The latest reviewed baseline for Phase 7 was `1ef9e004eeeda46b05aaed068c075145d86f4c1d`. Phase 6 remains partially implemented: its package-consumer test is registered but not executed, and recovery/security suites are inspected/registered rather than proven passing. Phase 7 adds a static CMake regression guard for test-inventory drift, evidence-status integrity, required reports, and manual-only workflow declarations. See the Phase 6 and Phase 7 audit reports.

The new guard has not itself been run in this environment. No configure/build/CTest or GitHub Actions execution is claimed.
