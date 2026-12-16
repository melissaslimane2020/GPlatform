# ECS World — authoritative module

This directory is the single source-of-truth location for GPlatform's Entity–Component–System World core. Entity relationship graph management is owned exclusively by the sibling `EntityRelationshipManager/` module. Command target selection and resolution are owned by Level 11's `EntityTargetResolution/` module; ECS World remains authoritative for entity identity, lookup, and liveness validation.

## Ownership

The module owns:
- Entity identifiers and generation/world-scoped handles.
- Entity creation, destruction, lookup, stable identity validation, and lifecycle.
- Component type registration/reflection and component lifecycle events.
- Sparse-set component pools (dense entity/value storage with sparse lookup).
- Entity queries and component membership.
- Ordered world-change journal, cursors, acknowledgements, and change notifications.
- ECS-specific unit, integration, preservation, and stress tests.

## Layout

- `include/GPlatform/Scene/`: public ECS World API and stable entity identity contracts.
- `src/Scene/`: ECS World implementation.
- `tests/`: tests owned by this system.

## Authority rule

No second implementation or duplicate copy of the ECS World core is maintained elsewhere in the repository. Changes to Entity, Component, Pool, stable identity, or ECS change-notification behavior belong here. Other systems may consume this module through its public API, but do not own or redefine its core.

## Current implementation notes

The current core is implemented in `World.hpp` and `World.cpp`. It includes generation-aware handles scoped to a world, sparse-set component pools, component lifecycle events, and a sequenced world-change journal. This ownership declaration does not claim that all external consumers have been migrated or that the project builds after the relocation.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
