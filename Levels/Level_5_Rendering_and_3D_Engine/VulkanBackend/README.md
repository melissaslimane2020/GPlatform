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

This is a real native surface bring-up and clear/present backend, not yet the complete GPlatform 3D renderer. It does not implement scene/model submission, render passes, depth attachments, graphics/compute pipeline creation or pipeline layouts, descriptor/resource binding, texture upload, GPU-driven rendering, or renderer integration with Level 5 ModelRendering/RuntimeRenderer. The Android C ABI now supports SHA-256-verified VkShaderModule creation/destruction and GLES vertex/fragment compile-link, returning stable opaque 64-bit engine tokens rather than recyclable native handles. These are shader-module/program operations, not graphics-pipeline creation. A capability-aware Vulkan variant selector checks target/API, required capabilities, engine ABI version and reflected interface hash. GLES selection currently fails closed with InterfaceContractUnavailable until driver reflection is normalized against the Level 5 ABI. The shader manifest parser and pipeline/scene submission integration are still outstanding. It also does not yet implement automated swapchain recreation after out-of-date/suboptimal results or Vulkan device-loss recovery; the caller must treat a failed PresentClear as a request to stop presenting and reinitialize with the current surface. A clear-color smoke test is not evidence of a playable 3D game.

Vulkan is selected only when a present-capable queue, swapchain extension, surface format and transfer-destination usage are available. GLES is a capability-checked fallback, not a claim that every GLES device supports the same shader/resource feature set. Shader variant validation remains the responsibility of ShaderPipeline/Android.

## Verification required before production

- Compile this subproject with each locked ABI using the exact pinned NDK.
- Run validation-layer checks where supported.
- Exercise create/present/resize/surface-loss/recreate/device-loss on physical Vulkan devices and GLES-only devices.
- Verify 16 KB ELF LOAD alignment for this library and every transitive native dependency.
- Integrate the backend with Level 6's host coordinator and Level 5 scene renderer before setting playableRuntimeReady.


## Vulkan Validation Layers integration

The backend now exposes a versioned additive C ABI for configuring the
Khronos validation profile before window attachment, querying layer/debug-utils
state and diagnostic counters, and draining copied callback messages. Runtime
validation is disabled by default. Layer enumeration is performed before
`vkCreateInstance`; a required-but-missing layer fails initialization, while
an optional missing layer is reported as unavailable. Best-practices,
synchronization, and GPU-assisted features are chained through
`VkValidationFeaturesEXT` only when the selected layer exposes the required
extension. The debug messenger is torn down before the instance.

The callback uses a bounded, non-blocking queue and reports dropped messages.
The C ABI reports requested mode separately from actual layer enumeration and
instance activation. GPU-Assisted is reported as configured, not as universal
proof of hardware/driver instrumentation support. GLES fallback never reports
Vulkan validation as active.

Level 2 owns the reviewed Khronos archive lock, archive/license/per-ABI ELF
verification, exact-serial app-private layer provisioning, device-setting
snapshot and restoration, and Release APK/AAB exclusion. See
`../../../Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/ANDROID_VULKAN_VALIDATION.md`
for the operational workflow (resolve the relative path from the repository
root when navigating).

The C++ contract test covers profile validation, default-disabled state, C ABI
configuration/status, and empty diagnostic retrieval. It does not exercise a
physical GPU, actual loader injection, synchronization hazards, or GPU-Assisted
instrumentation. Those remain device qualification gates.
