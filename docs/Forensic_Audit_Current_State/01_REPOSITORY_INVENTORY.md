# 01 — Repository inventory and structure

## 1.1 Baseline and top-level layout

Baseline commit: `391e2786bfc44be3a2044c903dc1ba66b324096a` on `main`. The recursive Git tree contains 2,337 entries; GitHub reported the recursive tree as not truncated.

Tracked top-level paths:

| Path | Observed contents / role | Evidence |
|---|---|---|
| `.github/` | Two workflow definitions: Android platform readiness and manual Windows build | `.github/workflows/android-platform-readiness.yml`, `.github/workflows/manual-windows-build.yml` |
| `CMakeLists.txt` | Root build graph, Windows guard, Android native early-return path, audio-only early-return path, and module wiring | `CMakeLists.txt` (68,585 bytes) |
| `Config/` | Four profile files: Development, Editor, Player, Production | `Config/Profiles/*.cfg` |
| `GPlatform/Events/` | Documentation/README tree only; no tracked C++ implementation or test source in this legacy path | 11 tracked files, all Markdown |
| `Levels/` | Canonical numbered system/module hierarchy; the majority of the repository's implementation and tests | 11 level directories |
| `cmake/` | One package-config template | `cmake/GPlatformRuntimeConfig.cmake.in` |
| `docs/` | 11 root-level Markdown documents before this audit folder | `docs/*.md` |
| `include/` | Ten public headers; not an empty include skeleton | See inventory below |
| `src/` | Root application entry point and root target definition; most implementation is elsewhere under Levels | `src/Platform/Windows/WinMain.cpp`, `src/CMakeLists.txt` |
| `tests/` | 18 root-level C++ test files, chiefly core/runtime/world tests | `tests/Core/*.cpp` |
| `vcpkg.json`, `vcpkg-configuration.json` | Dependency manifest and registry baseline configuration | Root manifests |

## 1.2 Root source/header/test density

| Area | Tracked files | Bytes | Concrete observation |
|---|---:|---:|---|
| `src/` | 2 | 200,678 | `WinMain.cpp` is 180,295 bytes; `src/CMakeLists.txt` is 20,383 bytes |
| `include/` | 10 | 141,823 | Public input/runtime/world headers, including `GameRuntime.hpp` (45,394 bytes) |
| `tests/` | 18 | 223,544 | C++ tests for configuration, runtime API, fault recovery, lifecycle, stress, and world integration |
| `docs/` | 11 | 103,316 | Root docs are substantial but not all synchronized with the current tree |
| `GPlatform/Events/` | 11 | 21,780 | README/Markdown only; no implementation under this path |

The root `src/` directory is therefore not a large engine source tree by itself. Its principal application translation unit is large, while reusable implementation is distributed through `Levels/`. Conversely, `GPlatform/Events/` is a documentation-only legacy-looking path and must not be mistaken for the actual event implementation; the active event code is under Level 1.

## 1.3 Numbered Level inventory

Counts below include tracked blobs within each Level. “Source files” counts C/C++ implementation files and Python files; “headers” counts common C/C++ header extensions; “test files” counts paths matching test/tests naming. Counts are structural evidence, not a measure of passing behavior.

| Level | Files | Source files | Source bytes | Headers | Header bytes | Test-like files | Test bytes | CMakeLists | Markdown |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 Foundation | 405 | 122 | 555,699 | 166 | 199,801 | 76 | 315,622 | 16 | 84 |
| 2 Project/Asset | 253 | 81 | 1,775,036 | 34 | 90,774 | 34 | 649,985 | 8 | 96 |
| 3 World/Scenes | 128 | 30 | 388,602 | 41 | 470,433 | 25 | 287,358 | 7 | 50 |
| 4 Content Editing | 36 | 11 | 80,992 | 5 | 5,710 | 6 | 31,587 | 6 | 14 |
| 5 Rendering/3D | 61 | 21 | 287,207 | 15 | 47,242 | 8 | 45,422 | 7 | 17 |
| 6 Runtime/Execution | 293 | 127 | 478,422 | 104 | 177,157 | 77 | 292,082 | 8 | 49 |
| 7 Audio | 52 | 15 | 531,951 | 17 | 160,762 | 8 | 230,004 | 8 | 12 |
| 8 Video Editing | 50 | 19 | 236,187 | 13 | 167,626 | 11 | 114,382 | 7 | 11 |
| 9 Screen Recording | 15 | 6 | 53,921 | 3 | 6,066 | 3 | 3,272 | 3 | 3 |
| 10 Studio UI/UX | 84 | 32 | 757,761 | 25 | 90,237 | 13 | 99,052 | 9 | 18 |
| 11 Commands/Automation | 34 | 7 | 22,994 | 7 | 59,670 | 7 | 22,994 | 7 | 13 |

A Level can have many Markdown files and many test-like files without a correspondingly complete implementation. Level 2 and Level 7 have especially high byte counts, but the Level 2 figure includes Python exporter/tooling and Level 7 includes large documentation/fixtures/tests; raw size is not product completeness.

## 1.4 Selected structural observations by Level

- **Level 1:** Configuration, DependencyGraph, EventBus, JobSystem, MemoryResources, TracingProfiling. It has the strongest combination of implementation, public headers, CMake modules, and tests.
- **Level 2:** ProjectManagement, AssetRegistry, AssetReferenceResolution, AssetImportPipeline, ResourceManagementPipeline, MediaMetadataExtraction, DependencyExtraction, AsyncMediaProcessing, and AssetCooking. Android exporter Python modules are present and substantial.
- **Level 3:** ECSWorld, SceneManager, WorldPersistence, AsyncSceneLoading, SceneRecovery, SceneInstancing, WorldStreaming, WorldStateSynchronization, SceneRuntimeSynchronization, and related systems. Many have C++ and tests.
- **Level 4:** GeometryUndoRedo, MeshEditing, MeshOperations, MeshSerialization, PrimitiveFactory. Small implementation footprint relative to the later studio layers.
- **Level 5:** Direct3D11RenderCore, Direct3D12Backend, ModelRendering, RuntimeRenderer, Viewport3D, RenderQuality, ShaderPipeline, VulkanBackend, and OpenGLESBackend. The latter is not a standalone backend implementation directory.
- **Level 6:** EngineRuntime, GameSessionController, RuntimeDiagnostics, RuntimePluginArchitecture, and AndroidGameRuntime. AndroidGameRuntime is a separate, materially less complete branch of runtime functionality than the desktop runtime.
- **Level 7:** Engine, VoiceManagement, AudioDSP, AudioAutomation, AudioDeviceRecovery, AudioQualityDiagnostics, Workstation, and Integrations.
- **Level 8:** AudioVideoSynchronization, MediaFoundationDecoder, TimelineClips, TimelinePlaybackRuntime, TimelineOfflineRenderer, VideoComposition, KeyframesAndTemporalAutomation, ColorCorrection, and ColorGrading.
- **Level 9:** FrameTiming and MP4Validation. The Level has only 15 tracked files and a very small test body.
- **Level 10:** EditorUI, ContentBrowser, Hierarchy, WorldEditorWindow, AudioEditorWindow, AndroidGameExportUI, ThemeSystem, ThemeDesigner, ThemeProfilesRepository, WidgetStylingEngine, and SceneChangeHistory. Several UI modules have large translation units.
- **Level 11:** CommandDependencyGraph, CommandHistoryStore, CommandPermissionSystem, CommandScheduling, ConditionalCommandExecution, EntityTargetResolution, and TransactionalCommandExecution. Many modules have CMake and tests, but several headers dominate the implementation footprint.

## 1.5 Empty/scaffolding versus code-bearing directories

The repository does not reduce to empty folders: every Level contains some real source and/or tests. However, there are meaningful scaffolding/documentation-only pockets:
- `GPlatform/Events/include/GPlatform/Events`, `GPlatform/Events/src`, and its categorized `tests/*` directories contain README files only.
- `Levels/Level_10_Studio_Interface_and_User_Experience/AndroidGameExportUI` has a README but no corresponding C++ header/source/test in the tree.
- Multiple AndroidGameRuntime subfolders (AndroidApplication, AndroidInput, AndroidLifecycle, AndroidServices, AndroidStorage, AndroidWindow) are README-only; actual host/lifecycle contracts reside in the shared AndroidGameRuntime include tree.
- `Levels/Level_5_Rendering_and_3D_Engine/OpenGLESBackend` contains README documentation; its described GLES implementation is embedded in `VulkanBackend/AndroidGraphicsBackend.cpp`, not in a standalone OpenGLES module.

“Directory exists” and “README describes a subsystem” are not counted as implementation unless there is code or a concrete build target.
