# Vulkan and Android graphics backend (Level 5)

Level 5 owns Android GPU device, surface, swapchain/context, presentation and GPU resource lifetime. Level 6 supplies a borrowed Android native window and lifecycle generation. Level 2 packages the resulting ABI-specific native artifact and matching shader payloads.

## Android implementation in this module

- `include/GPlatform/Renderer/Android/AndroidGraphicsBackend.hpp` publishes the Android-only backend entry point.
- `AndroidGraphicsBackend.cpp` attempts Vulkan first when requested. It creates a Vulkan instance, Android surface, presentation-capable physical/logical device, swapchain, command pool, synchronization primitives and performs a transfer-clear/present operation.
- If Vulkan is unavailable or the selected surface cannot support the implemented transfer-clear path, it records the reason and initializes an OpenGL ES 3 EGL window-surface fallback.
- EGL/GLES handles context/surface binding and swap; Vulkan and EGL resources are torn down on reinitialization/shutdown.
- The renderer retains its own `ANativeWindow` reference. Callers must pass a valid borrowed window and serialize surface changes with rendering.

## Build

This directory is an Android NDK CMake subproject. Configure it with the repository's pinned NDK toolchain file and an Android ABI, not the Windows root project:

```sh
cmake -S Levels/Level_5_Rendering_and_3D_Engine/VulkanBackend \
  -B build-android-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29
cmake --build build-android-arm64 --config Release
```

The generated native library must be published to Level 2's native artifact staging area with its ABI, SHA-256, ownerLevel=5, role=renderer, and a stable artifactId shared across ABIs. Do not copy binaries into the source tree.

## Honest capability boundary

This is a real native surface bring-up and clear/present backend, not yet the complete GPlatform 3D renderer. It does not implement scene/model submission, render passes, depth attachments, shader modules/pipelines, descriptor/resource binding, texture upload, GPU-driven rendering, or renderer integration with Level 5 ModelRendering/RuntimeRenderer. It also does not yet implement automated swapchain recreation after out-of-date/suboptimal results or Vulkan device-loss recovery; the caller must treat a failed PresentClear as a request to stop presenting and reinitialize with the current surface. A clear-color smoke test is not evidence of a playable 3D game.

Vulkan is selected only when a present-capable queue, swapchain extension, surface format and transfer-destination usage are available. GLES is a capability-checked fallback, not a claim that every GLES device supports the same shader/resource feature set. Shader variant validation remains the responsibility of ShaderPipeline/Android.

## Verification required before production

- Compile this subproject with each locked ABI using the exact pinned NDK.
- Run validation-layer checks where supported.
- Exercise create/present/resize/surface-loss/recreate/device-loss on physical Vulkan devices and GLES-only devices.
- Verify 16 KB ELF LOAD alignment for this library and every transitive native dependency.
- Integrate the backend with Level 6's host coordinator and Level 5 scene renderer before setting playableRuntimeReady.
