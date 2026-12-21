# GPlatform — Immutable architecture baseline and external-file ownership map

**Snapshot:** 2026-12-21  
**Repository:** https://github.com/melissaslimane2020/GPlatform  
**Branch:** `main`  
**Purpose:** Establish the pre-migration baseline and dependency map. This phase does not move or delete product files.

## 1. Immutable Git baseline (before this baseline refresh)

| Evidence | Value |
|---|---|
| HEAD | `495b511b8bef668f574ccb129b465eed58659cf4` |
| Tree SHA | `dcde7124e7ca3b6416db82d3a4e7b72ea2a43386` |
| Recursive tree response | `truncated=false` |
| Tree entries | 2,180 |
| Tracked files (blob entries) | 1,389 |
| Files under `Levels/` | 1,373 |
| Tracked files outside `Levels/` | 16 |
| CMake build/script files | 118 |
| Root `CMakeLists.txt` declarations | 42 `add_subdirectory`, 59 `add_executable`, 4 `add_library`, 63 `add_test` |
| Root CMake literal Level source references | 64 |
| Local configure/build/CTest baseline | Not executable in this session: no local checkout and no configured Windows/MSVC toolchain are mounted. |
| Workflow execution | None. Workflow files were read as data only; no Actions or workflows were dispatched. |

The tree SHA is the immutable source snapshot for this map. `.git/` is not a tracked tree entry and is not included in the 16-file inventory.

## 2. Complete tracked inventory outside Levels/

The following is the complete set of 16 blob paths from the recursive Git tree. Every path has a current role, a final ownership decision, and its known consumers/build/test/documentation relationships. “Final owner” means the appropriate long-term boundary, not authorization to move the file.

| Path | Current owner / role | Final owner / decision | Consumers, build targets, tests and documentation |
|---|---|---|---|
| `.gitattributes` | Repository-wide Git normalization | Repository governance; retain at root | Consumed by Git checkout/diff behavior. No product target or test. |
| `.github/workflows/android-platform-readiness.yml` | Manual repository automation | Repository automation; retain under `.github/workflows/` | Workflow references Level 2 Android Exporter/toolchain files, vcpkg manifests, and Android SDK/NDK setup. No CMake target consumes the YAML. Manual-only; not run in this audit. |
| `.github/workflows/manual-windows-build.yml` | Manual repository automation | Repository automation; retain under `.github/workflows/` | Workflow checks out the repository, installs the pinned vcpkg baseline, configures/builds the Windows product and collects diagnostics. It consumes root CMake and Level-owned build inputs. Manual-only; not run in this audit. |
| `.gitignore` | Repository-wide generated/local-file policy | Repository governance; retain at root | Git ignores build/out/cmake-build, IDE files, binaries and local logs. No product target or test. |
| `ARCHITECTURE_BASELINE_2026-12-21.md` | Previous architecture inventory | Repository architecture record; retain at root and replace only with a newly evidenced snapshot | Documents root-file ownership, target/test ownership and migration gates. Cross-references `FBI.MD`, `REPOSITORY_ROOT_ALLOWLIST.md`, `real.md` and Level ownership contracts. No build target. |
| `CMakeLists.txt` | Root build entry point; currently also owns product-level test declarations and an interface adapter target | Retain as coordinator, but migrate system test target declarations into their owning system CMake files and move the Level 1 adapter target to its owner | Adds 42 Level directories; declares 59 executable targets, 4 library targets and 63 CTest registrations. Current root-owned test target families cover Levels 1, 2, 3, 4, 5, 6, 7, 8 and 10/11. It also declares `GPlatformLevel1DependencyGraphAdapters` (should be owned by Level 1 DependencyGraph) and `GPlatformSceneCommandProcessorTestSupport` (should be owned by Level 3 SceneManager test support). It links many Level targets to `GPlatformRuntime`, and configures audio-only/Android/Windows modes. It runs `VerifyRepositoryLayout.cmake` at configure time, and registers `VerifyDomainPublicInterfaceOwnership.cmake` and `VerifyTestOwnership.cmake` as CTest checks. |
| `FBI.MD` | Forensic inventory; its prior audited HEAD was stale (`fd0685a...`) | Repository forensic record; retain at root and refresh from complete Git tree evidence | Read alongside `ARCHITECTURE_BASELINE_2026-12-21.md`, `real.md` and the root allowlist. No build target. |
| `README.md` | Product/repository entry documentation | Repository documentation; retain at root | Human entry point for product overview, level map and getting started. Links/readers lead into Level documentation and root build instructions. No product target. |
| `REPOSITORY_ROOT_ALLOWLIST.md` | Normative root-path exception contract | Repository architecture/build governance; retain at root | Human-readable counterpart to the exact path list in `cmake/VerifyRepositoryLayout.cmake`. Must be updated in lockstep with that executable allowlist. No product target. |
| `cmake/GPlatformRuntimeConfig.cmake.in` | Installed package-config template | Runtime package/export contract; retain as package metadata unless the package owner is relocated as one unit | Consumed by `Levels/Level_6_Game_Runtime_and_Execution/RuntimeBuild/CMakeLists.txt` via `configure_package_config_file()`; installs `GPlatformRuntimeConfig.cmake` alongside `GPlatformRuntimeTargets.cmake`. Package config calls `find_dependency(assimp CONFIG REQUIRED)` and `find_dependency(Threads REQUIRED)`. |
| `cmake/VerifyDomainPublicInterfaceOwnership.cmake` | Cross-repository static ownership guard | Repository build governance; retain under `cmake/` | Registered by root CMake as `GPlatform.DomainPublicInterfaceOwnership` when `GPLATFORM_BUILD_TESTS` is enabled. Checks root include retirement and Level 10 WinMain/WindowsEditorHost/ApplicationComposition ownership. |
| `cmake/VerifyRepositoryLayout.cmake` | Cross-repository layout/allowlist guard | Repository build governance; retain under `cmake/` | Executed by root CMake during configure before product targets. Reads the tracked working-tree layout, exact root allowlist, Level roots and active CMake metadata. |
| `cmake/VerifyTestOwnership.cmake` | Cross-repository system-test placement guard | Repository build governance; retain under `cmake/` | Registered by root CMake as `GPlatform.TestOwnershipContracts` when `GPLATFORM_BUILD_TESTS` is enabled. Rejects root `tests/Core/`, stale references and duplicate root source registrations. |
| `real.md` | Historical architecture migration plan | Repository architecture record; retain at root as historical plan, but clearly distinguish completed/current state from historical findings | References `FBI.MD`, `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`, root allowlist and Level ownership contracts. Its historical source-path findings are not current inventory evidence. |
| `vcpkg-configuration.json` | Third-party registry selection and baseline pin | Repository dependency governance; retain at root | Consumed by vcpkg during dependency resolution and by both manual workflow definitions. Pins the builtin registry baseline `db20020a4860fff83f4345c0f67f24eba553b7d7`. |
| `vcpkg.json` | Project third-party dependency manifest | Repository dependency governance; retain at root | Consumed by vcpkg manifest mode. Declares assimp, miniaudio, stb, nlohmann-json and openssl. No product source ownership. |

### 2.1 Root CMake ownership debt found before migration

The root file is not yet a pure coordinator. The 59 executable, 4 library and 63 test declarations are syntactically located there even where their source files live under a Level. This creates build-metadata ownership leakage, not a second source copy. The migration destination must be determined by each target's source/test owner:

- Level 1: JobSystem, DependencyGraph, MemoryResources, TracingProfiling, EventBus and Configuration tests.
- Level 2: ProjectManagement, AssetRegistry, AssetImportPipeline, AssetReferenceResolution, AsyncMediaProcessing and ResourceManagementPipeline tests.
- Level 3: EntityRelationshipManager, TransformSystem, SceneManager, SceneInstancing, ECSWorld, WorldPersistence, WorldStreaming, WorldStateSynchronization, SceneReferenceManagement and world/scene integration tests.
- Level 4: mesh/modeling and geometry test targets.
- Level 5: Viewport3D/rendering integration tests.
- Level 6: RuntimeExecution, RuntimeDiagnostics and RuntimePluginArchitecture tests.
- Level 7: Audio Engine tests.
- Level 8: Timeline, playback, MediaFoundationDecoder, VideoComposition, ColorCorrection/ColorGrading and synchronization tests.
- Level 10: ContentBrowser and Hierarchy tests.
- Level 11: ConditionalCommandExecution tests.

Two non-test targets are especially important: `GPlatformLevel1DependencyGraphAdapters` belongs with Level 1 DependencyGraph; `GPlatformSceneCommandProcessorTestSupport` belongs with Level 3 SceneManager's tests. Root CMake also links Level-owned targets to the aggregate runtime. The aggregate link orchestration may remain at root only if it stays dependency wiring and does not redeclare implementation sources.

The root file contains 64 literal Level source references. These must be reviewed individually before moving target declarations; a source reference in a test target is a test build dependency and does not make the root the source owner.

## 3. Build, include and target-reference extraction

Evidence inspected at this snapshot:

1. Complete recursive Git tree, including all tracked path names and blob SHAs.
2. Entire root `CMakeLists.txt` (928 lines): all `add_subdirectory`, `add_executable`, `add_library`, `target_link_libraries`, `add_test`, install/export declarations and literal Level source references.
3. `RuntimeBuild/CMakeLists.txt`: runtime aggregation, Level owner subdirectories, public include interfaces, three runtime test targets, install/export and package-config generation.
4. The three root CMake guards and the package-config template.
5. Both workflow YAML files, vcpkg manifests, root allowlist, README, `FBI.MD` and `real.md`.

Important dependency edges established:

- Root CMake → `cmake/VerifyRepositoryLayout.cmake` at configure time.
- Root CMake → Level CMakeLists through 42 `add_subdirectory()` calls.
- Root CMake → `cmake/VerifyDomainPublicInterfaceOwnership.cmake` and `cmake/VerifyTestOwnership.cmake` through CTest registrations.
- Root CMake → numerous Level-owned targets through `target_link_libraries()`; root test declarations compile Level-owned test/source files.
- Level 6 RuntimeBuild → Level-owned runtime components and `cmake/GPlatformRuntimeConfig.cmake.in`; RuntimeBuild owns runtime package install/export generation.
- Manual workflows → root CMake, dependency manifests and Level-owned Android/Windows build inputs.
- `REPOSITORY_ROOT_ALLOWLIST.md` ↔ `cmake/VerifyRepositoryLayout.cmake`: the documentation and executable allowlist must remain identical.

**Coverage limit:** the connector provides the complete tree and selected full file contents, but this session does not have a local checkout or bulk blob-download facility. Therefore this baseline does not claim a repository-wide lexical extraction of every C/C++ `#include` directive from all 1,389 tracked files, nor a complete semantic scan of every documentation link/path mention. Those scans remain explicit work items; they must not be inferred from the CMake-only reference extraction above.

## 4. Baseline test/build evidence

No baseline configure, build or CTest result can be recorded. No local source checkout or configured Windows/MSVC toolchain is mounted. No workflow was triggered. A future migration must establish a real baseline in a supported local environment before deleting/moving any file whose consumers are not already proven by the static graph.

## 5. Migration gate

No source file, public header, test, system directory, compatibility shim or build script was moved or deleted as part of this baseline refresh.

A file may be moved/deleted only after its map records:
- current and final owner;
- all direct consumers and include/reference sites;
- source and target registrations, including transitive target links;
- owning tests and replacement coverage;
- documentation/examples/scripts referencing the old path;
- successful configure/build/CTest or a documented, reproducible reason why a specific check cannot run.

The next step is to close the root CMake ownership debt and complete repository-wide include/documentation reference extraction. Do not treat a structurally allowed root file as evidence that all of its internal declarations are correctly owned.
