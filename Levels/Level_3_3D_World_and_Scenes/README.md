# Level 3 — 3D World and Scenes

## Purpose

This level owns the representation and composition of GPlatform's three-dimensional worlds and scenes.

## Authoritative modules

- `ECSWorld/` is the sole authoritative home for Entity, Component, component pools, stable entity identity, ECS queries, and ECS change notifications. Its module README defines the ownership boundary.
- `WorldHierarchy/` is the sole authoritative home for parent/child hierarchy operations, traversal, sibling ordering, subtree state/lifetime operations, and hierarchy validation. Its module README defines the ownership boundary; no hierarchy implementation or documentation is maintained elsewhere.
- `TransformSystem/` is the sole authoritative home for spatial transform ownership and transform-system implementation.
- `SceneManager/` is the sole authoritative home for scene lifecycle, serialization, recovery, references, transitions, and scene command operations.
- `SystemScheduler/` is the sole authoritative home for world-update system registration, priority ordering, enable/disable, and deterministic execution.

## Scope

The level owns world and scene data models, scene composition, hierarchy, transforms, environment structure, scene loading and activation, transitions, runtime-facing scene state, and the ordering of world-update systems. Generic rendering backends, memory, jobs, events, and diagnostics remain owned by their infrastructure modules.

## Dependency boundary

Level 3 may depend on Levels 1 and 2. Levels 1 and 2 must not depend on Level 3. Higher levels may depend on Level 3; circular dependencies are forbidden.
