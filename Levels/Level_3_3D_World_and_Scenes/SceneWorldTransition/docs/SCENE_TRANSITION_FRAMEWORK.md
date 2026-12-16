# Scene Transition Framework

The public header `include/GPlatform/Scene/SceneTransitionFramework.hpp` coordinates real scene changes with the existing AsyncSceneLoader and SceneManager.

## Runtime contract

- Begin validates the target and durations, then starts worker-thread scene preparation.
- Dirty outgoing scenes are saved before the transition. A scene without a saved path must provide outgoingSnapshot; a failed save rejects the transition before loading starts.
- Tick(deltaSeconds) runs on the SceneManager owner thread. It advances a timed fade-out, waits at full opacity if loading takes longer, and commits only a fully parsed and validated candidate through AsyncSceneLoader::Pump.
- The old scene remains active until the candidate is ready and fade-out has completed. Failed or cancelled loads never replace it.
- Fade-in restores visibility after activation or failure. GetSnapshot exposes phase, progress, overlay alpha, target path, request ID and diagnostics.
- SceneTransitionChangedEvent publishes observable progress. The renderer must consume overlayAlpha and draw the full-screen overlay; this framework does not issue graphics calls from the scene-management layer.
- Cancel is accepted only before activation. The internal loader is owned by the framework, so unrelated requests cannot be committed by its pump.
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

GPlatform.SceneTransitionFramework covers successful asynchronous activation, invalid-target failure reporting, visibility restoration, and preservation of the previously active scene and generation. Run the test target with the supported Windows/MSVC CMake configuration; no build or runtime result is claimed by this source update.
