# Scene Transition Framework

The public header `include/GPlatform/Scene/SceneTransitionFramework.hpp` coordinates real scene changes with the existing AsyncSceneLoader and SceneManager.

## Runtime contract

- Begin validates the target and durations, then starts worker-thread scene preparation. Begin/Tick/Cancel are serialized and bound to the first caller thread; a competing or cross-thread Begin is rejected without changing the in-flight request.
- Dirty outgoing scenes are saved before the transition. A scene without a saved path must provide outgoingSnapshot; a failed save rejects the transition before loading starts.
- Tick(deltaSeconds) runs on the SceneManager owner thread. It advances a timed fade-out, waits at full opacity if loading takes longer, and commits only a fully parsed and validated candidate through AsyncSceneLoader::Pump.
- The old scene remains active until the candidate is ready and fade-out has completed. Failed or cancelled loads never replace it.
- Tick pumps completed futures even when a worker still reports Loading after parse failure, so failed results are consumed and presented instead of hanging.
- Fade-in restores visibility after activation or failure. GetSnapshot exposes phase, progress, overlay alpha, target path, request ID and diagnostics.
- SceneTransitionChangedEvent publishes observable progress. The renderer must consume overlayAlpha and draw the full-screen overlay; this framework does not issue graphics calls from the scene-management layer.
- Cancel is accepted only before activation. The loader's commit mutex arbitrates cancellation against Committing/Active, so cancellation cannot report success after commit reservation. The internal loader is owned by the framework, so unrelated requests cannot be committed by its pump.
- Failed and cancelled requests leave the coordinator reusable; terminal request records are retired when their worker futures are ready.
- Keep JobSystem alive longer than the framework. Call Tick once per frame and destroy the framework before shutting down the job pool.

## Example

    Core::JobSystem jobs;
    if (!jobs.Start(2))
        throw std::runtime_error("Could not start scene workers.");

    Scene::SceneManager scenes;
    Scene::SceneTransitionFramework transitions(jobs, &events);
    Scene::SceneTransitionOptions options;
    options.fadeOutSeconds = 0.35f;
    options.fadeInSeconds = 0.45f;

    if (!transitions.Begin(scenes, targetScenePath, options))
        LogError(transitions.GetSnapshot().error);

    // In the owner-thread frame loop:
    (void)transitions.Tick(deltaSeconds);
    const auto& frame = transitions.GetSnapshot();
    renderer draws its full-screen transition overlay using frame.overlayAlpha;

The renderer adapter must implement SetSceneTransitionOverlay (or equivalent) by drawing a real full-screen alpha overlay after scene rendering. The framework publishes the exact alpha and does not claim a visual effect until the renderer consumes it.

## Verification

GPlatform.SceneTransitionFramework covers successful asynchronous activation, invalid-target failure reporting, visibility restoration, preservation of the previously active scene and generation, concurrent Begin rejection, cancellation before commit, and subsequent recovery after cancellation or load failure. GPlatform.WorldTransitions also covers concurrent request rejection and recovery after an injected target initialization failure. Run the test target with the supported Windows/MSVC CMake configuration; no build or runtime result is claimed by this source update.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
