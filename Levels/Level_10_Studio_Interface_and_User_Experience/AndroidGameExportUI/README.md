# Android Game Export UI (Level 10)

Owns the user-facing Android export workflow inside GPlatform Studio. The current integration surface is a process-level adapter contract to the Level 2 Android exporter. No native editor panel is claimed until a concrete panel implementation is added and tested.

## Level 2 process integration

The UI starts Level 2 ProjectExportService with the source Project.gproj and a package output path. It polls Snapshot() without blocking the UI thread and proceeds only when status is Completed. Snapshot().manifestPath is the generic gplatform.export-manifest.v1 sidecar (the package path plus .manifest.json); Snapshot().packagePath identifies the verified package. The UI uses Level 2 AssetCooker::ExtractPackage to extract that package into workspace/assets. This extracted project root contains Project.gproj, Scenes and Timelines. The selected ABI-specific native libraries and shader artifacts are staged under workspace/native and workspace/shaders. The Android profile file is placed in workspace and references those roots. The assets/ folder passed to the composer is the extracted project root, not merely the project's asset subfolder. The UI then invokes the Level 2 manifest composer and project generator on a worker thread:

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

The UI must not show "Build succeeded" or "Playable" based on project generation alone.

## Open in Android Studio

Generate and Open are separate user actions. Only after the user explicitly activates Open in Android Studio may the UI invoke the Level 2 launcher with --open-existing <generated-project>. This opens the existing output without re-running export or overwriting files. The --open-android-studio flag is reserved for a single explicit generate-and-open operation. Level 2 discovers the IDE and launches it with the generated project path using shell=False. ANDROID_STUDIO may identify the executable or installation directory.

If Android Studio is not installed, display the diagnostic and keep the generated project available for CLI Gradle use. IDE discovery must never block command-line build readiness. The UI must not guess IDE paths, install SDK/NDK packages, mutate environment variables, write machine-specific local.properties, or launch external programs automatically after export.

## Cross-level ownership

- Level 2 owns manifest validation, project/asset snapshot, dependency closure, cooking, native/shader selection, Gradle generation, toolchain checks and reports.
- Level 5 publishes renderer backend/capabilities and per-ABI renderer/shader artifacts.
- Level 6 publishes runtime API/host contract and runtime native artifacts.
- Level 7 publishes Android audio backend artifacts.
- Level 10 owns export request identity, UI progress/error presentation and explicit consent for external IDE launch.

Level 10 consumes only Level 2's public process/manifest/report boundary. It must not import private headers from Levels 2, 5, 6 or 7.
