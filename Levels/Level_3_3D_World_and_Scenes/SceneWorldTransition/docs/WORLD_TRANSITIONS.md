# World Transition System
`include/GPlatform/Scene/WorldTransitionSystem.hpp` coordinates `MultiWorldManager`, `WorldLifecycleManager`,
`WorldPersistenceSystem`, and `SceneManager`.

## Runtime behavior
- Validates the destination and lifecycle before changing the active world.
- Initializes/starts Created and Ready destinations, resumes Paused destinations, and leaves Running destinations running. Failed, stopped, disposed, and unknown destinations are rejected.
- Pauses the outgoing running world by default without destroying it. Its entities, components, hierarchy, scheduler, and registered systems remain resident for a later return.
- Optionally writes an outgoing snapshot before any lifecycle/active-world mutation. Unsupported component types or write failures abort the transition.
- Changes active-world selection only after the destination is ready and publishes Preparing, SnapshotSaved, TargetActivated, Completed, or Failed events.
- Scene transitions use SceneManager's staged OpenScene path; invalid files leave the current scene intact. An optional outgoing scene snapshot is written first.

## State boundaries
Runtime callbacks, scheduler instances, event subscriptions, GPU resources, and jobs are process-local. They stay resident during in-memory world transitions but are intentionally not serialized by WorldPersistenceSystem. Disk snapshots preserve only component types supported by its persistence codecs.

## Verification
`GPlatform.WorldTransitions` covers ECS-state retention, pause/resume, invalid-target rollback,
and snapshot-before-switch. The CTest target is registered when `GPLATFORM_BUILD_TESTS` is enabled.
The test has not been run unless a separate verified build report says so.
