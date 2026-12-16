# Level 3 — 3D World and Scenes

## Purpose

This level owns the representation and composition of GPlatform's three-
dimensional worlds and scenes. It provides the architectural foundation on
which game environments, playable spaces, and scene-based experiences are
built.

## Scope

The level is intended to own the cohesive world/scene domain, including:

- World and scene data models, identity, lifecycle, and serialization.
- Scene composition, hierarchy, entities, and spatial organization.
- Transform and coordinate-space relationships.
- Environment structure and scene-level organization of geometry and objects.
- Scene loading, activation, transitions, and runtime-facing scene state.
- Interfaces that connect scene content to lower-level rendering and runtime
  services without taking ownership of those lower-level services.

## Dependency boundary

Level 3 may depend on Levels 1 and 2. Levels 1 and 2 must not depend on Level 3.
Higher levels may depend on Level 3, but circular dependencies are forbidden.

Project identity, asset ingestion, asset registries, and project/content
management remain owned by Level 2. Generic rendering backends, graphics-device
abstractions, memory, jobs, events, and diagnostics remain owned by their
respective lower-level infrastructure modules. Level 3 consumes those services
through explicit interfaces.

## Implementation status

This directory establishes the architectural boundary and its documented
responsibilities. It does not imply that the systems listed in the scope have
already been migrated, implemented, integrated, or verified. Concrete modules
and build targets should be added here as their ownership and dependencies are
established.
