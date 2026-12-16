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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
