# Character, Animal & Vehicle Event Integration — Implementation Status

## Audit baseline

- Repository: `selimansalim7/GPlatform`
- Branch: `main`
- Baseline commit: `e1c97ca578983247afb778596d38d7596e5452b97d5fb3b866905792e2d60f66`
- Language/runtime: C++20, Windows/MSVC runtime, ECS World, fixed-timestep scheduler.
- This repository currently contains a typed synchronous `Core::EventBus`, an ECS `World`, and a basic generic `MovementSystem`.
- The inspected source tree does **not** contain character controllers, animal AI/species/herd/needs systems, vehicle controllers/physics/engine/occupant/traffic systems, a physics engine, animation runtime, VFX runtime, gameplay health/damage, or multiplayer replication.

## Implemented in this increment

1. Added explicit `Scene::ActorKind` classification (`Character`, `Animal`, `Vehicle`) through a serializable `ActorKindComponent`. Generic entities are not implicitly classified.
2. Added typed lifecycle events emitted by real ECS operations:
   - `ActorClassifiedEvent` when the actor-kind component is attached.
   - `ActorUnclassifiedEvent` when it is removed.
   - `ActorDestroyedEvent` from the actual `World::DestroyEntity` path, before component pools are erased.
3. Added typed movement events from the existing fixed-step `Runtime::MovementSystem` for classified entities:
   - `ActorMovementStartedEvent`
   - `ActorMovementStoppedEvent`
   - `ActorPositionChangedEvent` with previous and current local positions.
4. Added `World::PublishEvent` as the runtime-facing typed event publication entry point.
5. Connected the existing runtime EventBus to loaded project/scene Worlds and to the isolated Play-session World. Runtime ECS events can therefore reach subscribers through `GameRuntime::Events()` while the session is running.
6. Bumped scene serialization to version 8 to persist actor classification. Versions 1–7 remain accepted; movement-state bookkeeping remains runtime-only.
7. Added regression test source for actor classification, movement transitions, unclassification, destruction, scene round-trip, and Play-session EventBus wiring.

## Exact status

| Capability | Status | Evidence / boundary |
|---|---|---|
| Typed EventBus | Existing, used | Existing `Core::EventBus`; synchronous typed dispatch. |
| Entity create/destroy/component events | Existing, used | Published from actual `World` lifecycle paths. |
| Character/animal/vehicle classification | Implemented | Explicit serializable `ActorKindComponent`; classification is not a full actor system. |
| Actor classification/destruction events | Implemented, wired | Published from component attach/remove and World destruction. |
| Generic actor movement events | Implemented, wired | Emitted by the existing fixed-step generic `MovementSystem` only. |
| Character-specific movement/controller/AI/health/interaction | Not implemented | No corresponding subsystems exist in the inspected repository. |
| Animal lifecycle/AI/needs/herds/reproduction | Not implemented | No animal simulation subsystem exists. |
| Vehicle physics/engine/transmission/fuel/damage/seats/traffic | Not implemented | No vehicle or physics subsystem exists. |
| Collision/trigger/damage events | Not implemented | No Physics Engine or collision callback source exists. |
| Typed event queue/deferred dispatch/priorities/filtering/routing | Not implemented | Current EventBus is synchronous and typed; no queued router is present. |
| Listener lifetime tokens/weak subscriptions | Not implemented | Existing subscription IDs require explicit unsubscribe. |
| Event history/inspector/recorder/replay | Not implemented | No runtime event history or replay system was added. |
| Animation/Audio/VFX consumers | Not implemented | No event-driven animation/VFX runtime; existing audio playback is not wired to these actor events. |
| Multiplayer event replication | Not implemented | No multiplayer runtime/transport exists. |
| Save/load actor classification | Implemented | Scene format v8; legacy versions 1–7 remain accepted. Event subscriptions are runtime registrations and are not serialized. |

## Verification

- Source-level changes were committed directly to `main`.
- Regression test code was added to `GPlatformRuntimeSystemsTests`.
- Windows/MSVC build: **NOT RUN**.
- Unit/integration tests: **ADDED, NOT RUN**.
- Stress, race, sanitizer, and multi-thread tests: **NOT RUN**.
- GitHub Actions/workflows: **NOT triggered**.

## Completion decision

This increment is a real, limited integration of actor classification, generic movement notifications, World lifecycle publication, runtime EventBus wiring, and scene persistence. It does **not** satisfy the requested full Character/Animal/Vehicle Event Integration System. In particular, the missing character, animal, vehicle, physics, AI, animation, VFX, and multiplayer source systems must exist and emit their own events before those event families can truthfully be marked complete.
