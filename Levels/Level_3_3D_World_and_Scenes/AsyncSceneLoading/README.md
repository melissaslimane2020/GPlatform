# Async Scene Loading (System 29)

## Authority

This directory is the single authoritative home of GPlatform's asynchronous scene-loading system. It owns background scene-file parsing and validation, isolated candidate construction, request identity and lifecycle, cancellation, progress and diagnostics, worker completion handoff, and activation on the SceneManager owner thread.

No asynchronous scene-loader implementation, dedicated tests, or dedicated architecture documentation is maintained outside this directory. `SceneManager/` continues to own scene lifecycle and the final activation API; it does not own the loader implementation.

## Runtime contract

1. `AsyncSceneLoader::Request(path)` schedules parsing and validation on the existing `Core::JobSystem`.
2. The worker builds a private candidate and never reads or mutates the currently active scene, EventBus, editor state, renderer, or GPU resources.
3. The active scene remains usable while the candidate is loading or validation fails.
4. `AsyncSceneLoader::Pump(sceneManager)` is called by the engine/editor thread that owns the SceneManager. It polls completed work without blocking and activates only a fully validated candidate.
5. Failed or cancelled requests never replace the active scene. Cancellation is cooperative and serialized against the final activation step.
6. Renderer/GPU resource creation remains on the renderer's owning thread after activation.

## Layout

- `include/GPlatform/Scene/AsyncSceneLoader.hpp`: public API and request state machine.
- `tests/AsyncSceneLoadingTests.cpp`: asynchronous load integration tests.
- `docs/ASYNC_SCENE_LOADING.md`: threading, lifecycle, integration, and verification contract.

## Dependencies

The module consumes the Level 1 `Core::JobSystem` and the Level 3 `SceneManager` public activation API. It does not duplicate either system.

## Verification

The module registers `GPlatform.AsyncSceneLoading` when `GPLATFORM_BUILD_TESTS` is enabled. Build and run it on the supported Windows/MSVC toolchain; no build or runtime result is claimed by this source change alone.