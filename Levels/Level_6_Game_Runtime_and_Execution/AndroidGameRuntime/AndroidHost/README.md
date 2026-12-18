# Android Host

The exported Android application uses AndroidX `GameActivity` and its Prefab-provided `android_native_app_glue`. The native entry point registers one serialized application-command callback, tracks Activity/focus/surface transitions, and blocks on the Android looper when there is no engine frame work to perform.

The host owns native entry-point orchestration and orderly startup/teardown, but not simulation policy or renderer internals. The host must be safe under repeated start/stop and surface recreation cycles. It must not run a placeholder busy frame loop while no runtime session is attached.

Current boundary: `AndroidHostCoordinator` now defines and tests the host composition boundary for a canonical Level 6 session, Level 5 renderer, and Level 7 audio port. The generated GameActivity source does not yet instantiate this coordinator or those implementations. The generated application therefore remains a launchable host shell, not a playable game. Do not describe the template as a playable Android game.
