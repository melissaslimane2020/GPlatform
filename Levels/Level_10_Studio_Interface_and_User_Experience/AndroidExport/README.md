# Level 10 Android Export Bridge

Level 10 owns export presentation and user intent. Level 2 AssetCooking/Platforms/Android owns manifest validation, asset staging, toolchain discovery, Gradle project generation and reports. The bridge is a process boundary, not a dependency on Level 2 private headers.

## Process contract

Invoke the Level 2 host tool on a worker thread:

python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_exporter.py <manifest-path> --output <generated-project-path>

The manifest must be produced from the validated export request and immutable project/asset snapshot. Set integration.level10.requestId to the UI request identity. Pass process arguments as an argument vector, never by concatenating a shell command.

Parse stdout JSON and gplatform-generation-report.json. Present generation status, missing toolchain components, Gradle Wrapper bootstrap status, ABIs/backend, missing Level 5/6/7 native roles and playableRuntimeReady. Never label a generated directory as a built or playable game.

## Open in Android Studio

Generate and Open are separate actions. Only after the user explicitly activates Open in Android Studio may Level 10 invoke the same tool with --open-android-studio. Level 2 resolves the IDE and starts it with the generated project path using shell=False. If the IDE is absent, show the actionable error while preserving the generated project for CLI Gradle use.

Level 10 must not guess IDE paths, install SDK/NDK packages, mutate environment variables, write machine-specific local.properties, or launch external processes automatically after export. Cancellation and partial-output states must not be reported as completed exports.

## Ownership integration

- Level 2: export manifest, dependency closure, native/shader selection, Gradle generation and toolchain report.
- Level 5: renderer backend/capability and shader/native artifact producer.
- Level 6: GameActivity/runtime host contract and runtime artifact producer.
- Level 7: Android audio backend artifact producer.
- Level 10: request lifecycle, progress/error presentation and explicit IDE-open consent.
