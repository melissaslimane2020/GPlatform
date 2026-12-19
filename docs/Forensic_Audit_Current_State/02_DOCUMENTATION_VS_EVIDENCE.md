# 02 — Root-documentation claims versus repository evidence

## 2.1 Evidence rules

The four requested documents are compared against tracked implementation, CMake target definitions, test source/registration, and explicit platform/build guards. A documentation statement is not promoted to fact merely because it is detailed. Equally, source presence is not treated as successful compilation or execution.

## 2.2 README.md

| Claim in README | Repository evidence | Finding |
|---|---|---|
| “Implemented editor foundation” includes project/scene persistence, ECS, Hierarchy and Inspector | `src/Platform/Windows/WinMain.cpp`; `Levels/Level_1_Foundation`; Level 2 ProjectManagement/AssetRegistry; Level 3 ECSWorld/WorldPersistence; Level 10 EditorUI/Hierarchy; root CMake wiring | Broadly supported as source-level editor foundation. Not evidence of verified Windows operation. |
| “This is an actively developing editor foundation, not yet a complete game engine.” | Missing/partial physics, gameplay scripting, full runtime rendering independence, packaging/export, and platform verification are visible in source/build graph | Accurate and appropriately cautious. |
| Rendering, viewport, physics, audio, scripting, asset importers, game packaging “remain future work” | Level 5 contains D3D11 core, D3D11 viewport, scene renderer, runtime renderer and D3D12 backend source. Level 7 has a miniaudio engine and tests. Level 2 has OBJ/MTL/WIC and optional Assimp import code. Level 8 has media/timeline code. | **Stale/overbroad wording.** Some of these are implemented partially or as foundations; physics and scripting remain absent/unfinished. “Future work” incorrectly erases source already present. |
| No Windows build or runtime test is claimed until verified with MSVC on Windows | `.github/workflows/manual-windows-build.yml` is a manual Windows 2022 workflow; docs explicitly state build/tests not run | Correct as a verification boundary in the inspected documentation; the workflow definition itself is not proof it has passed. |

## 2.3 ROADMAP.md

| Claim | Repository evidence | Finding |
|---|---|---|
| Phase 1 and 2 implemented in source, Windows verification pending | Level 1/2/3/10 source, root app and CMake targets, tests | Generally consistent, though the roadmap's phase labels are too coarse to represent the present 11-Level tree. |
| Phase 3 DirectX 12 graphics foundation and viewport: “Not started” | `Levels/Level_5_Rendering_and_3D_Engine/Direct3D12Backend/src/D3D12Backend.cpp` (6,315 bytes), matching public headers, CMake target `GPlatformRenderingBackend`, and `D3D12BackendTests.cpp` | Explicit documentation drift. D3D12 source and a test target exist; it is not “Not started”. The implementation is still a backend/resource foundation, not a complete scene renderer. |
| Phases 4–9 all “Not started” | Audio Level 7, timeline/video Level 8, screen recording Level 9, studio UI Level 10 and command automation Level 11 contain substantial code, CMake and tests | Roadmap is materially stale as a description of the current repository. The phase numbering no longer maps to the current Level architecture. |
| “No MSVC build, Windows runtime test, or automated test suite has been run in this environment.” | No build/test execution was performed for this audit; workflow YAML only defines future/manual execution | The statement is a verification disclaimer, not a claim that the systems do not exist. It must not be conflated with the stale “Not started” rows. |

## 2.4 docs/ENGINE_IMPLEMENTATION_STATUS.md

This file explicitly says a Git commit is not evidence of a successful Windows build or test run. That caution is valid. Its content, however, is an increment log rather than a reliable current snapshot.

| Claim/state in document | Current repository evidence | Finding |
|---|---|---|
| Repository baseline names `selimansalim7/GPlatform` and an old commit baseline | Current authoritative remote is `melissaslimane2020/GPlatform`; audit baseline is `391e2786bfc44be3a2044c903dc1ba66b324096a` | High-risk stale provenance. Readers cannot infer current branch/revision from this document. |
| Renderer is D3D11 viewport/device/swap-chain with missing full material/light/shadow pipeline | D3D11 core, viewport, scene renderer, runtime renderer and D3D12 backend code are now distributed across Level 5; Android Vulkan implementation also exists | Partially stale. The missing full production rendering pipeline remains a real limitation, but the file omits newer modules/backends. |
| Audio engine is miniaudio-backed with playback, streaming, spatial controls, buses and ducking; remaining DSP/device/capture work | Level 7 Engine/VoiceManagement/AudioDSP/AudioDeviceRecovery/AudioQualityDiagnostics plus CMake/tests | The described playback increment has source support; the document itself says device/platform validation remains. It is not proof of complete audio workstation functionality. |
| Game Runtime facade and fixed-step runtime exist, but standalone player/render/export boundaries remain incomplete | `include/GPlatform/Runtime/GameRuntime.hpp`, `src/CMakeLists.txt`, Level 5 RuntimeRenderer and Level 6 AndroidGameRuntime | Partly supported, but the current document does not fully inventory later Level 5 and Android code. Desktop and Android runtime claims must be separated. |
| Windows/MSVC build and CTest “NOT RUN” | Workflow is manual-only; no test execution was performed during this audit | Correct verification caution. No passing build/test result is established by file presence. |

## 2.5 docs/ARCHITECTURE.md

| Claim | Current repository evidence | Finding |
|---|---|---|
| Windows Desktop/MSVC is the product platform; non-Windows root configuration rejected | Root CMake rejects non-Windows after Android-native and audio-only early-return paths | Accurate only with qualification: Android native and audio-only are explicit exceptions/build graphs. |
| Runtime, D3D11 core, scene renderer, runtime renderer and standalone Win32 Player are defined | `src/CMakeLists.txt`, Level 5 CMake modules and source, root CMake target wiring | Strong source/build-graph evidence. It does not establish that the full stack has been built or launched. |
| GPlatformCooker creates `.gpack` transport archives, not self-contained executables | Root `src/CMakeLists.txt` and project/asset code include cooker/player targets; package is explicitly described as content transport | This is an important scope limitation and not equivalent to a finished game-export pipeline. |
| Follow-up says DirectX 12 backend is planned | Level 5 has a concrete D3D12Backend implementation, adapter, target and tests | Stale. D3D12 has a partial code foundation; not a completed renderer. |
| Follow-up lists audio as future work | Level 7 audio source and CMake modules exist; root build adds Level 7 | Stale if read as “no audio code”. Correct only if it means full audio workstation/product completeness. |
| Follow-up lists game export, dependency collection and packaging | Level 2 Android Exporter is a real Python pipeline; desktop Cooker packages project assets/scenes; Android UI module is README-only | Too broad. Android project generation/build orchestration exists, but this is not proof of a completed, integrated end-user export workflow or self-contained desktop game export. |

## 2.6 Build-graph facts that constrain interpretation

- Root `CMakeLists.txt` has an Android-native option that requires the official NDK toolchain, adds the Level 2 Android native CMake subtree, then returns.
- Root `CMakeLists.txt` has an audio-only option that adds Level 7 Audio and returns.
- The ordinary editor/player build is explicitly Windows-only; non-Windows configuration fails.
- Level 5 D3D11 and D3D12 targets are added to the Windows graph. The Android Vulkan target is built only through the Android native graph.
- CTest registration is conditional on build options/BUILD_TESTING in the respective module CMake files. A test file existing in Git does not prove it is registered in every configuration.

The result is not “everything in docs is false” and not “everything in source is complete”. The actual repository is materially more implemented than the stale roadmap suggests, but materially less verified and less product-complete than the most expansive architecture descriptions could imply.
