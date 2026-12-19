# 04 — Rendering backends and Android export pipeline

## 4.1 Rendering overview

Level 5 is not an empty renderer placeholder. It contains concrete D3D11 code, a partial D3D12 backend, Android Vulkan implementation, and a GLES fallback path embedded in the Android graphics implementation. These paths are not equivalent in feature depth or host integration.

## 4.2 Direct3D 11

**Observed implementation**
- `Direct3D11RenderCore/CMakeLists.txt` defines `GPlatformD3D11RenderCore` from `D3D11RenderCore.cpp` and `D3D11GpuLifetime.cpp`, links `d3d11`, `dxgi`, and `d3dcompiler`.
- Public headers include `D3D11RenderCore.hpp`, `D3D11GpuLifetime.hpp`, and `D3D11VideoFramePresenter.hpp`.
- `Viewport3D/src/D3D11Viewport.cpp` is 61,609 bytes and `ModelRendering/src/Renderer/D3D11SceneRenderer.cpp` is 36,650 bytes.
- `RuntimeRenderer/src/Renderer/D3D11RuntimeRenderer.cpp` and `PlayerHost.cpp` provide a runtime/player-side path.
- CMake registers GPU lifetime, viewport lifecycle, scene-renderer asset lifecycle, and player-host lifecycle tests when tests are enabled.

**Actual boundary**
D3D11 is the most developed desktop graphics path. It has device/swap-chain/frame setup, viewport interaction, scene/model resource management and a runtime host adapter. The source and targets are real. However, no successful MSVC build or Windows runtime session is evidenced by this audit. Full production rendering breadth (complete material system, lighting/shadow/render-pass architecture, broad shader/material parity and resilient device-loss coverage across all consumers) is not established by these file/target checks.

**Classification:** Partially Implemented.

## 4.3 Direct3D 12

**Observed implementation**
- `Direct3D12Backend/CMakeLists.txt` defines target `GPlatformRenderingBackend`, compiles `D3D11BackendAdapter.cpp` and `D3D12Backend.cpp`, links D3D11/D3D12/DXGI.
- `D3D12Backend.cpp` is 6,315 bytes and contains device creation, direct command queue, fence signaling/waiting, upload-buffer creation, resource handles, retirement and cleanup.
- `D3D12BackendTests.cpp` is present and registered as `GPlatform.D3D12Backend` when `GPLATFORM_BUILD_TESTS` is enabled.

**Actual boundary**
This is not “Not Started”. It is also not a complete D3D12 renderer: the observed backend is primarily device/queue/fence and buffer-resource foundation. No D3D12 scene renderer, swap-chain presentation path, material pipeline or parity with the D3D11 viewport/player is established by the inspected module.

**Classification:** Partially Implemented.

## 4.4 Vulkan on Android

**Observed implementation**
- `VulkanBackend/CMakeLists.txt` is Android-only and defines shared library `GPlatformAndroidGraphicsBackend` with output name `gplatform_renderer`.
- It compiles `AndroidGraphicsBackend.cpp` (48,085 bytes) and `AndroidGraphicsBackendC.cpp` (6,360 bytes), links Android, Vulkan, EGL and GLESv3 libraries, and enables `VK_USE_PLATFORM_ANDROID_KHR`.
- Source includes Vulkan instance/device/surface/swapchain/command resources, synchronization, diagnostics/validation, shader module management, and Android native window integration.
- `VulkanValidationContractTests.cpp` and Level 6 host/renderer adapter tests exist.
- Root CMake only enters this subtree when `GPLATFORM_ANDROID_NATIVE_BUILD` is enabled and the official NDK toolchain is active.

**Actual boundary**
This is substantial Android graphics backend code and a real shared-library target. It is not evidence of a fully integrated Android GameRuntime, complete scene renderer or tested device deployment. Level 6 Android runtime CMake does not itself provide a concrete runtime shared library; it defines INTERFACE contracts.

**Classification:** Partially Implemented.

## 4.5 OpenGL ES

**Observed implementation**
- `OpenGLESBackend/README.md` explicitly states that the implementation is supplied inside `VulkanBackend/AndroidGraphicsBackend.cpp`.
- The Vulkan backend source includes EGL/GLES3 headers and maintains GLES program handles; README describes capability-checked GLES fallback and runtime shader compile/link.
- `OpenGLESBackend` has no standalone CMake target or separate backend source in the tracked tree.

**Actual boundary**
A GLES fallback path exists inside the Android graphics implementation; a separately packaged and independently integrated OpenGLES backend does not. Program compilation/cleanup does not by itself establish a complete GLES scene renderer, resource/material contract, or context-loss recovery path.

**Classification:** Partially Implemented for the embedded GLES path; **Scaffolding / Structure Only** for the standalone OpenGLESBackend directory.

## 4.6 Android Export pipeline (Level 2)

The Android export path is much more than a README. The Python implementation under `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/` contains:
- toolchain lock loading and resolution;
- Android project generation/export manifest validation;
- path traversal protection and file SHA-256 verification;
- project/asset/native-library/shader-artifact records;
- Gradle project configuration/build orchestration;
- APK/AAB artifact audit and report generation;
- device/ADB support and runtime readiness checks.

The exporter module is a 50 KB Python source file; companion modules include `gplatform_android_build.py`, `gplatform_android_toolchain.py`, `gplatform_android_adb.py`, report generation and manifest composition. The Android platform readiness workflow installs SDK/NDK/tooling, runs Python contract tests and optionally builds a supplied Android project and runs device smoke checks.

**What is real:** the project-generation and validation tooling is real source, with tests and workflow integration. The repository also has a native Android CMake build route and a Vulkan/GLES shared graphics library.

**What is not established:** a complete click-through editor export experience (Level 10 AndroidGameExportUI is README-only), an Android Level 6 concrete runtime binary, a verified APK/AAB from an actual GPlatform game project, successful install/launch on emulator/device, and end-to-end gameplay rendering through the whole Android stack.

## 4.7 Level 6 Android runtime boundary

`AndroidGameRuntime/CMakeLists.txt` defines:
- `GPlatformAndroidLifecycle` as an INTERFACE library;
- `GPlatformAndroidHostCoordinator` as an INTERFACE library linked to lifecycle;
- include paths to Level 5 Vulkan/ShaderPipeline and Level 2 native exporter headers;
- optional tests under `Tests/`.

It does not compile a concrete Android runtime source library. The source contracts are nevertheless substantive: `AndroidHostCoordinator.hpp` coordinates lifecycle, session, audio and renderer interfaces; shader manifest and artifact loader headers are sizeable; C++ tests exercise contracts. The correct description is “real contract/test code on top of an interface-only CMake runtime target”, not “complete Android runtime”.

## 4.8 Cross-platform build graph

Root `CMakeLists.txt` has three distinct branches:
1. `GPLATFORM_ANDROID_NATIVE_BUILD=ON`: requires Android NDK toolchain, adds Level 2 Android native CMake and returns.
2. `GPLATFORM_AUDIO_ONLY_BUILD=ON`: builds Level 7 audio and returns.
3. Default editor/player build: rejects non-Windows platforms and uses MSVC/Win32/D3D11/D3D12 paths.

These branches are separate build products. The existence of Android and audio build options does not make the full editor/runtime cross-platform.
