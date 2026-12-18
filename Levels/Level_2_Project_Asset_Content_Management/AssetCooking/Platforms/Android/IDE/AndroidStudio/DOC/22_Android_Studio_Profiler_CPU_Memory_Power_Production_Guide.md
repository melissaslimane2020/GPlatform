# Android Studio Profiler: CPU, Memory, and Power Analysis for GPlatform

> **Document class:** Engineering architecture, implementation, operational workflow, and acceptance specification  
> **Target:** Android games exported by GPlatform and opened/built in Android Studio  
> **Primary tooling:** Android Studio Profilers, CPU Profiler, Memory Profiler, System Trace, Power Profiler  
> **Owning integration layer:** Level 2 - Android AssetCooking, export/build orchestration, diagnostics  
> **Runtime contributors:** Level 5 - Renderer, Level 6 - Game Runtime, Level 7 - Audio  
> **User-facing integration:** Level 10 - Android Export and Diagnostics UI

---

## 1. Mission and production outcome

This guide specifies how GPlatform should make Android Studio Profiler a repeatable, trustworthy performance-analysis workflow for exported Android games. The objective is not to embed Android Studio inside GPlatform or to claim that the Profiler is an engine subsystem. Android Studio remains an external development IDE and diagnostic application. GPlatform must generate a profileable Android application, preserve symbols and build identity, launch or attach to the correct process, help developers select meaningful scenarios, and collect results with enough metadata to reproduce and act on findings.

The integration must support three distinct kinds of evidence:

1. **CPU evidence:** thread scheduling, CPU time, call stacks, native and managed execution, frame production, blocking, and startup behavior.
2. **Memory evidence:** process resident memory, Java/Kotlin heap, native allocations, graphics-related allocations where observable, allocation churn, retained objects, and memory growth over time.
3. **Power/energy evidence:** system traces and device power-rail readings where supported, correlated with app actions and thread activity. These measurements are not automatically app-exclusive energy measurements.

A production-quality workflow must:
- Generate appropriate debug, profileable, and release variants without confusing their capabilities.
- Make native C++ symbols and build IDs available for useful call stacks.
- Preserve engine, asset, shader, device, driver, ABI, and build metadata.
- Support both low-overhead profileable sessions and deeper debuggable sessions.
- Define representative, repeatable gameplay scenarios.
- Separate measurement overhead from real game cost.
- Record device and profiler capabilities rather than fabricate missing metrics.
- Correlate CPU, memory, frame, GPU, and power timelines.
- Turn findings into owned engineering work and regression tests.
- Keep profiling permissions, symbols, logs, and sensitive data out of public release artifacts.

This guide describes the integration design. A document alone does not install Android Studio, configure an existing GPlatform exporter, or prove that a game has been profiled on a physical device.

## 2. Product boundaries and terminology

### 2.1 Android Studio Profiler is an external tool

Android Studio Profiler is part of the Android development toolchain. GPlatform should generate a standards-compliant Android project and useful run configurations, but should not reimplement Android Studio's CPU, memory, or power capture engines.

The Android Studio Profiler can inspect an app process on a connected device or emulator. The exact profiling tasks and data depend on:
- Android Studio version.
- Android platform/API level.
- Whether the app process is debuggable or profileable.
- Device hardware and vendor implementation.
- Android OS build and permissions.
- CPU architecture, symbols, and native runtime configuration.
- Selected recording mode and profiler instrumentation overhead.

### 2.2 Terms

- **Debuggable app:** an application build configured for debugging. It enables deeper inspection but can have higher overhead and different runtime behavior.
- **Profileable app:** a build configured to permit supported profiling with lower overhead than a fully debuggable process. It is the preferred basis for representative profile captures when supported by the requested profiler task.
- **CPU sampling:** periodically samples execution to estimate where CPU time is spent. It is generally lower overhead than instrumenting every method.
- **Method tracing/instrumentation:** records method entry/exit or detailed execution events. It can substantially change timings and should be used for short, focused investigations.
- **System Trace:** a time-correlated view of app and system activity, scheduling, threads, frame lifecycle, and supported power data.
- **RSS (Resident Set Size):** physical memory resident in the process, including anonymous allocations, file mappings, and shared memory contributions. It is not the same as the language heap.
- **Java/Kotlin heap:** managed objects tracked by the Android runtime and garbage collector.
- **Native heap:** allocations made through native allocators such as `malloc`/C++ `new`, plus allocator-specific behavior.
- **Power rails:** device subsystem power measurements exposed by supported hardware/OS interfaces, such as CPU, GPU, display, memory, WLAN, and others.
- **ODPM:** On-Device Power Rails Monitor, the Android power-rail data source used on supported devices.
- **Profile scenario:** a deterministic sequence of game actions, duration, initial state, and device conditions used to compare measurements.

### 2.3 What Profiler does not do

Android Studio Profiler is not:
- A substitute for GPU frame profiling with Android GPU Inspector.
- A Vulkan correctness checker; use Vulkan Validation Layers for API misuse.
- A complete per-process power meter on all Android devices.
- A guarantee that a profileable capture exactly reproduces production behavior.
- A game test harness or performance budget policy by itself.
- A replacement for engine telemetry, crash diagnostics, or physical-device qualification.

## 3. High-level integration architecture

```text
GPlatform Editor / Android Export UI (Level 10)
          |
          v
Profile Configuration + Scenario Definition
          |
          v
Level 2 Android Export / Build / Toolchain Orchestrator
  |       |             |             |
  |       |             |             +-- Symbols / Build ID registry
  |       |             +---------------- Device and ADB session
  |       +------------------------------ Gradle variants / manifest
  +-------------------------------------- Reports / artifact metadata
          |
          v
Generated Android Project
  |-- Debug variant
  |-- Profileable variant
  |-- Release variant
  |-- Native C++ symbols and mapping metadata
          |
          v
Android Game Process
  |-- Level 6 lifecycle and frame loop
  |-- Level 5 renderer and native worker threads
  |-- Level 7 audio and streaming workers
  |-- Level 2 asset loading / IO / decompression
          |
          v
Android Studio Profiler / System Trace / Power Profiler
          |
          v
Trace files + screenshots + device/build metadata
          |
          v
Level 2 report ingestion and correlation
          |
          v
Level 10 performance review and issue navigation
```

The Profiler captures the process and, for system traces and power rails, relevant device/system timelines. GPlatform's role is to make the capture reproducible and interpretable. It should not claim that every metric belongs exclusively to the game process.

## 4. Responsibility boundaries across GPlatform

| Component | Responsibility | Profiler relationship |
|---|---|---|
| Level 2 Android Exporter | Generate Android project, variants, manifest, native packaging | Supplies profileable/debuggable configuration and build metadata |
| Level 2 Toolchain Resolver | Resolve Android Studio/SDK/NDK/JDK/Gradle/AGP | Records versions needed to reproduce captures |
| Level 2 Build Orchestrator | Build selected variant and retain symbols | Produces APK/AAB, native symbols, mapping files, build ID |
| Level 2 ADB Orchestrator | Discover device, install, launch, collect logs | Selects exact process/device and preserves session state |
| Level 2 Diagnostic Collector | Store trace references and metadata | Creates normalized profiling session records |
| Level 5 Renderer | Render thread, worker threads, command submission, resource lifetime | Adds stable thread/object/frame markers and fixes CPU-side costs |
| Level 6 Runtime | Game loop, Activity/GameActivity lifecycle, input, frame pacing | Defines startup, pause/resume, surface and gameplay scenarios |
| Level 7 Audio | Mixer, streaming, decoding, audio callbacks | Exposes thread roles and underrun/latency context |
| AssetCooking | Compression, packaging, shader and asset preparation | Correlates runtime load/decompression spikes to cooked assets |
| Level 10 UI | Export, launch, report navigation | Presents accurate profile status, capabilities, and comparisons |

Do not put Profiler-specific dependencies into the game runtime unless a separate, justified telemetry feature requires them. Most Profiler integration belongs in generated build configuration, symbols, run configurations, device orchestration, and report metadata.

## 5. Build variants and profiling permissions

### 5.1 Define distinct variants

At minimum, the generated Android project should distinguish:

| Variant | Debuggable | Profileable | Intended use |
|---|---:|---:|---|
| Debug | Yes | As configured by platform/build policy | LLDB, deep inspection, development |
| Profile | No, unless a specific task requires it | Yes where supported | Lower-overhead CPU/memory/system profiling |
| Validation | Depends on diagnostic profile | Explicitly configured | Correctness diagnostics, not performance baselines |
| Release | No | Only if deliberately and safely configured for approved production profiling | Store/distribution |

Avoid a single ambiguous `debug` flag for all diagnostic needs. The generated build should express the intended mode and ensure the Android manifest and Gradle variant agree.

### 5.2 Profileable manifest

Android supports the `profileable` manifest element for allowing supported profiling of a non-debuggable app. A common shell-profiling configuration is:

```xml
<application ...>
    <profileable android:shell="true" />
</application>
```

Use the exact manifest semantics documented for the target SDK and Android platform. Generate this entry only in the intended profileable variant. Do not blindly add it to every build type or assume every Profiler task supports the same profileable capabilities.

The build verifier must inspect the **merged manifest** for each variant, not only the source manifest. Product flavors, library manifests, and Gradle manifest merging can change the final result.

### 5.3 Debuggable versus profileable capture

Android Studio exposes lower-overhead profiling for profileable applications and more complete data for debuggable applications. The exact task availability changes by Android Studio and platform version.

Policy:
- Use the profileable variant for representative CPU/memory/system captures when the selected task supports it.
- Use debuggable builds for deep inspection, native debugging, and tasks that require debugging privileges.
- Label every recording with its variant and capture mode.
- Never compare a fully instrumented trace directly with a low-overhead profile as though both were equivalent measurements.
- Do not treat profileable as a universal switch that unlocks every profiler feature.

### 5.4 Manifest and package acceptance checks

For each generated variant, validate:
- `android:debuggable` final merged value.
- Presence/value of `<profileable android:shell="true" />` where required.
- Package/application ID and process name.
- Min/target SDK and ABI splits.
- Native debug symbol retention and build ID.
- No accidental debug-only permissions or components in release.
- No profiling-only library or test harness in release unless explicitly approved.

## 6. Android Studio and device workflow

### 6.1 Prerequisites

- Android Studio version recorded by the Level 2 Toolchain Resolver.
- Android SDK Platform and Platform-Tools installed outside the Git repository.
- A supported Android device or emulator.
- USB debugging or an approved wireless debugging connection.
- Correct device authorization.
- Generated project imported and Gradle sync completed.
- The chosen app variant installed and launched successfully.
- Native symbols and managed mapping files retained for the build.
- A deterministic test scene and repeatable scenario.

Do not commit Android Studio binaries, SDK/NDK installations, emulator images, or local machine paths to the repository.

### 6.2 Standard capture workflow

1. Open the generated Android project in Android Studio.
2. Select the intended build variant (Debug or Profile).
3. Connect the target device and verify its identity in Device Manager/ADB.
4. Launch the app using the matching run configuration.
5. Open **View > Tool Windows > Profiler** (the menu labels can vary by Studio release).
6. Select the exact device and game process.
7. Choose a task: live telemetry, CPU recording, memory recording, or System Trace/Power analysis.
8. Start recording at startup when investigating launch, or attach to the running process for a gameplay scenario.
9. Execute the defined scenario without changing device conditions.
10. Stop the recording and wait for trace processing.
11. Save/export the trace and record the session metadata.
12. Repeat after a controlled change, using the same scenario and conditions.

### 6.3 ADB verification and support

Useful commands:

```bash
adb devices -l
adb shell getprop ro.build.version.sdk
adb shell getprop ro.product.cpu.abi
adb shell dumpsys package com.example.game
adb shell pidof com.example.game
adb logcat -v threadtime
```

Use the exact ADB serial for commands when multiple devices are attached:

```bash
adb -s <device-serial> shell pidof com.example.game
```

ADB can confirm device connectivity, package state, process identity, and logs. It does not itself reproduce Android Studio's Profiler UI or guarantee that a selected profiler task is supported.

## 7. CPU Profiler: analysis and engine integration

### 7.1 CPU questions to answer

CPU analysis should answer:
- Which threads consume CPU time during the scenario?
- Is the main/game thread CPU-bound or blocked?
- Is the render submission thread spending time building command buffers or waiting?
- Are asset decompression, shader preparation, or file IO causing spikes?
- Is the audio callback doing too much work?
- Is work serialized that should be parallel?
- Are tasks scheduled on the wrong cadence or repeated unnecessarily?
- Are frame-time spikes caused by CPU execution, scheduling delay, lock contention, or waits?

A high CPU percentage is not automatically a bug. A game may intentionally use CPU to meet frame deadlines. The key signals are frame-time budget, sustained utilization, thermal behavior, and responsiveness.

### 7.2 CPU recording modes

The CPU Profiler supports different recording tasks, including sample-based call stacks, Java/Kotlin method traces, native call stacks, and system traces depending on platform and Studio version.

| Mode | Strength | Cost / caution | Best use |
|---|---|---|---|
| Sample-based | Lower overhead view of hot functions/call stacks | Statistical; short functions may be missed | Find broad CPU hotspots |
| Java/Kotlin method tracing | Detailed managed call timing | Instrumentation can distort timings; keep focused/short | Investigate managed call sequences |
| Native call stack sampling | Native C/C++ visibility when symbols are available | Requires matching symbols and supported configuration | Renderer/runtime native hotspots |
| System Trace | Scheduling, thread states, cores, frame events | Large trace and system-wide complexity | Blocking, scheduling, frame pacing |
| Live telemetry | Quick overview of CPU/thread activity | Not a substitute for detailed recording | Initial exploration |

Avoid method instrumentation for long gameplay sessions. Android documentation recommends keeping instrumented method recordings very short (for example, five seconds or less) because instrumentation can materially change timing.

### 7.3 Thread naming and ownership

GPlatform should name native threads consistently at creation time and expose their purpose. Suggested names:

- `GPlatformMain`
- `GameLoop`
- `RenderSubmit`
- `RenderWorker-0`, `RenderWorker-1`
- `AssetIO`
- `AssetDecode`
- `ShaderCompile`
- `AudioMixer`
- `AudioStream`
- `PhysicsWorker-0`
- `NetworkIO`

Thread names must be short enough for Android/Linux limits and unique enough to distinguish workers. The exact implementation should use the platform's supported thread naming API (for example, pthread naming on native threads) and preserve a registry mapping thread ID to GPlatform subsystem.

Do not rename threads dynamically on every task. Keep stable worker identity and use trace markers for task-level activity.

### 7.4 Trace sections and frame markers

Add optional, low-overhead trace sections around meaningful work:
- Frame begin/end.
- Input sampling and dispatch.
- Simulation/update.
- Physics.
- Scene traversal/culling.
- Render graph compilation.
- Command buffer recording/submission.
- Asset read/decode/upload.
- Shader/pipeline creation.
- Audio mixing and streaming.
- Garbage collection or managed/native bridge work where relevant.

Use Android-supported tracing APIs where available (such as the NDK ATrace interface) behind a compile-time/runtime diagnostics abstraction. The renderer must not depend directly on Android Studio UI. The trace abstraction should compile to a no-op or low-cost implementation when tracing is disabled.

Avoid per-object or per-draw-call trace spam in normal profile builds. Use aggregation or sampling for high-frequency work.

### 7.5 CPU diagnosis workflow

1. Select a time window containing a reproducible frame-time spike.
2. Compare CPU usage with frame/display timelines.
3. Inspect the main/game thread and render thread.
4. Distinguish Running, Runnable, Sleeping, and I/O wait states.
5. Inspect call stacks for hot native/managed functions.
6. Correlate spikes with asset streaming, shader creation, GC, audio, or lifecycle events.
7. Check CPU core/frequency scheduling and thermal conditions.
8. Form a hypothesis and change one subsystem at a time.
9. Re-run the same scenario and compare p50/p95/p99 frame time and CPU cost.

A thread in a runnable state may be waiting for CPU scheduling rather than actively executing. A sleeping thread may be correctly waiting for a fence, event, or job. Interpret thread states in context rather than labeling every idle thread as a bottleneck.

## 8. Memory Profiler: RAM, allocations, and leaks

### 8.1 Memory categories

Mobile games allocate memory across multiple domains:

- Java/Kotlin managed heap.
- Native C/C++ heap.
- Thread stacks.
- Memory-mapped files and asset bundles.
- Shared memory.
- Graphics driver allocations and GPU resources.
- Vulkan allocations, staging buffers, descriptor pools, and swapchain images.
- Audio buffers and decoded assets.
- Runtime/ART and system-accounted memory.

Android Studio's Memory Profiler and process memory views expose different subsets. Do not assume a single graph is the complete memory footprint of the game.

### 8.2 Core metrics and interpretation

| Metric | Meaning | Common pitfall |
|---|---|---|
| Java/Kotlin heap | Managed object memory | Does not include all native or GPU allocations |
| Native allocations | Native heap allocation activity | Does not necessarily include opaque driver/GPU memory |
| RSS | Resident physical memory for process | Includes shared/file mappings and is not equal to private heap |
| PSS | Proportional share of shared pages, where available in system tools | Not always displayed as the same Profiler series |
| Allocation rate | How frequently memory is allocated | High churn can cause CPU/GC pressure even if live heap is stable |
| Retained objects | Objects still reachable | A leak requires an unintended retention path, not just a large object |
| Heap dump | Snapshot of managed object graph | Does not automatically explain native/GPU allocations |

### 8.3 Native memory instrumentation

For C++ engine code:
- Prefer explicit ownership and RAII for CPU allocations.
- Add optional allocation tags/categories for engine subsystems.
- Track allocation count, live bytes, peak bytes, and high-water marks.
- Distinguish persistent pools from transient per-frame allocations.
- Record asset IDs and resource classes, not sensitive content.
- Provide a way to correlate a memory spike with a scene, asset load, or renderer resource generation.
- Ensure allocator telemetry can be disabled or sampled to limit overhead.

Android Studio native allocation recording support varies with Android version, profiler mode, and device. If native allocation call stacks are unavailable, use supported native heap profiling tools and GPlatform allocator instrumentation. Do not claim that the Profiler has captured all C++ allocations unless the selected task explicitly supports them.

### 8.4 Vulkan and GPU memory

The renderer should expose its own accounting for Vulkan allocations because GPU driver memory may not be fully visible as ordinary process heap allocations.

Track at least:
- Allocation count and bytes by Vulkan memory heap/type.
- Dedicated allocations versus suballocated blocks.
- Buffer/image resource bytes by category.
- Staging/upload/readback pool occupancy.
- Swapchain image count and estimated allocation size.
- Deferred destruction queue bytes.
- Peak and current bytes per resource class.
- Allocation failures and budget/heap pressure signals where supported by the Vulkan implementation.

Avoid double counting suballocations and their parent memory blocks. Label the accounting as engine-reported or driver-reported and document the source. Android Studio Profiler is complementary; it is not a replacement for renderer GPU-memory accounting.

### 8.5 Heap dump and leak investigation

For a suspected managed leak:
1. Reproduce the scenario.
2. Capture a baseline heap dump.
3. Navigate away or destroy the relevant Activity/scene.
4. Allow expected cleanup/GC to occur.
5. Capture a second heap dump.
6. Compare retained instances and reference paths.
7. Identify the owner retaining the object.
8. Fix the lifecycle/ownership issue and repeat.

For native leaks:
- Use allocator-level live allocation snapshots or supported native heap profiling.
- Record allocation stack traces where overhead is acceptable.
- Compare baseline and post-scenario live bytes.
- Inspect ownership, global caches, callbacks, worker queues, and shutdown order.
- Test repeated scene load/unload and Activity pause/resume.

Do not force garbage collection as a production fix. GC is a diagnostic aid; it does not release native allocations, Vulkan objects, or resources still referenced by the application.

### 8.6 Memory budgets and pressure policy

GPlatform should define device-class-aware memory budgets instead of one universal RAM threshold. Budgets should account for:
- OS/device class and available memory.
- Texture and mesh residency.
- Streaming working set.
- Shader/pipeline caches.
- Render targets and resolution scale.
- Audio decoded/streaming buffers.
- Managed/native runtime overhead.
- Driver allocations and swapchain configuration.

Use Android memory pressure callbacks and lifecycle signals where appropriate to reduce caches or release reconstructible resources. Do not wait for an out-of-memory kill as the primary memory-management strategy.

## 9. Power Profiler and energy interpretation

### 9.1 What is measured

Android Studio Power Profiler visualizes power information exposed by supported devices and system tracing. On supported hardware, ODPM can provide subsystem power rails such as CPU clusters, GPU, display, memory, WLAN, cellular, camera, GPS, sensors, or storage. Available rails vary by device.

ODPM support is not universal. Android documentation describes ODPM availability on Android 10/API 29 and later and Pixel 6 and later devices; individual rail availability varies. Devices without ODPM may expose battery gauge/coulomb-counter information such as capacity, charge, and current, but this is not equivalent to detailed per-rail telemetry.

**Critical measurement boundary:** ODPM readings are device-level, not inherently attributable only to the foreground game process. Other apps, radios, display brightness, thermal state, background services, and system activity can contribute noise. Correlate power rails with app foreground/background state and trace events; do not label the raw device rail as “GPlatform app power” without a validated attribution method.

### 9.2 Power versus energy

- Power is a rate of energy use, commonly represented in watts or milliwatts.
- Energy is power integrated over time, commonly joules or watt-hours.
- Battery percentage is a coarse state indicator and should not be used as a short-duration per-feature energy measurement.
- Current/charge readings may help describe a device-level trend but need calibration and controlled conditions.

The reporting model must store metric name, unit, source, sampling interval, device, support status, and attribution scope. Never merge a device-level rail reading with app CPU usage into a false per-app energy figure.

### 9.3 Power investigation procedure

1. Use a physical device with supported power data; record the device model, OS build, and rail availability.
2. Stabilize battery state, temperature, screen brightness, network state, and background workload.
3. Start a System Trace/Power Profiler capture.
4. Execute one controlled scenario (for example, idle menu, gameplay, asset streaming, loading, or backgrounded state).
5. Mark scenario boundaries using trace events where possible.
6. Inspect CPU/GPU/display/memory/network rails that are actually available.
7. Correlate power changes with thread activity, frame rate, wakeups, network transfers, and lifecycle events.
8. Repeat the scenario to estimate variance.
9. Compare A/B implementations under the same conditions.
10. Report the device-level scope and limitations explicitly.

### 9.4 Typical game power hypotheses

| Observation | Possible cause to investigate | Related subsystem |
|---|---|---|
| High CPU rail during idle menu | Busy loop, excessive polling, animation/update cadence | Level 6 / Level 5 |
| CPU rail spikes during scene load | Decompression, shader compilation, object creation | Level 2 / Level 5 |
| GPU rail elevated during static scene | Unnecessary redraw, expensive effects, high resolution | Level 5 |
| Display rail dominates | Brightness, refresh rate, screen-on time | Android device/display policy |
| WLAN rail spikes | Asset/network request pattern, telemetry bursts | Level 2/network subsystem |
| Memory rail rises during streaming | Memory bandwidth pressure, large copies, asset residency | Level 2 / Level 5 |
| Power rises after backgrounding | Work continues after pause, wake locks, audio/background policy | Level 6 / Level 7 |

These are investigation hypotheses, not proof of causality. Confirm with traces and controlled experiments.

## 10. System Trace as the correlation layer

System Trace is especially valuable because it places CPU scheduling, thread activity, frame/display events, and supported power information on a shared timeline.

Use it to answer:
- Did a frame miss its deadline because the main thread was executing, runnable but unscheduled, or blocked?
- Did asset IO overlap with the frame spike?
- Did the render thread wait on a worker or GPU synchronization?
- Did a wakeup, job, alarm, or network event correlate with a power spike?
- Did pause/resume cause a burst of work or a leaked background thread?
- Did CPU frequency/core migration or thermal throttling coincide with reduced frame rate?

For game analysis, capture the entire sequence from a stable baseline through the event and recovery. Very short traces may omit the cause; excessively long traces can become difficult to inspect and expensive to store.

## 11. GPlatform instrumentation and telemetry contract

### 11.1 Lightweight trace abstraction

The engine should expose a platform-neutral diagnostics interface:

```cpp
class IPerformanceTrace {
public:
    virtual void beginSection(const char* name) noexcept = 0;
    virtual void endSection() noexcept = 0;
    virtual void counter(const char* name, int64_t value) noexcept = 0;
    virtual void frame(uint64_t frameIndex) noexcept = 0;
    virtual ~IPerformanceTrace() = default;
};
```

This is a proposed interface, not a claim that it already exists in GPlatform. Android implementation can use supported platform trace APIs; other platforms can map to their native profiler APIs or a no-op backend.

Requirements:
- No allocations in high-frequency trace calls.
- No blocking locks on render/audio critical threads.
- Stable event names and bounded cardinality.
- Runtime toggle or build-time disable.
- No user content, tokens, or private paths in trace labels.
- Graceful fallback on unsupported API levels.
- Clear ownership and thread-safe enable/disable semantics.

### 11.2 Engine counters

Expose low-cost counters for:
- Frame time and update time.
- Render submission time.
- Worker queue depth and job latency.
- Asset IO/decode/upload bytes and duration.
- Shader/pipeline compilation count and duration.
- CPU allocator live/peak bytes.
- Vulkan heap allocation and resource-category bytes.
- Audio buffer underruns and stream queue depth.
- Active scene/object counts.
- Streaming cache residency and eviction count.

Counters should be sampled or emitted at a controlled cadence. Do not emit one event per object per frame in production profile builds.

### 11.3 Session metadata schema

A normalized session record can look like:

```json
{
  "schemaVersion": 1,
  "tool": "Android Studio Profiler",
  "toolVersion": "<verified-version>",
  "captureType": "system-trace",
  "captureMode": "profileable",
  "startedAt": "<timestamp>",
  "durationMs": 60000,
  "device": {
    "manufacturer": "<manufacturer>",
    "model": "<model>",
    "androidApi": 35,
    "buildFingerprint": "<approved-redacted-value>",
    "abi": "arm64-v8a",
    "gpu": "<gpu-and-driver>"
  },
  "application": {
    "applicationId": "com.example.game",
    "variant": "profile",
    "versionCode": 42,
    "engineCommit": "<commit>",
    "buildId": "<build-id>"
  },
  "scenario": {
    "id": "open-world-traversal",
    "revision": 3,
    "scene": "ForestMap",
    "steps": ["launch", "load-scene", "traverse-route"]
  },
  "capabilities": {
    "cpuCallStacks": true,
    "nativeSymbols": true,
    "memoryTask": true,
    "odpm": false,
    "powerRails": []
  },
  "artifacts": {
    "trace": "<artifact-reference>",
    "logcat": "<artifact-reference>",
    "symbols": "<symbol-set-reference>"
  }
}
```

Values are illustrative. The implementation must use the repository's canonical configuration/report format if one already exists. Avoid collecting a full build fingerprint or device identifiers when a less identifying device/build descriptor is sufficient.

### 11.4 Result statuses

Use explicit states:
- `captured`: requested trace was saved and metadata is complete.
- `partial`: some requested data/artifacts are missing.
- `unsupported`: device/OS/Profiler does not support the requested task.
- `not_profileable`: app configuration does not permit the requested low-overhead capture.
- `process_not_found`: selected process could not be attached.
- `symbols_missing`: trace exists but native/managed symbolication is incomplete.
- `device_disconnected`: capture was interrupted.
- `failed`: capture or export failed.
- `not_run`: no capture was requested.

A session must never be marked successful merely because Android Studio opened or the app launched.

## 12. Native symbols and source-level diagnosis

### 12.1 Native symbol retention

For useful C++ profiling:
- Build native code with the intended debug information in the profile/debug symbol configuration.
- Preserve unstripped ELF files and symbol files outside the shipping APK where possible.
- Record ELF build IDs and ABI.
- Keep symbols associated with the exact native libraries in the installed APK.
- Retain symbol artifacts by engine commit and build ID.
- Avoid using symbols from a different build, even if function names appear similar.

### 12.2 Stripping policy

The shipping binary may be stripped while separate symbols are retained in a controlled artifact store. The profile variant should be configured so that Android Studio can resolve native call stacks for the chosen recording task. Verify the final APK and symbol package rather than assuming a Gradle flag has the intended effect.

### 12.3 Managed symbols

When Kotlin/Java code is present:
- Preserve R8/ProGuard mapping files for minified builds.
- Associate mapping files with the exact application version/build.
- Keep source maps and mapping artifacts access-controlled.
- Do not publish mapping files with public app packages.

For a mostly native game, managed call stacks may still include GameActivity, Android framework, JNI bridge, and platform integration paths.

## 13. Gradle, AGP, CMake, and NDK integration

### 13.1 Gradle/AGP

The generated Gradle project should define variant-aware profiling policy. Avoid hard-coding a version-specific DSL snippet into a document as though it works with every AGP release. Level 2 must generate configuration matching the project's pinned AGP version.

Responsibilities:
- Define Debug/Profile/Validation/Release variants or equivalent product flavors.
- Merge the correct manifest per variant.
- Set debuggable/profileable policy.
- Retain native symbols and managed mapping files.
- Preserve build IDs and variant metadata.
- Ensure release artifacts exclude test-only profiling helpers.
- Expose deterministic Gradle tasks for building the profileable variant.
- Record the Gradle/AGP/JDK/NDK/CMake versions in the profile session.

### 13.2 CMake/NDK

CMake should:
- Build the engine with correct ABI and Android API.
- Provide symbol-rich profile outputs.
- Avoid enabling expensive instrumentation globally.
- Include optional Android trace integration behind a narrow platform abstraction.
- Keep allocator telemetry opt-in and bounded.
- Ensure native thread names are stable.
- Export symbols as separate build artifacts where appropriate.

### 13.3 Build metadata

Each generated package should carry or produce a metadata record containing:
- GPlatform commit.
- Android project generator version.
- Application version and variant.
- ABI and Android API.
- NDK/CMake/compiler versions.
- Gradle/AGP/JDK versions.
- Renderer backend and enabled graphics features.
- Asset cooking manifest/hash.
- Shader compiler and shader artifact hashes.
- Native library build IDs.
- Managed mapping file references.

This makes a profiler trace actionable months later.

## 14. ADB orchestration and automation boundaries

Level 2 can automate preparation and artifact collection around Android Studio, but must not pretend that a command-line operation has generated an Android Studio Profiler recording unless a supported profiling API/tool actually performed that capture.

Automatable tasks include:
- Discover and select a device.
- Verify ADB authorization and online state.
- Install the selected APK.
- Launch or stop the app.
- Capture package/process/logcat metadata.
- Collect engine-generated telemetry.
- Store the exact build/symbol references.
- Prepare a scenario and device state checklist.
- Import a user-selected trace into the report system if the format is supported.

Human/IDE steps may still be required to start specific Profiler tasks, inspect call stacks, or export traces. Make this boundary visible in Level 10.

For automated benchmark suites, use a separately designed supported measurement harness and platform APIs. Do not scrape Android Studio UI or depend on private IDE internals as the production automation contract.

## 15. Level 10 user experience

The Android Export/Diagnostics UI should provide a **Performance Profiling** workspace with:

### 15.1 Configuration
- Target Android device and ABI.
- Build variant: Debug or Profile.
- Startup capture versus attach-to-running-process.
- Scenario selection and revision.
- CPU, memory, System Trace, and power-analysis intent.
- Expected profiler capability and known limitations.
- Symbol availability state.

### 15.2 Session state
- Device connected/authorized.
- APK installed and process running.
- Selected application ID and PID.
- Build ID and variant.
- Android Studio/Profiler version if known.
- Requested task and capture status.
- ODPM/Power Rails availability.
- Native symbolication status.
- Artifact collection and cleanup status.

### 15.3 Results
- CPU hotspots and thread summary references.
- Frame-time and scheduling trace references.
- Memory snapshots and trend summaries.
- Power rail data with device-level attribution warning.
- Comparison to baseline scenario.
- Missing/unsupported data clearly marked.
- Links to relevant source/build/asset/shader metadata.
- Exportable report with privacy controls.

Do not recreate the full Android Studio timeline unless GPlatform has a well-defined supported trace parser and visualization requirement. Prefer linking to the original trace in Android Studio and presenting a concise summary in GPlatform.

## 16. Performance test design and budgets

### 16.1 Scenario definition

Each benchmark scenario should specify:
- Scenario ID and revision.
- Scene/map and asset set.
- Initial state and warm/cold cache condition.
- Exact user/action sequence.
- Duration and warm-up period.
- Target frame rate and display refresh rate.
- Device model, OS, GPU, driver, and ABI.
- Brightness, network, battery/charging, and thermal conditions.
- Build variant and profiler capture mode.
- Exclusion criteria (for example, background update or thermal throttling).

### 16.2 Metrics

Prefer distributions over a single average:
- Frame time p50/p90/p95/p99.
- CPU time by thread and scenario phase.
- Main/render thread runnable and blocked time.
- Peak and steady-state RSS.
- Managed/native live bytes and allocation rate where supported.
- GC count/duration.
- Vulkan engine-accounted memory.
- Asset load/decode/upload duration.
- Audio underruns.
- Power rail trends and sampling scope.
- Thermal state and device frequency context where available.

### 16.3 Baseline comparison

A valid A/B comparison requires:
- Same physical device and OS/driver where possible.
- Same app variant and profiling mode.
- Same scenario revision and initial conditions.
- Similar thermal/battery/network state.
- Same trace configuration.
- Multiple repetitions and variance reporting.
- No unrelated background workload.

Do not set universal thresholds without device-class targets. A low-end device and a flagship device have different CPU/GPU and memory budgets. Define performance tiers and regression thresholds based on supported hardware.

### 16.4 Overhead controls

- Use profileable captures for representative measurements where supported.
- Use sampling before detailed instrumentation.
- Keep instrumented method traces short.
- Avoid excessive engine trace markers.
- Disable validation layers for performance baselines.
- Do not run GPU-AV or heavy debug logging during representative performance captures.
- Compare profiler-on and profiler-off behavior when instrumentation cost is material.
- Record whether the app was debuggable or profileable.

## 17. Cross-system interactions and engineering consequences

### 17.1 Level 2 AssetCooking

Asset loading can cause CPU, RAM, and power spikes through decompression, conversion, file IO, and upload preparation. Correlate profile events with:
- Asset bundle and cooked asset IDs.
- Compression format and decode path.
- Streaming chunk size and request batching.
- Temporary staging buffers.
- Shader/pipeline cache misses.
- Asset residency and eviction.

Profiler findings may lead to changes in cooking format or streaming policy, but runtime GPU synchronization and resource lifetime remain Level 5 responsibilities.

### 17.2 Level 5 Rendering and 3D Engine

CPU profiling can reveal scene traversal, culling, render graph compilation, command recording, driver calls, and excessive synchronization. Memory profiling can reveal descriptor/resource churn and CPU-side staging pressure. System Trace can reveal render-thread scheduling and frame deadlines.

Power correlation may identify GPU/display/CPU trends, but Android Studio Profiler does not replace AGI for GPU bottleneck analysis. Use AGI for GPU workload and frame timing; use Vulkan Validation Layers for correctness errors.

### 17.3 Level 6 Runtime and lifecycle

Profile:
- Cold start and warm start.
- GameActivity creation and surface availability.
- First frame and shader/pipeline warm-up.
- Pause/resume.
- Background/foreground.
- Rotation/resize and surface recreation.
- Scene transition and shutdown.

Check that backgrounded games stop or reduce unnecessary simulation/rendering, release or downscale appropriate resources, and obey audio/background policy.

### 17.4 Level 7 Audio

Audio threads should have stable names and bounded real-time work. The audio callback must not block on asset IO, allocate unpredictably, or wait for renderer locks. CPU traces can reveal callback overruns; memory profiles can reveal decoded sample growth; power traces can show whether streaming/network activity correlates with power changes.

### 17.5 Android GPU Inspector and Vulkan Validation Layers

Use the tools for different questions:
- Android Studio Profiler: CPU threads, RAM/process memory, system scheduling, and supported power rails.
- Android GPU Inspector: GPU frame timing, GPU counters, and graphics bottlenecks.
- Vulkan Validation Layers: Vulkan API correctness, object lifetime, synchronization, and selected resource errors.
- LLDB: native call stacks and state at a failing code path.
- ADB/Logcat: deployment, process, runtime, and system diagnostics.

A robust investigation often uses Profiler to locate the time window, AGI to inspect GPU work, validation layers to resolve API misuse, and LLDB to inspect the engine call site.

## 18. Reliability, security, and privacy

Profiling artifacts can contain source paths, function names, object names, package identifiers, device metadata, memory contents, and behavioral traces.

Controls:
- Keep symbols and mapping files in access-controlled storage.
- Do not upload heap dumps automatically; they may contain sensitive application data.
- Require explicit user consent before exporting traces outside the workstation.
- Redact absolute paths, user identifiers, tokens, and private asset names.
- Define retention and deletion policies for trace and heap artifacts.
- Do not include debug-only profiling libraries or test endpoints in public release packages.
- Do not enable shell profiling metadata in production by default without a reviewed policy.
- Limit trace sizes and apply disk quotas.
- Handle device disconnect and partial recordings without corrupting prior reports.
- Treat imported trace files as untrusted input; validate file type and size before processing.

## 19. Failure modes and recovery

| Symptom | Likely cause | Response |
|---|---|---|
| Process absent in Profiler | App not running, wrong package/process, device unauthorized | Verify ADB serial, package, PID, and process state |
| Profile task unavailable | App not debuggable/profileable for that task or platform unsupported | Report required app mode and use a supported variant |
| Native frames show unknown symbols | Missing/mismatched symbols or stripped library | Resolve by ABI and ELF build ID |
| CPU trace timing looks unexpectedly high | Instrumentation overhead or debug build | Repeat with profileable sampling mode |
| Memory graph differs from engine totals | Different accounting domains, shared mappings, driver memory | Report metric source and avoid direct equality |
| Heap dump misses native leak | Managed heap dump cannot show all native allocations | Use native allocator instrumentation/profiling |
| Power rails absent | Device/OS does not expose ODPM rails | Mark unsupported; do not estimate fake per-rail values |
| Power spike not app-attributable | Device-level rail includes other processes | Repeat controlled scenario and correlate system trace |
| Trace cannot be opened | Incomplete export, incompatible format, storage issue | Preserve original, record tool version, re-export |
| App crashes only while profiling | Instrumentation overhead, timing sensitivity, profiler/driver interaction | Reproduce with lower-overhead capture and collect tombstone/logcat |
| Device overheats during run | Long capture, high workload, charging or environment | Cool device and repeat with controlled conditions |
| Profile comparison is unstable | Different device state/scenario/build mode | Reject comparison and rerun controlled benchmark |

## 20. Verification and test matrix

### 20.1 Generator/build tests

- Profile variant generated with intended merged manifest.
- Debug variant has expected debugging configuration.
- Release variant has no accidental debug-only profile configuration.
- Native symbols are retained and associated with build IDs.
- R8/ProGuard mapping is retained for minified managed code.
- ABI splits and package IDs match metadata.
- Gradle build is deterministic for the locked toolchain.
- Release package excludes profiling test harnesses and debug-only components.

### 20.2 Runtime/device tests

- Device discovery and exact serial selection.
- Process attach and startup capture.
- Cold and warm launch.
- Stable thread names visible in traces.
- Trace markers align with known scenario phases.
- Native call stacks resolve with matching symbols.
- Memory snapshots can be correlated to scene/asset operations.
- Pause/resume and surface recreation are captured.
- Unsupported ODPM/rails are reported correctly.
- Device disconnect creates an incomplete status rather than a false pass.

### 20.3 Performance and privacy tests

- Profiling overhead measured for each supported capture mode.
- Profileable and debuggable results clearly distinguished.
- Instrumented method capture duration is bounded.
- Trace buffers and artifact storage are bounded.
- Heap dumps are never exported without explicit consent.
- Redaction rules cover device/app/user-sensitive data.
- Release artifact audit checks merged manifest and package contents.

### 20.4 Physical device coverage

Use multiple physical Android devices across supported GPU vendors and performance tiers. Record:
- Manufacturer/model.
- Android API/build.
- ABI.
- CPU/GPU model and driver.
- Display refresh rate.
- Memory class.
- Available profiler tasks.
- Power rails available.
- Thermal behavior.

Emulators are useful for smoke tests but are not substitutes for physical-device CPU scheduling, GPU driver, memory pressure, and power qualification.

## 21. Implementation roadmap

### Phase A: repository and architecture discovery
- Inspect the current Android Exporter, Gradle generator, manifest templates, Toolchain Resolver, ADB orchestrator, Level 5 thread model, Level 6 lifecycle, Level 7 audio, and Level 10 diagnostics.
- Reuse existing build/report/configuration abstractions.
- Identify whether a profile variant or performance trace abstraction already exists.
- Document current supported Android APIs, ABIs, and build tool versions.

### Phase B: build and symbol pipeline
- Implement explicit Debug/Profile/Release variant policy.
- Generate the correct profileable manifest for the Profile variant.
- Preserve native symbols and managed mappings.
- Emit build IDs and toolchain metadata.
- Add merged-manifest and release-package tests.

### Phase C: engine instrumentation
- Add stable thread names.
- Add platform-neutral trace abstraction.
- Add frame, asset, renderer, and audio trace markers.
- Add bounded memory counters and Vulkan resource accounting.
- Measure overhead and disable instrumentation cleanly.

### Phase D: device and Profiler workflow
- Improve ADB device/process discovery and package installation.
- Generate Android Studio run configurations and scenario guidance.
- Add capability detection for profileable tasks and power rails.
- Define manual versus automatable capture boundaries.
- Add trace import and metadata association.

### Phase E: reports and quality gates
- Implement session schema and artifact registry.
- Add symbolication completeness checks.
- Add privacy, retention, and export controls.
- Define performance tiers and scenario baselines.
- Add regression comparison and report navigation.

### Phase F: physical-device qualification
- Run representative scenarios across supported device tiers.
- Validate CPU, memory, and power interpretations.
- Measure profiler overhead.
- Confirm unsupported rails/tasks are represented honestly.
- Establish release and performance qualification criteria.

## 22. Definition of Done

The integration is not production-ready until the following evidence exists:

- [ ] Generated Profile variant has correct merged-manifest profileable configuration.
- [ ] Debug and Release variants have distinct, verified policies.
- [ ] Android Studio can attach to the generated app in the supported mode.
- [ ] CPU sampling and System Trace captures are repeatable on supported devices.
- [ ] Native call stacks resolve using matching symbols/build IDs.
- [ ] Managed mapping files are retained when applicable.
- [ ] Thread names identify GPlatform subsystems.
- [ ] Frame, asset, renderer, and audio trace markers are useful and bounded.
- [ ] Memory reports distinguish managed heap, native heap, RSS, and engine GPU accounting.
- [ ] Heap dump/native allocation workflows are documented and tested where supported.
- [ ] Power rail availability is detected per device and not assumed.
- [ ] Power reports identify device-level versus app-attributed data correctly.
- [ ] A/B scenarios control device and workload conditions.
- [ ] Profiler overhead is measured and capture mode is recorded.
- [ ] Level 10 shows truthful status and missing-data reasons.
- [ ] Trace and heap artifacts follow privacy and retention policies.
- [ ] Release package and merged manifest pass profiling-artifact audits.
- [ ] Physical-device qualification covers representative hardware and Android versions.
- [ ] Performance regression thresholds are based on supported device tiers.

A documentation checkbox is not implementation evidence. Each item requires a code change, build artifact, test result, or reproducible device capture.

## 23. Common mistakes

1. Treating Android Studio Profiler as an engine runtime library.
2. Using a debuggable build as the only performance baseline.
3. Comparing instrumented method traces with low-overhead profileable recordings.
4. Assuming profileable enables every profiler task.
5. Treating RSS as Java heap or native heap.
6. Assuming Android Studio sees all Vulkan/driver GPU memory.
7. Treating ODPM power rails as app-exclusive measurements.
8. Assuming every Android phone exposes the same power rails.
9. Naming all threads generically, making traces impossible to interpret.
10. Adding high-frequency trace markers that create the bottleneck being measured.
11. Discarding symbols or mapping files after packaging.
12. Comparing captures from different thermal/device conditions.
13. Running Vulkan validation or GPU-assisted validation during performance qualification.
14. Treating an emulator result as physical-device power evidence.
15. Uploading heap dumps without reviewing sensitive contents.
16. Marking a session passed when native symbols or requested metrics are missing.
17. Claiming that opening the Profiler proves the game is optimized.

## 24. Official references

Always re-check current Android Studio and Android platform documentation when implementing because profiler task availability and UI workflows evolve.

- Android Developers: [Profile your app performance](https://developer.android.com/studio/profile)
- Android Developers: [Inspect your app live](https://developer.android.com/studio/profile/inspect-app-live)
- Android Developers: [Record a system trace](https://developer.android.com/studio/profile/cpu-profiler)
- Android Developers: [Power Profiler](https://developer.android.com/studio/profile/power-profiler)
- Android Developers: [Inspect traces](https://developer.android.com/studio/profile/inspect-traces)
- Android Developers: [Record Java/Kotlin methods](https://developer.android.com/studio/profile/record-java-kotlin-methods)
- Android Developers: [Performance measurement examples](https://developer.android.com/topic/performance/performance-measurement-examples)

---

## Final architectural rule

Android Studio Profiler is an external measurement and investigation environment. GPlatform must supply a profileable generated app, accurate build identity, matching symbols, stable engine trace markers, deterministic scenarios, device orchestration, and honest reporting. Level 2 owns the build/device/report pipeline; Level 5, Level 6, and Level 7 expose meaningful runtime context and fix their respective bottlenecks; Level 10 presents the workflow without overstating what was measured. CPU, memory, and power evidence must retain its measurement scope and limitations. A profile is useful only when it can be reproduced, interpreted, and connected to a verified engineering change.

## Implemented GPlatform Android Studio Profiler workflow

The generated Android project now keeps the three build capabilities separate:

- **Debug**: debuggable and JNI-debuggable for LLDB and deep inspection; no shell-profileable manifest element.
- **Profile**: Release-like optimization and full native symbols, `android:debuggable=false`, and exactly one profile-source-set overlay containing `<profileable android:shell="true" />`. The Profile variant enables bounded host, renderer, Vulkan and sampled audio-DSP trace sections; the audio callback is named `GPlatform.Audio` and emits one trace section per 64 DSP callbacks. It is not the deep-debugger variant.
- **Release**: non-debuggable and without a profileable manifest element.

The APK verifier reads the packaged merged manifest with SDK-selected `aapt2 dump xmltree`; the ADB deployment gate and APA Profile verifier independently reject a Profile APK unless it is non-debuggable and shell-profileable. AAB builds are checked through their bundletool-generated universal APK as well.

### Session preparation and trace import

The Level 10 Android Performance window provides **Open in Android Studio**, **Prepare Profiler**, and **Import Profiler Trace** actions. The standalone session tool is:

```text
python gplatform_android_studio_profiler.py --project-dir <generated-project> prepare --build-report <verified-build-report.json> --serial <adb-serial> --package <application-id> --scenario-id <scenario-id> --output <workspace>/android-studio-profiler-session.json

python gplatform_android_studio_profiler.py --project-dir <generated-project> complete --session <workspace>/android-studio-profiler-session.json --trace <exported-perfetto-or-profiler-trace> --metrics <optional-metrics-export.json> --output <workspace>/android-studio-profiler-session.json
```

Preparation binds the session to the verified APK hash, build/export IDs, full source revision, selected device and scenario ID. The capture itself remains in Android Studio Profiler. Import records the trace and optional metrics hashes; it does not claim that importing a file is equivalent to analyzing it or passing a benchmark.

The versioned scenario catalog currently defines `cold-start`, `main-menu`, `steady-gameplay`, `asset-streaming` and `pause-resume`. Each definition records warm-up duration, capture duration, repeat count and operator-guided steps; unknown scenario IDs are rejected instead of silently producing an unrepeatable session.

### Capability and attribution rules

- CPU sampling is the default recommended capture mode; use short method traces only for a focused question and avoid treating tracing overhead as representative performance.
- Keep Java/Kotlin heap, native heap, RSS/PSS and GPU/Vulkan allocations as separate measurement scopes.
- PowerStats service response is recorded only as a probe. It does not prove ODPM rail availability. The default power-rail status remains `not-verified` until the Profiler UI confirms it.
- Any power-rail evidence is labelled device-level. The session format explicitly forbids an app-exclusive power claim.
- The session workflow does not upload traces, include heap dumps, or store sensitive device filesystem paths. Sharing an exported trace externally still requires explicit consent.

A prepared or trace-imported session is evidence provenance, not a benchmark pass. Analysis, repeatability checks and physical-device qualification remain separate gates.
