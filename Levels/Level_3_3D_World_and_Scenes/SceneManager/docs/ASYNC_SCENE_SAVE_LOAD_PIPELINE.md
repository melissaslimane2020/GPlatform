# Asynchronous Scene Save/Load Pipeline

`AsyncSceneSaver` provides background serialization and disk I/O using the existing `Core::JobSystem`. Asynchronous scene loading is independently owned by `../AsyncSceneLoading/` and is documented in that module.

## Save ownership and thread safety

- Capture a scene snapshot on the SceneManager/editor owner thread with `AsyncSceneSaver::CreateSnapshot(scene, &error)`. This uses the engine's component-aware scene instancing path, preserves the original scene identity, disconnects the snapshot from the live EventBus, and fails if a component cannot be copied.
- Snapshot capture reads the source World and therefore must happen at a point where the owner thread has exclusive access to scene mutations. The capture itself is synchronous; serialization and file I/O are the background portion. This is intentional because `World` is non-copyable and has no concurrent read/write snapshot lock.
- Transfer the resulting `std::unique_ptr<Scene>` to `AsyncSceneSaver::Request(snapshot, path)`. Ownership moves into the request; the worker never touches the live scene.
- The worker invokes the existing `SceneSerializer::Save` implementation, including validation and its temporary-file/atomic-commit behavior. The active scene remains available to the editor.
- Do not clear the live scene's dirty flag when the request is submitted. Clear it on the owner thread only after the matching request reaches `Completed` and the live scene generation/change cursor still matches the snapshot. If the scene changed meanwhile, keep it dirty.
- `Cancel` only succeeds while the request is still queued. Once serialization starts, it is allowed to finish so the atomic file commit cannot be interrupted halfway through.
- Poll `GetStatus` for request ID, state, progress stage, path, and diagnostic. Release terminal request records with `Forget`.

## Load ownership and thread safety

The separate `AsyncSceneLoading` module owns the complete asynchronous load path. Its worker parses and validates a private candidate; its owner-thread pump activates completed candidates. Failed or cancelled loads do not replace the active scene. Renderer/GPU resource creation remains on the renderer's owning thread.

## Verification

`tests/Core/AsyncSceneSavePipelineTests.cpp` covers snapshot isolation, worker-backed save completion, round-trip loading, queued cancellation, and request cleanup. Run it through the registered CMake test target on the supported Windows/MSVC toolchain. No build or runtime result is implied by adding these sources.
