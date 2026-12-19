# 05 — Documentation drift, scope risk, and verification boundary

## 5.1 Explicit documentation drift

Severity is assigned by the likely impact of the incorrect statement on architecture, planning or release decisions.

| ID | Document | Written claim | Concrete source evidence / absence | Severity |
|---|---|---|---|---|
| D-01 | `ROADMAP.md` | Phase 3 DirectX 12 foundation/viewport is “Not started” | Level 5 has `Direct3D12Backend/src/D3D12Backend.cpp`, public headers, `GPlatformRenderingBackend` CMake target and `D3D12BackendTests.cpp` | High |
| D-02 | `ROADMAP.md` | Phases 4–9 (runtime systems, asset import, editor tools, Windows build pipeline, installer, regression) all “Not started” | Level 6 runtime, Level 2 import/export, Level 10 editor UI, Level 11 command systems, CMake targets and tests are present | Critical |
| D-03 | `README.md` | Rendering, viewport, audio and asset importers remain “future work” | Level 5 D3D11/viewport/renderer, Level 7 miniaudio/audio systems, Level 2 import pipeline all have source and targets | High |
| D-04 | `docs/ARCHITECTURE.md` | DirectX 12 is listed as planned follow-up | Level 5 D3D12 source, target and test exist | High |
| D-05 | `docs/ARCHITECTURE.md` | Audio listed as future work | Level 7 contains audio engine, automation/DSP/device-recovery modules and tests; root CMake adds Level 7 | High |
| D-06 | `docs/ENGINE_IMPLEMENTATION_STATUS.md` | Audit baseline identifies repository as `selimansalim7/GPlatform` and cites an old baseline commit | Current audited repository is `melissaslimane2020/GPlatform`, commit `391e2786bfc44be3a2044c903dc1ba66b324096a` | Critical |
| D-07 | `docs/ENGINE_IMPLEMENTATION_STATUS.md` | Renderer inventory focuses on D3D11 and does not inventory later D3D12/Android Vulkan/GLES modules | Level 5 contains D3D12 backend and Android Vulkan/GLES implementation; current CMake paths confirm targets | High |
| D-08 | `docs/ENGINE_IMPLEMENTATION_STATUS.md` | Android runtime/export is not represented as a current Level 2/5/6 cross-level pipeline | Level 2 exporter, Level 5 Android graphics backend, Level 6 Android host contracts and tests exist | High |
| D-09 | `docs/ARCHITECTURE.md` | Says root project rejects non-Windows configuration without stating the explicit Android-native and audio-only early-return exceptions | Root CMake handles `GPLATFORM_ANDROID_NATIVE_BUILD` and `GPLATFORM_AUDIO_ONLY_BUILD` before the `NOT WIN32` fatal guard | Medium |
| D-10 | `README.md` | The broad future-work sentence does not distinguish “no code” from “partial code exists” | Concrete Level 5/7/2 implementations exist, while full production integration is still incomplete | High |
| D-11 | `docs/ARCHITECTURE.md` | Describes GPlatformCooker packaging but does not distinguish this desktop content archive from Android APK/AAB generation | Desktop `.gpack` is a content transport archive; Android exporter is a separate Level 2 Python pipeline; Android UI is README-only | Medium |
| D-12 | `GPlatform/Events/` docs | Directory layout can be read as an implementation location | All 11 tracked files there are Markdown; actual event implementation lives under Level 1 EventBus | Medium |

## 5.2 Scope risk: upper layers before core stabilization

The repository contains meaningful upper-layer work before core platform/runtime/rendering integration has been verified. This creates several observable scope risks:

1. **Core contract churn propagates upward.** Level 8 timeline and media systems consume lower-level scheduling, audio, resource and rendering services. Level 10 editor UI consumes Level 3 scene/world, Level 5 rendering and Level 2 project/assets. Changes in these lower-level interfaces can invalidate large upper-level surfaces.
2. **Parallel platform paths increase integration burden.** Windows D3D11/D3D12, Android Vulkan/GLES, Android host lifecycle, audio-only portability and Media Foundation do not share one uniform validated runtime path.
3. **Editor feature breadth precedes end-to-end product proof.** Level 10 has 757 KB of source, including very large UI translation units, while AndroidGameExportUI is README-only and Android runtime CMake remains interface-only. UI surface area therefore exceeds verified export/runtime capability.
4. **Video/recording scope depends on media and renderer foundations.** Level 8 has timeline/offline-render code and Level 9 has frame timing/MP4 validation, but no evidence here establishes a complete screen-capture → timeline → encoded output workflow with robust codec/device behavior.
5. **Test-count optics can mislead.** A large number of tracked test files does not mean they are all registered in the default build, compiled on Windows, executed, or passing. Some Level 2 tests are Python contract tests; Level 6 Android tests are separate CMake targets; module tests are conditional.
6. **Large translation units concentrate risk.** Examples include `WinMain.cpp` (180,295 bytes), Level 10 `EditorPanels.cpp` (140,575 bytes), and Level 10 `AudioEditorWindow.cpp` (87,980 bytes). Their size alone does not prove poor quality, but it increases the cost of review and makes compilation/integration failures more consequential.
7. **Platform-specific code is not validated by source presence.** D3D11/D3D12 require Windows/MSVC; Android Vulkan requires NDK and Android platform libraries; Media Foundation is Windows-specific. No one successful build can validate all these branches.

## 5.3 Debt indicators visible in the tree

- Multiple subsystem folders are documentation-only while their parent Level implies a broader feature family (for example AndroidGameExportUI, selected Android runtime subfolders, OpenGLESBackend standalone directory).
- Some code is placed in one backend directory while another directory describes it as its implementation (GLES code under VulkanBackend).
- Root documentation uses a small original phase model while the repository has expanded into 11 Levels, causing stale status tables and ambiguous “future work” language.
- A current source inventory is spread across root `src/`, public `include/`, and `Levels/`; reading only one of these locations produces an incomplete picture.
- Desktop Cooker, Android exporter and editor UI are distinct paths and should not be conflated into one finished “game export” feature.

## 5.4 Windows build and test verification

**Status at this audit: NOT VERIFIED.**

- `.github/workflows/manual-windows-build.yml` uses `workflow_dispatch` and `windows-2022`; it is a manual build definition, not a record of a successful build.
- Root CMake's ordinary editor/player path is Windows-only and requires a Windows/MSVC environment.
- CMake test targets are conditional; test source presence does not prove they were built or executed.
- The audit did not invoke CMake, MSBuild, CTest, Android Gradle, NDK builds, ADB or emulator/device tests.
- The current GitHub Actions history was not used as proof of a passing full Windows product build. No claim of a green Windows build is made.

## 5.5 Final forensic assessment

GPlatform is a large, actively evolving C++ repository with substantial real implementation across foundation, project/assets, world/scenes, D3D11 rendering, Android graphics, audio, timeline/video and editor UI. It is not merely a collection of READMEs or empty folders.

It is also not demonstrated to be a finished, fully integrated, cross-platform game engine or a production-ready game studio. The principal gap is not absence of all code; it is the difference between partial subsystem implementations, CMake target presence, integration across separate platform graphs, and verified end-to-end product behavior. The current root roadmap and several root documentation statements materially under-report the code that exists, while the presence of source and tests can overstate readiness if treated as proof of build/run success.

This report contains no remediation proposals. It records observed state and evidence boundaries only.
