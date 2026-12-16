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
