# Scene & World Transition (System 28)

## Authority

This directory is the single authoritative home of GPlatform's Scene & World Transition system. It owns all transition-specific public interfaces, orchestration, transition state/events, fade phases, asynchronous scene handoff coordination, world lifecycle switching, transition-specific tests, and documentation.

No transition implementation, transition test, or transition-specific documentation is maintained elsewhere in the repository. Scene Manager and ECS/World modules provide dependencies through their public APIs; they do not own transition orchestration.

## Layout

- `include/GPlatform/Scene/WorldTransitionSystem.hpp`: world activation, lifecycle coordination, outgoing-world snapshots, scene handoff entry point, and transition events.
- `include/GPlatform/Scene/SceneTransitionFramework.hpp`: owner-thread transition state machine, asynchronous scene preparation, fade-out/fade-in phases, cancellation, progress snapshots, and transition events.
- `tests/`: all transition-specific tests.
- `docs/`: transition architecture and runtime contracts.

## Ownership boundaries

Scene Manager remains the authority for scene data, serialization, and candidate-scene activation. ECS World and MultiWorldManager remain the authorities for world storage and world lifecycle resources. This module coordinates those systems during transitions; it does not copy or replace their implementations.

The transition system is the only owner of the cross-scene/world transition workflow. A renderer may consume the exposed overlay alpha, but rendering implementation remains outside this module.

## Integration contract

- Include the public headers through this module's include directory.
- Keep the Scene Manager and JobSystem dependencies alive for the lifetime of active transition operations.
- Call `SceneTransitionFramework::Begin`, `Tick`, and `Cancel` on the same owner thread. Concurrent or cross-thread Begin calls are rejected without modifying an active request.
- A completed worker result is pumped on the owner thread even when parsing failed; failed futures therefore reach a terminal transition outcome instead of remaining indefinitely in Loading.
- Use `WorldTransitionSystem::TransitionToWorld` for resident multi-world activation and optional outgoing-world snapshots.
- Use `WorldTransitionSystem::TransitionToScene` for synchronous scene handoff, or `SceneTransitionFramework` for asynchronous loading and visual phases.

## Verification

The tests cover world lifecycle switching, preservation of resident ECS state, snapshot-before-switch, invalid-target rollback, failed-load preservation and visibility restoration, cancellation before commit, recovery after failure/cancellation, competing request rejection, and target lifecycle recovery after injected initialization failure. Build/test execution must be reported separately from source review.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
