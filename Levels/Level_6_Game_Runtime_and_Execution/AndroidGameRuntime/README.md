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

## Current limitations
The GameActivity template currently proves the native Activity/glue entry and event-loop wiring only. It does not yet compose a GPlatform game session, Vulkan/OpenGL ES renderer, Android audio backend, or exported project asset provider. It intentionally blocks on native events instead of running an empty 60 Hz loop. A launchable shell is not a playable game.

## Verification
Build the platform-neutral lifecycle contract with:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

The Android template additionally requires Android SDK/NDK, CMake, Gradle, and the pinned AndroidX GameActivity AAR. Device validation must cover cold start, pause/resume, background/foreground, surface destruction/recreation, focus transitions, and process termination on physical hardware.
