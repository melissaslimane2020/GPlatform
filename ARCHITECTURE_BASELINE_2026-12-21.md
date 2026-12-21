# GPlatform — Architecture Baseline and External Ownership Inventory
**Snapshot date:** 2026-12-21  
**Repository:** https://github.com/melissaslimane2020/GPlatform  
**Branch:** `main`  
**Purpose:** Phase 0 baseline only. No source files have been moved or deleted.

## 1. Immutable pre-change Git baseline

| Item | Value |
|---|---|
| HEAD before this audit commit | `8edd5f34f817787471bfb977c42ee7da60631575` |
| Tree SHA before this audit commit | `85b14ef3465f94bbe0947f396bb907bc2cecbca3` |
| Recursive tree entries | 2,159 |
| Files outside `Levels/` (tracked blobs) | 25 |
| CMakeLists.txt / CMake script files in the tree | 114 |
| Existing workflow files | 2 |
| Local build/test baseline | Not executable in this session: no local checkout or configured Windows/MSVC toolchain is mounted. GitHub Actions were not dispatched or rerun. |

The count of 25 is taken from the recursive Git tree, not from historical counts in `FBI.MD` or `real.md`. The latter are historical architecture documents and must not be treated as the current file inventory.

## 2. Complete inventory of files outside Levels/

The following table covers every tracked file outside `Levels/` in the pre-change tree. “Current owner” describes the current structural location/target owner. “Final owner” is the proposed canonical destination or retained repository-level responsibility. No movement is authorized by this table alone; system-specific destinations are subject to the contract and dependency review in the next phase.

| File | Current owner / role | Final owner | Consumers, targets and test/document links |
|---|---|---|---|
| `.gitattributes` | Repository-wide Git text normalization | Repository governance (retain at root) | Git checkout/diff; no product target or test |
| `.github/workflows/android-platform-readiness.yml` | Repository automation | Repository automation (retain under `.github/workflows`) | GitHub Actions; validates Level 2 Android export/toolchain paths. Do not dispatch or rerun |
| `.github/workflows/manual-windows-build.yml` | Repository automation | Repository automation (retain under `.github/workflows`) | GitHub Actions; currently expects `build/src/.../GPlatform.exe` and packaged `Config/Profiles`. Do not dispatch or rerun |
| `.gitignore` | Repository-wide generated/local-file policy | Repository governance (retain at root) | Git/build/IDE output; no product target |
| `CMakeLists.txt` | Root build orchestrator and cross-level target wiring | Root build orchestrator (retain at root, reduce to orchestration) | Configures Android-native mode, audio-only mode, Windows application; adds Level targets; defines numerous tests and target links; copies Level 1 profiles |
| `FBI.MD` | Repository architecture/forensic inventory | Repository architecture documentation (retain at root; refresh only after evidence) | Read by `real.md` and architecture work; historical counts and snapshot links need reconciliation |
| `README.md` | Repository/product entry documentation | Repository documentation (retain at root) | Project users and contributors; references architecture/build/test entry points |
| `cmake/GPlatformRuntimeConfig.cmake.in` | Package config template for aggregate `GPlatformRuntime` | Repository package-export layer or the final owner of a deliberately retained aggregate package | Consumed by `src/CMakeLists.txt` package-config generation; `find_dependency(assimp)`, `Threads`, exported runtime targets |
| `real.md` | Architecture migration plan | Repository architecture documentation (retain at root) | Uses `FBI.MD`; defines phase gates and intended destinations for Runtime, Scene, Asset, WinMain, tests and CMake |
| `src/CMakeLists.txt` | Defines `GPlatformRuntime` and its package/export/test wiring; directly aggregates sources from Levels | Remove only after its target responsibilities are moved into owner-level CMake files and root orchestration is updated | `add_subdirectory(src)`; `GPlatformRuntime`, alias `GPlatform::Runtime`; resource-cache/dependency-graph tests; install/export config |
| `src/Platform/Windows/WinMain.cpp` | Windows process entry plus large application composition and direct ownership of Runtime/Project/Scene/Input/Timeline/Audio/Editor objects | Level 10 Studio application composition root; keep only process entry and composition after extracting domain behavior | Root `GPlatform` executable; includes Core, Editor, Project, Scene, Input, Runtime, Timeline and Audio contracts; manual Windows workflow |
| `tests/Core/AtomicConfigurationPersistenceTests.cpp` | Root test suite; tests `AtomicConfigurationStore` | Level 1 Foundation / Configuration tests | `GPlatformAtomicConfigurationPersistenceTests`; `GPlatform.AtomicConfigurationPersistence`; includes `GPlatform/Core/AtomicConfigurationStore.hpp` |
| `tests/Core/ConfigurationLayerStackTests.cpp` | Root test suite; tests configuration layering/profiles | Level 1 Foundation / Configuration tests | `GPlatformConfigurationLayerStackTests`; `GPlatform.ConfigurationLayerStack`; includes LayerStack and Profiles contracts |
| `tests/Core/ConfigurationProfilesTests.cpp` | Root test suite; tests configuration profiles | Level 1 Foundation / Configuration tests | `GPlatformConfigurationProfilesTests`; `GPlatform.ConfigurationProfiles`; includes `ConfigurationProfiles.hpp` |
| `tests/Core/ConfigurationSecurityTests.cpp` | Root test suite; tests secret protection and configuration security | Level 1 Foundation / Configuration tests | `GPlatformConfigurationSecurityTests`; `GPlatform.ConfigurationSecurity`; includes Configuration and ConfigurationSecurity |
| `tests/Core/ConfigurationTestingFrameworkTests.cpp` | Root test suite; cross-tests configuration test helpers and EventBus | Level 1 Foundation / Configuration tests, with EventBus as a dependency | `GPlatformConfigurationTestingFrameworkTests`; `GPlatform.ConfigurationTestingFramework`; includes AtomicConfigurationStore, LayerStack, Profiles and EventBus |
| `tests/Core/ConfigurationValidationTests.cpp` | Root test suite; tests configuration validation and events | Level 1 Foundation / Configuration tests | `GPlatformConfigurationValidationTests`; `GPlatform.ConfigurationValidation`; includes Configuration and EventBus |
| `tests/Core/CoreSystemsTests.cpp` | Root aggregate integration test; combines Foundation, Project/Assets, Scene/World and Modeling | Split by domain into Level 1, Level 2, Level 3 and Level 4 tests; retain only genuinely cross-level integration cases in an explicit integration suite | `GPlatformCoreSystemsTests`; `GPlatform.CoreSystems`; includes Configuration/EventBus/Memory/ResourceManager/SystemScheduler, AssetRegistry/AssetCooker/ProjectManifest/AssetPipeline, World/WorldSerializer/SceneManager/SceneSerializer, Mesh/MeshSerializer and StructuralChangeCommandBuffer |
| `tests/Core/EditTransactionTests.cpp` | Root test suite; tests Editor EditTransaction | Level 10 Studio / EditorUI (or the exact owning edit-history system after contract review) | `GPlatformEditTransactionTests`; `GPlatform.EditTransactions`; includes `GPlatform/Editor/EditTransaction.hpp` |
| `tests/Core/RuntimeFaultRecoveryTests.cpp` | Root test suite; tests runtime fault recovery/orchestration | Level 6 Game Runtime and Execution / RuntimeDiagnostics or the final runtime fault-recovery owner | `GPlatformRuntimeFaultRecoveryTests`; `GPlatform.RuntimeFaultRecovery`; includes RuntimeFaultRecovery, RuntimeEventOrchestrator, RuntimeTaskCoordinator and JobSystem |
| `tests/Core/SerializationBenchmarkStressTests.cpp` | Root test suite; tests Scene serialization and stress behavior | Level 3 World/Scene, specifically WorldPersistence/Scene serialization tests or benchmarks | `GPlatformSerializationBenchmarkStressTests`; `GPlatform.SerializationBenchmarkStress`; includes `GPlatform/Scene/SceneSerializer.hpp` |
| `tests/Core/StateMachineTests.cpp` | Root test suite; tests runtime/application state transitions | Level 6 Runtime state-machine owner after the actual contract is located and reconciled | `GPlatformStateMachineTests`; `GPlatform.RuntimeStateMachine`; includes `GPlatform/Core/StateMachine.hpp` |
| `tests/Core/StressSanitizerTests.cpp` | Root cross-system stress test | Split focused tests into Level 1 (EventBus/JobSystem/Memory), Level 3 (Scene/World) and Level 6 runtime integration; retain a narrow cross-level smoke test only if justified | `GPlatformStressTests`; `GPlatform.StressSanitizer`; includes EventBus, JobSystem, Memory, ResourceManager, SceneManager and World; Windows process/memory APIs |
| `vcpkg-configuration.json` | Repository dependency registry configuration | Repository-wide dependency/toolchain policy (retain at root) | vcpkg registry baseline for all product targets |
| `vcpkg.json` | Repository dependency manifest | Repository-wide dependency/toolchain policy (retain at root) | Declares assimp, miniaudio, stb, nlohmann-json and openssl for the project |

### Ownership result

All 25 pre-existing external files now have an explicit current role and a proposed final owner. Repository-level metadata, package orchestration, documentation and automation are legitimate root responsibilities; product implementation and domain tests are not. The cross-domain tests are explicitly marked for decomposition rather than assigned an invented single-system owner.

## 3. Include inventory extracted from external C++ files

### Windows entry point: `src/Platform/Windows/WinMain.cpp`

Product headers included directly:

- `GPlatform/Core/Logger.hpp`, `GPlatform/Core/EngineRuntime.hpp`
- Editor: `EditorPanels.hpp`, `AudioEditorWindow.hpp`, `CreatorStudioWindow.hpp`, `AndroidExportProcessBridge.hpp`, `AndroidPerformanceWindow.hpp`, `WorldEditorWindow.hpp`, `LogViewerWindow.hpp`, `Theme.hpp`, `ThemeRepository.hpp`, `ThemeProfilesDialog.hpp`, `ThemeDesigner.hpp`, `ThemeChangeDispatcher.hpp`
- Project: `AssetRegistry.hpp`, `AssetCooker.hpp`, `ProjectExportService.hpp`, `AssetPipeline.hpp`, `ProjectManager.hpp`, `ProjectDocument.hpp`, `ProjectRecoveryService.hpp`
- Scene: `SceneManager.hpp`, `AsyncSceneLoader.hpp`
- Input: `InputSystem.hpp`
- Runtime: `Runtime/Internal/GameRuntime.hpp`
- Timeline: `TimelineEngine.hpp`, `TimelinePlaybackRuntime.hpp`, `TimelineSerializer.hpp`
- Audio: `TimelineAudioMixer.hpp`

This is a direct multi-level dependency surface and a lifecycle/composition hotspot. It is not evidence that Level 10 should own the underlying domain implementations.

### Root tests: product include mapping

| Test | Product headers included | Proposed test owner |
|---|---|---|
| AtomicConfigurationPersistenceTests | `Core/AtomicConfigurationStore.hpp` | Level 1 Configuration |
| ConfigurationLayerStackTests | `Core/ConfigurationLayerStack.hpp`, `Core/ConfigurationProfiles.hpp` | Level 1 Configuration |
| ConfigurationProfilesTests | `Core/ConfigurationProfiles.hpp` | Level 1 Configuration |
| ConfigurationSecurityTests | `Core/ConfigurationSecurity.hpp`, `Core/Configuration.hpp` | Level 1 Configuration |
| ConfigurationTestingFrameworkTests | `Core/AtomicConfigurationStore.hpp`, `Core/ConfigurationLayerStack.hpp`, `Core/ConfigurationProfiles.hpp`, `Core/EventBus.hpp` | Level 1 Configuration |
| ConfigurationValidationTests | `Core/Configuration.hpp`, `Core/EventBus.hpp` | Level 1 Configuration |
| CoreSystemsTests | `Core/Configuration.hpp`, `Core/EventBus.hpp`, `Core/Memory.hpp`, `Core/ResourceManager.hpp`, `Core/SystemScheduler.hpp`; Project AssetRegistry/AssetCooker/ProjectManifest/AssetPipeline; Scene World/WorldSerializer/StructuralChangeCommandBuffer/SceneManager/SceneSerializer; Modeling Mesh/MeshSerializer | Split Level 1/2/3/4 |
| EditTransactionTests | `Editor/EditTransaction.hpp` | Level 10 EditorUI |
| RuntimeFaultRecoveryTests | `Core/RuntimeFaultRecovery.hpp`, `Core/RuntimeEventOrchestrator.hpp`, `Core/RuntimeTaskCoordinator.hpp`, `Core/JobSystem.hpp` | Level 6 runtime/fault recovery |
| SerializationBenchmarkStressTests | `Scene/SceneSerializer.hpp` | Level 3 WorldPersistence |
| StateMachineTests | `Core/StateMachine.hpp` | Level 6 runtime state machine, pending contract location |
| StressSanitizerTests | `Core/EventBus.hpp`, `Core/JobSystem.hpp`, `Core/Memory.hpp`, `Core/ResourceManager.hpp`, `Scene/SceneManager.hpp`, `Scene/World.hpp` | Split Level 1/3/6 |

Standard-library and Windows SDK includes are omitted from the table because they do not establish GPlatform domain ownership.

## 4. CMake references, targets and unresolved paths

### 4.1 CMake inventory

The recursive Git tree contains 114 files named `CMakeLists.txt` or matching `*.cmake` / `*.cmake.in`. The root `CMakeLists.txt` and `src/CMakeLists.txt` were inspected in full for source paths, include paths, add_subdirectory calls, target definitions, target links, tests and package/install references.

Root-level wiring currently includes:

- `add_subdirectory(src)` and direct root ownership of the `GPlatform` Windows executable.
- Root-level `GPlatformRuntime` links to Level 6 RuntimeExecution, Level 1 TracingProfiling, Level 11 command targets, Level 8 media targets, Level 3 scene targets and Level 5 rendering targets.
- Root test targets compile Level-owned test sources and a number of `tests/Core/*` files directly.
- Multiple root test targets still use `${PROJECT_SOURCE_DIR}/include`, despite the recursive tree containing no tracked root `include/GPlatform` files.
- `src/CMakeLists.txt` defines `GPlatformRuntime` from source files owned by Levels 2, 3, 6 and 8, then exports/install-copies headers from many owners. This is the primary build ownership aggregation defect.
- The root build copies Level 1 Configuration Profiles to the build tree. This is a generated build output, not a second tracked configuration owner.

### 4.2 CMake path existence check

A path-reference scan across the two root-level CMake orchestrators found 126 explicit file/path references. Ten references do not resolve to tracked files in the pre-change Git tree:

| Referring file | Missing referenced path | Required decision |
|---|---|---|
| `CMakeLists.txt` | `src/Scene/SceneManager.cpp` | Remove stale source reference or replace with the actual Level 3 owner target; do not create a stub |
| `CMakeLists.txt` | `Levels/Level_1_Foundation/LoggingDiagnostics/tests/Engine/AsyncLoggerTests.cpp` | Find the canonical logging test or remove/update the stale test reference |
| `CMakeLists.txt` | `src/Core/Logger.cpp` | Link the actual Level 1 LoggingDiagnostics implementation target; do not compile a missing root source |
| `CMakeLists.txt` | `Levels/Level_1_Foundation/LoggingDiagnostics/tests/Runtime/RuntimeDiagnosticsTests.cpp` | Find canonical RuntimeDiagnostics tests and update the reference |
| `CMakeLists.txt` | `tests/Core/ScenePickingTests.cpp` | Locate canonical owner test or remove stale reference with evidence |
| `CMakeLists.txt` | `tests/Core/SceneIntegrationStressTests.cpp` | Reconcile with Level 3 WorldIntegrationStress tests; remove stale duplicate reference if appropriate |
| `CMakeLists.txt` | `tests/Core/AdditiveSceneLoadingTests.cpp` | Locate canonical Level 3 AsyncSceneLoading test or remove stale reference |
| `CMakeLists.txt` | `tests/Core/AsyncSceneSavePipelineTests.cpp` | Locate canonical Level 3 transactional/async save test or remove stale reference |
| `src/CMakeLists.txt` | `include/GPlatform/Project/AssetReference.hpp` | Legacy root-header existence check; Level 2 already contains `AssetRegistry/include/GPlatform/Project/AssetReference.hpp` |
| `src/CMakeLists.txt` | `Levels/Level_1_Foundation/LoggingDiagnostics/integrations/editor/LogViewerWindow.cpp` | Wrong owner path; the tracked implementation is under Level 6 RuntimeDiagnostics integrations |

The 126-reference scan includes repeated paths. It is not a claim that all 114 CMake files have already had their complete internal dependency graph parsed. The remaining Level-owned CMake files must be parsed before source migration to complete the full include/source/target graph. This is an explicit outstanding baseline task, not a passed check.

### 4.3 High-impact target/link ownership observations

- `GPlatformRuntime` is currently defined in `src/CMakeLists.txt`, but aggregates implementation files owned by Levels 2, 3, 6 and 8. This target must be decomposed or explicitly justified as a facade without source ownership.
- The root file links `GPlatformRuntime` to `GPlatformRuntimeExecution`, `GPlatformLevel1TracingProfiling`, command execution targets, Level 8 media targets, and scene/render targets. The direction and visibility of each link must be checked against the owning target's public contract.
- `GPlatform` is the Windows Studio executable and currently consumes `WinMain.cpp` from the external `src/` tree.
- Tests are partly declared in root CMake and partly in Level-owned CMake. Each domain test should be registered by its owner; root CMake should compose/enable tests, not own their source lists.
- The root install logic installs a broad mixture of owner headers, plus the legacy root include directory. Package export ownership needs a separate decision after target decomposition.

## 5. Documentation path references and historical drift

- `FBI.MD` and `real.md` describe an earlier inventory of 43 external files. The current Git tree contains 25 tracked external files. The older number is historical, not the present baseline.
- Both documents refer to root `include/GPlatform`, `src`, `tests/Core` and `Config` as migration subjects. The current tree confirms `src/` and `tests/Core/`; it does not contain tracked root `include/GPlatform` or root `Config/` files.
- `real.md` points to older commit `47ed002e9d73c6f0f535074f0ff1e228566812ef` in evidence URLs. These are not references to the current pre-change HEAD.
- `FBI.MD` and `real.md` remain useful as historical architecture evidence, but their file counts, paths and claims must be reconciled with this snapshot before later migration phases use them as current facts.
- The two workflow files contain operational references to build/package paths. They remain automation-owned and were read only; no workflow was run.

## 6. Build/test baseline status

No local repository checkout is available in the execution filesystem, and no configured Windows/MSVC toolchain or vcpkg build tree is available. Therefore configure, generate, compile and CTest could not be run against the pre-change tree in this session. No GitHub Actions workflow was dispatched, rerun or otherwise triggered.

The remote CMake reference scan already exposes unresolved paths listed in §4.2, so it would be inaccurate to report a successful baseline build. The next local build-capable pass must capture the exact configure command, generator, compiler/toolchain versions, build targets and test results before source movement.

## 7. Phase 0 gate status

| Gate | Status | Evidence / remaining work |
|---|---|---|
| Update/read current `main` and recursive Git tree | PASS | HEAD and recursive tree captured from `main` |
| Record pre-change HEAD and Tree SHA | PASS | §1 |
| Recount all tracked files outside `Levels/` | PASS | 25 files, listed in §2 |
| Assign current/final ownership to each external file | PASS WITH DEFERRED DOMAIN SPLITS | §2; aggregate tests explicitly require splitting |
| Extract all includes | PARTIAL | All external C++ translation units were mapped; module-level include graph still needs full scan |
| Extract all CMake source references and target links | PARTIAL | Root and `src/CMakeLists.txt` inspected; 114 CMake files inventoried; remaining module files need complete parsing |
| Extract documentation path references | PARTIAL | `README.md`, `FBI.MD`, `real.md` and workflow path references inspected; complete docs corpus scan remains |
| Record successful pre-change build/tests | BLOCKED BY ENVIRONMENT | No local checkout/Windows toolchain; no workflow was run |
| Delete/move files only after dependency map completion | PASS | No source file was moved or deleted |

**Conclusion:** the external-file ownership inventory is complete for the 25 files present in this snapshot. The full dependency-map gate is not yet passed because all 114 CMake files and the complete documentation/include reference corpus have not yet been parsed, and a local pre-change build baseline is unavailable. No source migration should begin until those remaining scans and the environment-specific baseline are recorded.

## 8. Non-negotiable repository operation constraints

- Repository: `melissaslimane2020/GPlatform` only.
- Branch: `main` only. No branch creation.
- Do not dispatch, rerun, or otherwise trigger GitHub Actions/workflows. Workflow execution is manual and user-owned.
- Do not move or delete source files before completing the dependency map and recording the baseline.
