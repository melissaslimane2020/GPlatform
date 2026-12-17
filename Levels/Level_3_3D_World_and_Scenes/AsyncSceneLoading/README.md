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
6. BeginShutdown() closes admission; WaitForDrain(timeout) waits for submitted workers and consumes their futures. The JobSystem must remain alive until draining succeeds.
7. Pump() rejects replacement of a dirty scene or an active editor sandbox by default. The caller must resolve that state or explicitly pass AsyncSceneReplacementPolicy::AllowDiscard.
8. Renderer/GPU resource creation remains on the renderer's owning thread after activation.

## Layout

- `include/GPlatform/Scene/AsyncSceneLoader.hpp`: public API and request state machine.
- `tests/AsyncSceneLoadingTests.cpp`: asynchronous load integration tests.
- `docs/ASYNC_SCENE_LOADING.md`: threading, lifecycle, integration, and verification contract.

## Dependencies

The module consumes the Level 1 `Core::JobSystem` and the Level 3 `SceneManager` public activation API. It does not duplicate either system.

## Verification

The module registers `GPlatform.AsyncSceneLoading` when `GPLATFORM_BUILD_TESTS` is enabled. Build and run it on the supported Windows/MSVC toolchain; no build or runtime result is claimed by this source change alone.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
