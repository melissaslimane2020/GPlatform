# Android Host

The exported Android application uses AndroidX `GameActivity` and its Prefab-provided `android_native_app_glue`. The native entry point registers one serialized application-command callback, tracks Activity/focus/surface transitions, and blocks on the Android looper when there is no engine frame work to perform.

The host owns native entry-point orchestration and orderly startup/teardown, but not simulation policy or renderer internals. The host must be safe under repeated start/stop and surface recreation cycles. It must not run a placeholder busy frame loop while no runtime session is attached.

Current boundary: `AndroidHostCoordinator` defines and tests the canonical Level 6 session/Level 5 renderer/Level 7 audio composition ports, but the generated GameActivity host does not yet instantiate the coordinator or a canonical GameSessionController. It currently loads the Level 5 surface clear/present backend and Level 7 audio device directly through versioned C ABIs. Level 2 runtime asset mounting is still absent, so the application is not a playable game. Do not describe the template as a playable Android game.
