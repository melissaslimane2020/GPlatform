# Android Game Runtime (Level 6)

AndroidGameRuntime is the Level 6 platform host boundary for running GPlatform games as native Android applications. It adapts Android Activity, native-window, input, storage, and application-service events to the platform-neutral runtime/session contracts.

## Ownership
- Level 6 owns game-session lifecycle, simulation, gameplay execution, and runtime orchestration.
- Level 5 owns Vulkan/OpenGL ES rendering and GPU resource lifetimes.
- Level 2 owns project assets, cooking, package identity, and storage/import/export contracts.
- Level 7 owns audio processing and audio-device backends.
- Level 10 owns editor/studio presentation and export workflow UI.

## Implemented in this stage
- `LifecycleState` is a platform-neutral lifecycle projection with distinct reversible `Stop` and terminal `Destroy` transitions.
- `AndroidHostCoordinator` composes Level 6 session, Level 5 renderer, and Level 7 audio ports without creating a second thread or frame loop. It gates frames on lifecycle/surface state, preserves session identity across pause/resume, and detaches the renderer before surface teardown.
- Presentation is permitted only while the Activity is started/resumed and a native surface is available.
- Gameplay input is gated on presentation eligibility and window focus.
- Native surface recreation increments a generation counter so renderer integrations can invalidate stale surface-bound resources.
- Unit tests cover pause/resume, stop/start reuse, duplicate surface notifications, surface recreation, focus gating, and terminal destruction.
- The Android application template now uses AndroidX `GameActivity` 4.4.2 and its Prefab static native library rather than NDK `NativeActivity` glue.

## Ownership boundaries
- Android callbacks and the GameActivity glue belong to the host adapter.
- Level 5 receives native-window/surface lifecycle notifications and owns swapchain/context creation, presentation, GPU synchronization, and device-resource recreation.
- The host must not create a second game loop or duplicate simulation state.
- Android callbacks must not perform blocking asset I/O or GPU work on the UI thread.
- Input is translated to semantic actions before gameplay consumes it.
- Unsupported services are reported as unavailable, not simulated.

## GameActivity host contract
The generated host uses the `android_native_app_glue` implementation packaged by the pinned GameActivity AAR. That glue owns the native event thread and event looper; the host does not start another polling thread. GameActivity's frame scheduler is the sole frame callback source. Level 6's `AndroidHostCoordinator` gates session start/pause/resume/stop, surface attachment, focus and frame advancement. The host drains GameActivity's `android_input_buffer` using `android_app_swap_input_buffers()`, dispatches key/motion payloads in event-time order, converts the GameActivity uptime-millisecond timestamps to monotonic nanoseconds for the runtime ABI, and always calls both `android_app_clear_motion_events()` and `android_app_clear_key_events()`. It does not use the legacy NDK event-object callback model, which is not the GameActivity input contract. Motion axes needed for touch/gamepad are explicitly enabled before consumption. Events are passed to the runtime ABI only while the Activity is resumed, the surface is available and the window is focused. Display metrics carry a 64-bit surface generation so stale asynchronous work can be rejected.

The game-specific Level 6 runtime artifact must be `libgplatform_runtime.so` and export `gplatform_android_runtime_get_api(1)` using `AndroidGameSessionApi.h`. The versioned function table creates the runtime from the borrowed GameActivity `android_app`, Android `AAssetManager`, and Level 2 asset-store/function table. The host validates that `gplatform/gplatform-runtime-manifest.json` exists and is non-empty before calling runtime create. The runtime receives the provider-relative manifest path `gplatform-runtime-manifest.json`; the Level 2 provider safely prefixes `gplatform/`. The asset store and API table remain valid until the runtime destroy callback. The create/start/pause/resume/stop/input/display callbacks must be bounded and non-blocking; long asset/scene loading belongs on a worker and is reflected through `is_ready`. It must copy/queue input data before returning and must not block the GameActivity callback thread. `is_ready` is the runtime's explicit startup-content readiness signal; Activity launch, process existence and a presented clear frame are not readiness.

## Android shader runtime asset path

Level 6 now provides a concrete runtime-side shader artifact path without claiming a complete game-session implementation. The versioned host contract explicitly carries the borrowed Level 2 asset store and `GpAndroidAssetApiV1` callback table; the motion event contract also includes `edge_flags` and the complete 48-axis pointer array consumed by the GameActivity bridge:

- `AndroidAssetApiAdapter::CreateAndroidAssetApiV1` exposes the real Level 2 `AndroidAssetProvider` C functions through the versioned Level 6 asset function table. `AndroidRuntimeShaderManifest` reads the generated `gplatform-runtime-manifest.json` through that provider. It bounds the document to 16 MiB, rejects duplicate JSON keys and duplicate shader IDs, and validates backend agreement, packaged `shaders/` paths, hashes, byte counts, Vulkan ABI/interface metadata, and the explicit GLES source-only contract.
- The JSON reader validates the runtime export/project/Android-host identity and asset-closure envelope, has bounded nesting, node and container counts, rejects duplicate keys, malformed escapes, unpaired Unicode surrogates, invalid numbers and trailing data, and does not add a third-party JSON dependency to the NDK target. `LoadFromHost` consumes the exact host struct passed by GameActivity, rather than requiring a separately assembled asset API.
- `LoadVulkanShaderModule` resolves an artifact by ID, checks the active Level 5 device/ABI profile, reads the packaged asset with exact-size and partial-read handling, and calls Level 5's SHA-256/SPIR-V/device-target-verified shader-module API.
- `LoadedAndroidShaderModule` owns the Level 5 token and releases it through RAII. A loaded module must be destroyed before its renderer/device.
- Level 6 contract tests cover manifest parsing, duplicate keys/IDs, unsafe paths, target mismatch, GLES fail-closed behavior, provider partial reads, module creation and destruction, and invalid provider ABI.

This is the manifest-to-Level-5-shader-module integration boundary. It does not create Vulkan graphics/compute pipelines, descriptor layouts, material bindings, or scene submissions. A concrete `libgplatform_runtime.so` must still own its session composition and invoke this loader as part of its material/shader resource lifecycle.

## Current limitations
The Level 6 host bridge now routes GameActivity lifecycle, surface, focus, input, display metrics and frame callbacks through the coordinator and versioned runtime ABI. The repository still does not contain a concrete game-specific `libgplatform_runtime.so` implementation that instantiates `GameSessionController`, loads the exported scene, or drives the Level 5 scene renderer. Level 5's current Android C ABI clears/presents a surface only, not a 3D scene. Text/IME composition, process-state persistence, real gameplay first-frame proof, audio-route changes and physical-device acceptance remain separate gates. A launchable shell or a cleared surface is not a playable game.

## Verification
Build the platform-neutral lifecycle contract with:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

The Android template additionally requires Android SDK/NDK, CMake, Gradle, and the pinned AndroidX GameActivity AAR. Device validation must cover cold start, pause/resume, background/foreground, surface destruction/recreation, focus transitions, and process termination on physical hardware.


## Android runtime build gate

The host ABI and GameActivity adapter are now defined, but a concrete Android `libgplatform_runtime.so` is deliberately not fabricated. The existing `GameSessionController` cannot yet be instantiated in the Android native build without porting its dependencies:

- `include/GPlatform/Input/InputSystem.hpp` includes Win32 headers and exposes `HWND`, `UINT`, `WPARAM` and `LPARAM`; it has no platform-neutral Android input submission API.
- `Levels/Level_1_Foundation/JobSystem/CMakeLists.txt` currently terminates configuration for every non-MSVC toolchain, even though the implementation uses standard C++ threading primitives.
- `Levels/Level_3_3D_World_and_Scenes/WorldPersistence/src/Scene/SceneSerializer.cpp` uses Win32 Unicode conversion and `MoveFileExW`, preventing Android compilation.
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/BuildSystem/CMake/GPlatformAndroidNative/CMakeLists.txt` explicitly does not build the Level 6 runtime target.

Consequently the current exporter validates and requires the runtime artifact supplied by the project, while the repository's native build orchestrator still does not produce it. The next implementation gate is to make InputSystem, JobSystem and SceneSerializer platform-neutral, provide the Android runtime composition around `GameSessionController`, resolve the entry-scene document from the export manifest, and build/test that shared library for every declared ABI. Until that is done, the host can initialize the Android boundary but cannot claim a ready GPlatform game session or a rendered 3D first frame. No placeholder runtime should report ready.


## Vulkan validation profile hand-off

The host coordinator now accepts an explicit `AndroidVulkanValidationProfile`
before a surface is attached. It forwards the profile to the renderer adapter
before calling `AttachWindow`, and rejects the surface transition if the
adapter cannot configure the selected profile. The concrete
`AndroidVulkanRendererHostAdapter` forwards configuration, attach/detach,
resize, clear/present, status and diagnostic retrieval to Level 5's
`gplatform_android_renderer_*` C ABI.

The mode bits are shared with Level 5 (Core=1, Best Practices=2,
Synchronization=4, GPU-Assisted=8). This keeps lifecycle ownership in Level 6
without moving Vulkan instance/device ownership out of Level 5. The coordinator
does not claim that a requested profile loaded: the Level 5 runtime status must
be queried after instance creation and included in the diagnostic session.
