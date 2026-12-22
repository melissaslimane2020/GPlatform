# Test ownership and suite boundaries

## Ownership rule

Every active test lives beside the Level/system whose behavior it verifies and links that owner's exported CMake target. Cross-system behavior is an integration test owned by the orchestration boundary, with explicit links to the participating owner targets. Repository-root `tests/Core/` is retired and must remain empty.

## Suite classification

- **Unit:** deterministic contract tests for one module, under that module's `tests/Unit` (or `Tests/Unit`) directory.
- **Integration:** interactions between modules owned by the orchestrating subsystem, under `tests/Integration`.
- **Concurrency:** ordering, synchronization, and race regression tests under the owning module's concurrency suite.
- **Stress/soak:** resource, lifecycle, and sustained-load tests under the owning module's stress suite. They are opt-in and must not be silently converted into ordinary unit tests.
- **Benchmarks:** performance measurements live under the owning module's `benchmarks/` directory, use a separate `GPLATFORM_BUILD_BENCHMARKS` option, and are not registered as correctness tests.

## Current reassignments

- Level 1 Configuration's active tests are registered by `Configuration/Tests/CMakeLists.txt` and link `GPlatform::Configuration`. Former root-Core facade tests remain in `Configuration/Tests/Legacy/Archive`; their active replacement coverage is mapped in `Configuration/Tests/Legacy/README.md`.
- Level 10 EditorUI owns `EditorEditIsolationTests` and `EditTransactionTests`; both are registered in `EditorUI/CMakeLists.txt` and link `GPlatformEditorUI`.
- Level 3 WorldPersistence owns `WorldPersistenceBenchmark`; it is opt-in and is not a CTest case.
- Scene picking, additive loading, asynchronous saving, and scene integration stress sources live under Level 3 SceneManager.
- Level 6 CoreEngineRuntime's active runtime lifecycle/fault tests are its `Tests/Runtime` and `Tests/Integration` suites. Former root-Core runtime facade tests remain archived with replacement mappings in `CoreEngineRuntime/Tests/Legacy/README.md`.
- `SceneCommandProcessor.cpp` is compiled once by `GPlatformSceneCommandProcessorTestSupport` and shared by its parser/command integration tests.
- Level 7 audio unit/contract tests live with their owning system under `Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Audio`; `AudioCaptureContractTests.cpp` is registered as `GPlatform.AudioCaptureContract` and links `GPlatform::Audio`.
- Cross-level ScreenRecorder↔AudioCapture behavior is an integration concern owned by Level 9's recording orchestration. `tests/Integration/ScreenRecorderAudioCaptureIntegrationTests.cpp` is registered as `GPlatform.ScreenRecorderAudioCaptureIntegration`, links both `GPlatform::ScreenRecorder` and `GPlatform::Audio`, and is opt-in via `GPLATFORM_RUN_HARDWARE_AUDIO_INTEGRATION_TESTS=1`.

## Regression gates

- `GPlatform.TestOwnershipContracts` rejects system test sources in repository-root `tests/Core/`, rejects CMake references to that retired directory, and detects duplicate C++ source registrations in the root test build.
- `GPlatform.ConfigurationProfileSourceOfTruth` continues to guard Level 1 profile ownership and legacy root-Config references.
- CMake's unique target rules remain authoritative for duplicate target definitions. Shared implementation code must be compiled once into an owning library and linked by test executables, never copied into multiple test targets.

Archived source is retained for audit/history only. New or changed behavior must be covered by active tests against the current public interface; do not restore obsolete headers or implementations to make archived tests compile.
