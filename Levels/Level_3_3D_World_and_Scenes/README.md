# Level 3 — 3D World and Scenes

## Purpose

This level owns the representation and composition of GPlatform's three-dimensional worlds and scenes.

## Authoritative modules

- `ECSWorld/` is the sole authoritative home for Entity, Component, component pools, stable entity identity, ECS queries, ECS change notifications, and entity-target resolution. Its module README defines the ownership boundary.
- `EntityRelationshipManager/` is the sole authoritative home for typed entity-to-entity references, ownership and dependency graphs, relationship validation, graph queries, dependency ordering, and owned-subtree destruction. No relationship-manager implementation or tests are maintained elsewhere.
- `WorldHierarchy/` is the sole authoritative home for parent/child hierarchy operations, traversal, sibling ordering, subtree state/lifetime operations, and hierarchy validation. Its module README defines the ownership boundary; no hierarchy implementation or documentation is maintained elsewhere.
- `TransformSystem/` is the sole authoritative home for spatial transform ownership and transform-system implementation.
- `SceneManager/` is the sole authoritative home for scene lifecycle, synchronous scene operations, serialization, and scene command operations. It consumes the transactional save API but does not own its implementation. Recovery-point creation and recovery-point restoration are owned exclusively by `SceneRecovery/`.
- `TransactionalSceneSave/` is the sole authoritative home for transactional scene-file commits, preservation and validation of the previous committed generation, read-back validation of new generations, rollback on failed commits, transaction tests, and documentation. No transactional-save implementation, tests, or dedicated documentation are maintained elsewhere.
- `SceneRecovery/` is the sole authoritative home for durable on-disk recovery points, scene integrity validation, recovery-point fallback selection and restoration, recovery tests, and documentation. No Scene Recovery implementation, tests, or dedicated documentation are maintained elsewhere.
- `DifferentialSceneSnapshots/` is the sole authoritative home for baseline-plus-delta scene snapshots, snapshot-chain integrity, differential replay/reconstruction, retention rules, tests, and documentation. No differential scene snapshot implementation, tests, or dedicated documentation are maintained elsewhere.
- `AsyncSceneLoading/` is the sole authoritative home for background scene parsing and validation, load-request state, cancellation, progress, and owner-thread activation handoff. No asynchronous scene-loader implementation, tests, or dedicated documentation are maintained elsewhere.
- `SceneWorldTransition/` is the sole authoritative home for scene/world transition orchestration, transition phases, transition events, transition-specific tests, and documentation. No transition implementation or transition-specific documentation is maintained elsewhere.
- `SceneReferenceManagement/` is the sole authoritative home for strong and weak cross-scene entity references, endpoint validation, resolution, deletion protection, reference queries, and reference-specific tests/documentation.
- `SceneInstancing/` is the sole authoritative home for scene-template registration, independent scene cloning/instantiation, instance lifetime, tests, and documentation.
- `SystemScheduler/` is the sole authoritative home for world-update system registration, priority ordering, enable/disable, and deterministic execution.

## Scope

The level owns world and scene data models, scene composition, hierarchy, transforms, environment structure, scene loading and activation, runtime-facing scene state, and the ordering of world-update systems. Generic rendering backends, memory, jobs, events, and diagnostics remain owned by their infrastructure modules.

## Dependency boundary

Level 3 may depend on Levels 1 and 2. Levels 1 and 2 must not depend on Level 3. Higher levels may depend on Level 3; circular dependencies are forbidden.
