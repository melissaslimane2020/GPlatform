# Scene Reference Management (System 27)

## Authority

This directory is the sole authoritative home of GPlatform's Scene Reference Management system. All implementation, public API, tests, and system documentation for strong and weak references between entities in different scenes belong here.

No parallel Scene Reference Management implementation, tests, or system documentation may be maintained elsewhere in the repository.

## Ownership

The module owns:
- Stable cross-scene entity-reference identity and metadata, including exact World and entity-generation identity.
- Strong and weak reference semantics.
- Source and target scene/entity validation through an injected World resolver.
- Duplicate prevention, lookup, removal, and incoming/outgoing queries.
- Resolution validation and unresolved-reference pruning.
- Strong-reference deletion protection and managed entity-destruction cleanup.
- Explicit removal of all inbound and outbound references before a scene is permanently removed.
- Dedicated tests and architecture documentation.

The module does not own scenes, Worlds, entities, scene lifecycle, or scene instancing. It consumes the Scene and ECS World public contracts and allows Scene Manager or other clients to host and invoke the service.

## Layout

- include/GPlatform/Scene/SceneReferenceManager.hpp: public API and implementation.
- tests/SceneReferenceManagementTests.cpp: dedicated system tests.
- docs/SCENE_REFERENCE_MANAGEMENT.md: behavior, usage, and current integration boundaries.

## Dependency boundary

Scene Manager may consume this module's public API, but it must not contain a second reference-manager implementation or duplicate its tests and documentation. ECSWorld remains authoritative for entity identity and World operations. SceneInstancing remains authoritative for scene instance creation and lifetime.

## Deletion contract

- Use DestroyEntity(sceneId, entityId) for managed entity deletion. It rejects deletion while a live source holds a strong reference to that exact target instance, then removes every inbound and outbound reference after successful destruction.
- SceneManager automatically removes references in both directions when its active scene is replaced, reloaded, closed, or an owned scene instance is destroyed. External scene owners must call RemoveAllForScene(sceneId) before permanently unregistering or destroying a scene.
- Direct calls to World::DestroyEntity and scene destruction that bypass these managed cleanup methods can leave records stale. ValidateAll() detects them and PruneUnresolved() removes them; lifecycle owners remain responsible for invoking cleanup or validation at their lifecycle boundary.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within Levels/, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
