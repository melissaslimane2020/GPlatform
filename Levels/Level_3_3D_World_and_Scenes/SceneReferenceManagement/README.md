# Scene Reference Management (System 27)

## Authority

This directory is the sole authoritative home of GPlatform's Scene Reference Management system. All implementation, public API, tests, and system documentation for strong and weak references between entities in different scenes belong here.

No parallel Scene Reference Management implementation, tests, or system documentation may be maintained elsewhere in the repository.

## Ownership

The module owns:
- Stable cross-scene entity-reference identity and metadata.
- Strong and weak reference semantics.
- Source and target scene/entity validation through an injected World resolver.
- Duplicate prevention, lookup, removal, and incoming/outgoing queries.
- Resolution validation and unresolved-reference pruning.
- Strong-reference deletion protection and the managed entity-destruction path.
- Dedicated tests and architecture documentation.

The module does not own scenes, Worlds, entities, scene lifecycle, or scene instancing. It consumes the Scene and ECS World public contracts and allows Scene Manager or other clients to host and invoke the service.

## Layout

- `include/GPlatform/Scene/SceneReferenceManager.hpp`: public API and implementation.
- `tests/SceneReferenceManagementTests.cpp`: dedicated system tests.
- `docs/SCENE_REFERENCE_MANAGEMENT.md`: behavior, usage, and current integration boundaries.

## Dependency boundary

Scene Manager may consume this module's public API, but it must not contain a second reference-manager implementation or duplicate its tests and documentation. ECSWorld remains authoritative for entity identity and World operations. SceneInstancing remains authoritative for scene instance creation and lifetime.

## Authority rule

Changes to reference semantics, implementation, tests, or system documentation must be made in this directory. This is the only source of truth for Scene Reference Management in GPlatform.
