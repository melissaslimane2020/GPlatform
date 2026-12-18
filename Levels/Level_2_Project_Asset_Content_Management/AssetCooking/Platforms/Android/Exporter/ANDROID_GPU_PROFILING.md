# Android GPU profiling workflow (AGI)

This is a host-side development workflow. Android GPU Inspector is not a game
runtime dependency and must never be packaged in APK/AAB artifacts.

## Independent Android Performance Analyzer (APA) provider

Android Performance Analyzer is the independent system-analysis provider for
CPU scheduling, GPU counters where exposed by the device, memory, power, frame
timing and SurfaceFlinger correlation. It is a separate desktop application,
not an AGI alias and not a GPlatform runtime dependency. The provider adapter
does not pass undocumented command-line switches; it launches the explicitly
selected APA executable through its documented GUI.

APA System Profiler requires Android 12 / API 31 or newer for this workflow.
The selected serial is mandatory; unauthorized/offline devices are rejected.
The adapter verifies the Profile APK build report, the deployment report's
first-frame/runtime-ready evidence, exact device identity and APA executable
SHA-256 before creating a session. It captures bounded before/after snapshots
for thermal service, battery, process memory, frame stats and CPU inventory
without changing device settings.

The standalone APA UI owns recording configuration and device/driver
validation. Create a session, launch APA, configure a System Profiler capture
for the selected device/package, capture the same named workload and export a
Perfetto trace into the session directory. Then complete the session with the
trace and a normalized metrics JSON conforming to
schema/gplatform-android-apa-metrics.v1.schema.json.

Example (run from the Android Exporter/python directory):

\`\`\`powershell
python gplatform_android_apa_provider.py --project-dir <generated-android-project> doctor --serial <adb-serial> --package <application-id> --apa <path-to-Android-Performance-Analyzer.exe>
python gplatform_android_apa_provider.py --project-dir <generated-android-project> begin --serial <adb-serial> --package <application-id> --apa <path-to-Android-Performance-Analyzer.exe> --build-report <verified-profile-build-report.json> --deployment-report <runtime-ready-deployment-report.json> --output <profiling-workspace> --scenario-id <stable-workload-id> --graphics-api Vulkan --resolution 1920x1080
python gplatform_android_apa_provider.py launch --session <profiling-workspace/apa-session-UUID.json> --apa <path-to-Android-Performance-Analyzer.exe>
python gplatform_android_apa_provider.py --project-dir <generated-android-project> complete --session <profiling-workspace/apa-session-UUID.json> --serial <adb-serial> --trace <profiling-workspace/capture.pftrace> --metrics <profiling-workspace/apa-metrics.json>
python gplatform_android_apa_provider.py compare --baseline <baseline/apa-metrics.json> --candidate <candidate/apa-metrics.json> --require-session-provenance --output <workspace>/apa-comparison.json
\`\`\`

The metrics contract requires at least 30 samples and binds device model, API,
GPU, driver, build ID, scenario, graphics API and resolution. A/B comparison
requires each metrics file to be bound to exactly one completed APA session and
an unchanged Perfetto trace, distinct build IDs, the same physical device serial,
and identical hardware/driver/workload dimensions.
It reports median/p95 frame time, median FPS, process PSS and thermal/battery
temperature deltas, plus optional GPU frame-time, GPU/CPU busy and battery-power
metrics when the device exposes them. Missing required metrics or insufficient
samples are errors, not a pass; optional metrics missing on only one side make
the comparison incomplete. Thermal conclusions require controlled ambient temperature, battery
state and sustained workload. A no-regression-detected result is not visual
validation: capture the same scene/camera/output configuration and separately
compare frames against the approved visual baseline.

APA is independent of the existing AGI frame-capture adapter. AGI remains
available for its specific frame-capture workflow; neither provider's presence
or launch success proves driver validation or successful trace capture. APA's
version remains unknown unless APA itself reports it through a documented
interface.

## Device screenshot and visual baseline workflow

Level 2's `gplatform_android_adb.py screenshot` command captures the display
from one explicit authorized ADB serial using `exec-out screencap -p`. It
validates the PNG signature and dimensions, bounds the transfer, atomically
writes the image and a .capture.json sidecar, and records the image SHA-256,
serial reference, manufacturer/model, Android release/API, ABI, hardware,
workload scenario, display rotation, auto-rotation setting, logical size and
density. The sidecar follows schema/gplatform-android-screenshot.v1.schema.json. It does
not clear Logcat or change device settings.

```powershell
python gplatform_android_adb.py --project-dir <generated-android-project> screenshot --serial <adb-serial> --scenario-id <stable-workload-id> --output <workspace>/baseline.png
python gplatform_android_adb.py --project-dir <generated-android-project> screenshot --serial <adb-serial> --scenario-id <stable-workload-id> --output <workspace>/candidate.png
python compare_android_visual_baseline.py --baseline <workspace>/baseline.png --candidate <workspace>/candidate.png --output <workspace>/visual-comparison.json --channel-threshold 8 --max-changed-percent 0.5 --require-capture-provenance
```

The comparator is dependency-free and validates PNG chunk CRCs, a 64 MiB decoded
image budget and image dimensions. It supports non-interlaced 8-bit grayscale,
grayscale-alpha, indexed, RGB and RGBA images. A different image size or
malformed/truncated PNG is a hard error. The report binds both image hashes and requires matching device-bound capture
sidecars when --require-capture-provenance is used. It includes changed-pixel percentage, mean absolute RGB error and p95
maximum-channel delta. Exit code 0 means the configured pixel budget passed;
exit code 3 means a visual regression; exit code 2 means comparison failed.

For meaningful golden-image acceptance, hold device model, OS build, display
density/resolution, orientation, scenario, scene, camera, animation state, UI
state, lighting and capture timing constant. The comparator rejects mismatched
scenario, device serial, orientation or display density/size metadata. The initial threshold is a strict pixel
budget, not perceptual similarity: it does not align images, mask dynamic
regions or compute SSIM. Review diffs and approve the baseline explicitly.
A visual pass does not imply performance or thermal stability.

## Prerequisites

- A generated Android project whose SDK/ADB paths resolve through the reviewed
  Android toolchain lock.
- A dedicated **Profile** build installed on a physical Android 11+ device.
- One explicitly selected, authorized ADB serial.
- Android GPU Inspector installed on the developer workstation.
- A known workload/scenario and matching Build ID, Export ID and Git revision.

The resolver reports the AGI executable path, host OS/architecture and SHA-256.
The portable session sidecar stores only the executable basename and SHA-256;
absolute host paths are requested again when launching AGI. It deliberately does
not invoke undocumented `--version` flags. Supply
`--agi-version` only when the installed package version has been independently
verified. Otherwise the report says `VersionUnknown`.

## Build the Profile variant

The Android application template now defines a dedicated `profile` build type.
It inherits Release-like optimization (`-O2`) and native symbols, uses the
Debug signing configuration (never Release credentials), and sets `debuggable`
and JNI debugging only on Profile. It appends `.profile` to the export
manifest's application ID so it can be installed alongside Release and
Debug. Level 2 verifies the suffixed package and rejects a Profile APK whose
final manifest is not debuggable.
Release remains non-debuggable and is not changed by this variant.

```bash
python gplatform_android_build.py --project-dir <generated-project> \
  --variant profile --artifact apk
```

Install and launch that verified APK through the existing ADB orchestrator,
requiring both the first-surface-frame and runtime-ready host markers:

```bash
python gplatform_android_adb.py --project-dir <generated-project> deploy \
  --serial <adb-serial> --apk <profile-apk> --sha256 <profile-apk-sha256> \
  --build-report <generated-project>/build-report/android-profile-apk-report.json \
  --package <manifest-application-id>.profile --activity <launcher-activity> \
  --variant profile --require-runtime-ready \
  --report <profiling-workspace>/android-profile-deployment.json
```

For this gated workflow the orchestrator force-stops only the selected package
before install/launch (without clearing its data), starts Logcat at the current
end of the buffer, and correlates both readiness markers to the newly observed
PID. The deployment report must finish with `runtime-ready` and prove the selected
serial, APK hash, successful install verification, first presented surface
frame and Runtime ready marker. Use the suffixed `.profile` package ID for
profiling below.

## Preflight

From this directory, or by passing `--project-dir` for the generated Android
project:

```bash
python gplatform_android_gpu_profiling.py --project-dir <generated-project> doctor \
  --serial <adb-serial> --package com.example.game.profile --agi <path-to-agi>
```

Preflight checks the locked ADB resolver, exact serial, authorization/online
state, Android API level (30+), installed package, that the package is debuggable
(via `run-as`), AGI executable integrity and available GPU/driver properties. It does **not** claim that the GPU driver
is capture-compatible. AGI's own device/driver validation must pass in its UI
before capture; the session records this as pending/not performed.

## Create a session

```bash
python gplatform_android_gpu_profiling.py --project-dir <generated-project> begin \
  --serial <adb-serial> --package com.example.game.profile --agi <path-to-agi> \
  --output <profiling-workspace> \
  --build-report <generated-project>/build-report/android-profile-apk-report.json \
  --deployment-report <profiling-workspace>/android-profile-deployment.json \
  --backend Vulkan --scenario-id scene_city_day --variant profile
```

The command verifies the Profile build report, APK SHA-256/size, package ID,
debuggable manifest, source revision and device minSdk compatibility. It also
verifies the device-bound deployment report, successful install, first presented
frame and Runtime ready marker, then derives Build ID, Export ID and Git revision
from the verified build report. The command writes
`agi-session-<uuid>.json`. Keep the report and trace outside
the Git working tree by default. The tool does not install or launch the game,
start capture through UI automation, or guess at AGI CLI arguments. Open AGI
with the recorded executable:

```bash
python gplatform_android_gpu_profiling.py open --session <session-json> --agi <path-to-agi>
```

Complete AGI's documented device validation, select the exact package and
graphics API, capture the known workload, and save the native trace into the
profiling workspace. For GLES, record the capture path as OpenGL on ANGLE in
the analysis notes; it is not the game's native backend.

After AGI reports device/driver validation success, record that explicit result
before accepting a trace:

```bash
python gplatform_android_gpu_profiling.py driver-validation \
  --session <session-json> --result passed \
  --notes "AGI device validation passed; device and driver identified in AGI UI"
```

A failed result is recorded with `--result failed` and blocks trace completion.
The tool intentionally requires this operator attestation because it does not
have a documented stable AGI validation API.

## Optional Vulkan validation settings

Only when the current AGI/device instructions require them, add
`--configure-validation-layer --agi-layer-abi arm64v8a` to `begin`.
This journals the prior values of the four GPU debug global settings before
changing them. Cleanup restores a setting only while its current value still
matches the value written by this session; a value changed by another actor is
left untouched and reported as a conflict.

```bash
python gplatform_android_gpu_profiling.py --project-dir <generated-project> cleanup \
  --serial <adb-serial> --session <session-json>
```

Do not run cleanup against a different device. If the device is disconnected,
reconnect the same serial and retry. Review conflicts rather than overwriting
settings changed outside the session.

## Finalize trace identity

```bash
python gplatform_android_gpu_profiling.py complete \
  --session <session-json> --trace <saved-trace-file> --frame-index 1842
```

The sidecar stores the trace path, file name, byte size and SHA-256, plus
Build/Export/Git identity, package, backend, scenario, device and tool
fingerprints. Host-specific absolute executable paths and raw ADB serials are
not persisted; the `open` command requires the AGI path again and verifies its
SHA-256 against the preflight record. Do not edit the original trace after
hashing it. A redacted or compressed copy is a new artifact and needs a new
identity/hash.

## Instrumentation currently emitted by GPlatform

These ATrace and Vulkan debug-utils markers are compiled only when the dedicated
Profile variant defines `GPLATFORM_GPU_PROFILING`; Debug and Release do not pay
for the profiling instrumentation or enable the optional Vulkan extension.

The Android GameActivity host adds bounded ATrace sections for
`GPlatform.FrameCallback`, `GPlatform.Runtime.AdvanceFrame`,
`GPlatform.Renderer.Present`, `GPlatform.InputDispatch` and
`GPlatform.AndroidHost.Lifecycle`. A constant-name asynchronous
`GPlatform.Frame` event carries the monotonically increasing runtime frame
index as its trace cookie, avoiding an unbounded stream of dynamically named
markers. These are CPU/control-flow markers; they do not represent GPU duration.

The Vulkan backend conditionally enables `VK_EXT_debug_utils` when the
instance extension is advertised and resolves command-buffer label functions
at runtime. When available, it emits `Frame/Begin`, `Present/Clear` and
`Present` labels around its current transfer-clear/presentation command buffer.
The backend remains functional when debug-utils labels are unavailable.

## Important boundaries

- Missing AGI never blocks APK/AAB export or normal game execution.
- ADB visibility and Android API 30+ are necessary, not sufficient, for AGI
  support. Driver validation remains an explicit AGI UI acceptance step.
- AGI Frame Profiler is the graphics-frame path. Evaluate Android Performance
  Analyzer separately for system profiling; do not label all system traces as
  AGI traces.
- Do not compare counters across GPU vendors without understanding their
  semantics. Record thermal state, refresh rate, resolution and workload.
- Never include AGI binaries, ADB keys, traces, debug layers or developer
  settings in Release artifacts.
- The current Android Vulkan backend still submits a transfer-clear/present
  workload rather than the full scene draw pipeline. Its labels therefore do
  not imply that production render passes, materials, descriptors, shaders or
  scene geometry are instrumented. Extend the labels at the actual Level 5 pass
  boundaries as those render paths are implemented.
- This host-side workflow records capture metadata and integrity; it does not
  parse proprietary AGI traces or claim an automated performance regression
  verdict. A real-device capture and reviewed baseline are required evidence
  for production acceptance.

See `AndroidStudio/DOC/20_Android_GPU_Inspector_Profiling_and_Production_Integration_Guide.md`
for the architecture, analysis methodology and production acceptance matrix.
