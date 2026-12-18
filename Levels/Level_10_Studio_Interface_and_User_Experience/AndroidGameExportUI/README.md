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

## Android Performance Analyzer provider entry point

The Windows Studio File menu now exposes **Open Android Performance Analyzer...**
as an explicit user action. The user selects the installed APA executable; the
host launches the standalone GUI without guessed command-line flags. APA remains
an independent Level 2 system-analysis provider, not a renamed AGI binary and
not an APK/runtime dependency.

For trace sessions, Level 2's
Exporter/python/gplatform_android_apa_provider.py validates the selected
Android 12+ device, the verified Profile APK build report, runtime-ready
deployment provenance and the APA executable hash. It creates a session sidecar,
captures before/after thermal/battery/memory/CPU/frame-stat snapshots, and
accepts an APA-exported Perfetto trace plus normalized metrics only when their
device, GPU/driver, build, scenario, API and resolution identity match. The
provider exposes a guarded A/B comparison for frame-time, FPS, PSS and
thermal/battery metrics. It does not automate undocumented APA UI operations.

The menu action is implemented; a full in-editor device picker, deployment
progress view, APA session wizard and visual golden-image comparison remain
separate UI work. Until those controls exist, use the documented Level 2 CLI
workflow and do not represent the File-menu APA launcher as a one-click
capture/deploy experience.

## Cross-level ownership

- Level 2 owns manifest validation, project/asset snapshot, dependency closure, cooking, native/shader selection, Gradle generation, toolchain checks and reports.
- Level 5 publishes renderer backend/capabilities and per-ABI renderer/shader artifacts.
- Level 6 publishes runtime API/host contract and runtime native artifacts.
- Level 7 publishes Android audio backend artifacts.
- Level 10 owns export request identity, UI progress/error presentation and explicit consent for external IDE launch.

Level 10 consumes only Level 2's public process/manifest/report boundary. It must not import private headers from Levels 2, 5, 6 or 7.


## ADB Deploy process boundary (Level 2 implementation, Level 10 UI wiring pending)

Level 2 provides `Exporter/python/gplatform_android_adb.py` as the host-side device/deployment CLI. Level 10 must call it as an asynchronous child process using an argument vector, never by concatenating shell text:

```sh
python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_adb.py --project-dir <generated-project> devices
python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_adb.py --project-dir <generated-project> device --serial <selected-serial>
python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_adb.py --project-dir <generated-project> deploy --serial <selected-serial> --apk <validated-apk> --build-report <verified-android-build-report.json> --sha256 <build-report-artifact-sha256> --package <applicationId> --activity <manifest-launch-component> --min-sdk <manifest-minSdk> --export-id <export-id> --build-id <build-id> --variant <debug|profile|release> [--expected-cert-sha256 <manifest-pin>] --report <deployment-report.json>
```

The device list is informational only. The UI must require a user-selected serial and must not silently choose the first connected device. Show unauthorized/offline devices as non-deployable with their typed state. Before enabling Deploy, display the selected model, transport, API level and ABI list alongside the exact APK path, SHA-256, package ID, versionCode, minSdk and signing certificate fingerprint.

The Level 2 deploy operation resolves the SDK-selected ADB and Build-Tools, verifies APK ZIP integrity/hash/manifest metadata/signature and ABI/API compatibility; Release deployment requires the pinned signing certificate SHA-256 from the export manifest, installs the exact APK, verifies Package Manager path and installed versionCode, launches the explicit manifest launcher Activity, observes the process and writes a session report. Logcat capture starts before install/launch, is bounded, locally stored and best-effort redacted; it does not clear the shared device log buffer.

Render the report stages independently: device authorization, artifact validation, install, install verification, launch request and process observation. The status `process_started_runtime_unverified` is not a green "Game Ready" state. The current Level 2 report explicitly leaves Activity-resumed proof, native runtime initialization, Level 6 runtime readiness and Level 5/7 smoke tests unverified. The UI must preserve those distinctions and link the local deployment report and Logcat file without uploading them automatically.

The current AndroidGameExportUI directory contains this workflow specification but no executable ADB UI implementation. Therefore the CLI is implemented, while device-picker widgets, progress/cancel UI, deployment-session locking, split-APK/bundletool orchestration, wireless pairing management and Level 6 runtime-ready/3D smoke-test integration remain pending. Do not advertise a complete one-click Deploy UI until those pieces are implemented and device-tested.
