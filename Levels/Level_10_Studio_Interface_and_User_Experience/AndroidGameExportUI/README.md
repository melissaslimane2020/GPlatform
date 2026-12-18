# Android Game Export UI (Level 10)

Owns the menu-driven Android export workflow inside GPlatform Studio. The File menu now exposes package extraction, Android manifest composition, Gradle project generation, opening an existing project in Android Studio and cancellation of active exporter processes. Level 2 remains the owner of export/package semantics; Level 10 owns user intent and process lifecycle.

## Level 2 process integration

The existing Export Project Package command uses Level 2 ProjectExportService. The Android workflow then offers Extract Project Package to Android Workspace, which runs AssetCooker::ExtractPackage on a worker thread. The package sidecar at packagePath + .manifest.json is retained as the generic gplatform.export-manifest.v1 input. The extracted project root is workspace/assets and contains Project.gproj, Scenes and Timelines. The extraction action creates workspace/native and workspace/shaders without overwriting existing staged files. Populate those directories with the ABI-specific Level 5 renderer, Level 6 runtime and Level 7 audio libraries plus backend-specific shader outputs. Place the Android profile JSON in the workspace root and validate it against Exporter/schema/gplatform-android-profile.v1.schema.json. The assets/ folder passed to the composer is the extracted project root, not merely the project's asset subfolder. The UI then invokes the Level 2 manifest composer and project generator on a worker thread:

python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/compose_android_export_manifest.py <snapshot.manifestPath generic export sidecar> <android-profile.json> --asset-root <workspace>/assets --output <workspace>/android-export.json
python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_exporter.py <workspace>/android-export.json --output <generated-project-path>

The Android profile carries the selected renderer, toolchain lock, ABI list, entry scene, build/signing policy and Level 5/6/7 artifact IDs. Level 10 supplies integration.level10.requestId. The composer transfers project identity and dependency records from the Level 2 manifest; it does not recreate the asset registry or infer dependencies. Process arguments must be passed as an argument vector, never concatenated into a shell command.

Parse stdout JSON and the generated gplatform-generation-report.json. Present:
- generation success/failure separately from build success;
- JDK/SDK/NDK/CMake/Gradle readiness and AGP pending status;
- Gradle Wrapper generated/bootstrap-required/failed status;
- selected renderer backend and ABI list;
- missing runtime/renderer/audio native roles per ABI;
- playableRuntimeReady, which remains false until runtime composition and device verification pass.

The File menu sequence is: Export Project Package, Extract Project Package to Android Workspace, Compose Android Export Manifest, Generate Android Gradle Project, then Open Android Project in Android Studio. Composition and Gradle generation run as asynchronous child processes with separate workspace log files. The editor polls them without blocking the UI thread. The generated output folder must be empty or absent. Package extraction also runs off the UI thread; the current AssetCooker::ExtractPackage API has no cancellation token, so the editor reports this explicitly and waits for extraction to finish. The UI must not show "Build succeeded" or "Playable" based on project generation alone.

## Open in Android Studio

Generate and Open are separate user actions. Only after the user explicitly activates Open Android Project in Android Studio from the File menu may the UI invoke the Level 2 launcher with --open-existing <generated-project>. This opens the existing output without re-running export or overwriting files. The --open-android-studio flag is reserved for a single explicit generate-and-open operation. Level 2 discovers the IDE and launches it with the generated project path using shell=False. ANDROID_STUDIO may identify the executable or installation directory.

If Android Studio is not installed, display the diagnostic and keep the generated project available for CLI Gradle use. IDE discovery must never block command-line build readiness. The UI must not guess IDE paths, install SDK/NDK packages, mutate environment variables, write machine-specific local.properties, or launch external programs automatically after export.

## Android device, deployment and performance workbench

The File menu opens a modeless **Android Devices & Performance Analysis**
window implemented in Level 10 EditorUI. The workbench invokes Level 2's public
Python CLI through AndroidExportProcessBridge as an asynchronous child process;
arguments are quoted individually, stdout/stderr are retained in a workspace
log, and the editor UI thread never waits for ADB, APK installation or analysis.

The window provides:
- Generated Android project and application ID selection, APA executable
  selection, verified Profile build report, deployment report and session
  workspace.
- Explicit ADB device refresh and device inspection. Online, offline and
  unauthorized transports remain visible. Refresh deliberately leaves the
  selection empty; deployment and capture require an explicit user-selected
  serial and never fall back to the first connected device.
- **Deploy verified Profile** through Level 2's `deploy-profile` command.
  Level 2 derives the exact APK, package, SDK policy, hash and launcher Activity
  from the verified build report, verifies the selected device and installed
  package, and waits for first-frame plus runtime-ready proof. A process-started
  result is not promoted to playable/runtime-ready.
- APA preflight, session preparation, APA launch, Perfetto trace/metrics import
  and session completion. The session is bound to the verified build and
  deployment report, selected device, GPU/driver, workload, graphics API and
  resolution. Before/after thermal, battery, memory, CPU and frame-stat
  snapshots are retained with hashes.
- Baseline/candidate APA metrics comparison requires each metrics file to be
  paired with exactly one completed APA session sidecar and unchanged Perfetto
  trace; the A/B gate also verifies the same physical device serial and distinct
  build IDs; it writes apa-comparison.json with metrics/session/trace hashes,
  regression deltas, thresholds and coverage status. A separate visual workflow:
  capture an approved baseline PNG, capture a candidate PNG from the explicitly
  selected device, and generate a machine-readable pixel-difference report.
  Each capture has a sidecar binding its PNG hash/dimensions to the selected
  device serial reference, manufacturer/model, Android release/API, ABI,
  workload scenario, display rotation, auto-rotation setting, size and density.
  The Level 10 comparison requires both sidecars and rejects cross-device,
  cross-scenario, changed-display-state or modified-image comparisons.

The UI does not pass undocumented command-line arguments to APA. APA's
System Profiler recording configuration and trace export remain explicit
operator actions in the standalone application. The operator imports the
Perfetto trace and normalized metrics JSON into the same session workspace;
Level 2 rejects files outside that workspace or metrics whose device/build/
scenario identity does not match.

The visual comparator is intentionally deterministic and dependency-free. It
requires equal image dimensions, decodes bounded non-interlaced 8-bit PNG
images, checks chunk CRCs, and reports changed-pixel percentage, mean RGB
error, p95 channel delta and source SHA-256 values. Its initial gate uses an
8-level channel tolerance and a 0.5% changed-pixel budget. It is a pixel
comparison, not perceptual/SSIM analysis; capture the same scene, camera,
resolution, UI state and orientation. PNG processing is bounded to 64 MiB of
decoded data per image. Do not treat a pixel-comparison pass as
proof of thermal stability or GPU performance.

The integrated workbench is implemented, but device-specific acceptance still
requires running it against supported physical Android devices and an actual
APA installation. Baseline/candidate captures, sustained thermal runs,
GPU-counter availability and visual golden-image approval must be recorded
from real devices before production acceptance.

## Cross-level ownership

- Level 2 owns manifest validation, project/asset snapshot, dependency closure, cooking, native/shader selection, Gradle generation, toolchain checks and reports.
- Level 5 publishes renderer backend/capabilities and per-ABI renderer/shader artifacts.
- Level 6 publishes runtime API/host contract and runtime native artifacts.
- Level 7 publishes Android audio backend artifacts.
- Level 10 owns export request identity, UI progress/error presentation and explicit consent for external IDE launch.

Level 10 consumes only Level 2's public process/manifest/report boundary. It must not import private headers from Levels 2, 5, 6 or 7.


## ADB Deploy process boundary (Level 2 implementation, Level 10 workbench integration)

Level 2 provides `Exporter/python/gplatform_android_adb.py` as the host-side device/deployment CLI. Level 10 must call it as an asynchronous child process using an argument vector, never by concatenating shell text:

```sh
python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_adb.py --project-dir <generated-project> devices
python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_adb.py --project-dir <generated-project> device --serial <selected-serial>
python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_adb.py --project-dir <generated-project> deploy --serial <selected-serial> --apk <validated-apk> --build-report <verified-android-build-report.json> --sha256 <build-report-artifact-sha256> --package <applicationId> --activity <manifest-launch-component> --min-sdk <manifest-minSdk> --export-id <export-id> --build-id <build-id> --variant <debug|profile|release> [--expected-cert-sha256 <manifest-pin>] --report <deployment-report.json>
```

The device list is informational only. The UI must require a user-selected serial and must not silently choose the first connected device. Show unauthorized/offline devices as non-deployable with their typed state. Before enabling Deploy, display the selected model, transport, API level and ABI list alongside the exact APK path, SHA-256, package ID, versionCode, minSdk and signing certificate fingerprint.

The Level 2 deploy operation resolves the SDK-selected ADB and Build-Tools, verifies APK ZIP integrity/hash/manifest metadata/signature and ABI/API compatibility; Release deployment requires the pinned signing certificate SHA-256 from the export manifest, installs the exact APK, verifies Package Manager path and installed versionCode, launches the explicit manifest launcher Activity, observes the process and writes a session report. Logcat capture starts before install/launch, is bounded, locally stored and best-effort redacted; it does not clear the shared device log buffer.

Render the report stages independently: device authorization, artifact validation, install, install verification, launch request and process observation. The status `process_started_runtime_unverified` is not a green "Game Ready" state. The current Level 2 report explicitly leaves Activity-resumed proof, native runtime initialization, Level 6 runtime readiness and Level 5/7 smoke tests unverified. The UI must preserve those distinctions and link the local deployment report and Logcat file without uploading them automatically.

The integrated Level 10 workbench now provides explicit device selection, asynchronous operation status/cancellation, report/log paths and the single-APK Profile deployment path. Split-APK/AAB bundletool orchestration, wireless pairing management and the full Level 5/6/7 3D/audio smoke-test matrix remain separate capabilities. The current Profile deploy action intentionally requires the verified runtime-ready report and does not claim support for AAB or split APK deployment.
