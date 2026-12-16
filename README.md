# GPlatform

GPlatform is a native Windows x64 game-studio foundation built with C++20, Win32, and CMake.

## Implemented editor foundation

- Create and open projects using a versioned `.gproj` manifest.
- Persist project identity, project name, start scene, and asset directory.
- Scan the project's Assets directory and persist stable GUIDs in `.gplatform-assets`.
- Create, open, and save scenes using the versioned `.gscene` format.
- Entity/component world with stable entity IDs, typed component pools, and Transform components.
- Native Win32 Hierarchy tree and editable Inspector for entity name and transform position.
- File and Entity menus for project, scene, and entity operations.

## Build

See [docs/BUILDING.md](docs/BUILDING.md). Requires Windows 10/11 x64, Visual Studio 2022 C++ workload, Windows SDK, and CMake 3.25+.

## Asynchronous logging

See [docs/ASYNC_LOGGING.md](docs/ASYNC_LOGGING.md) for the writer-thread architecture, bounded queue/backpressure policy, flush/shutdown guarantees, diagnostics, and focused test.

## Runtime plugins

See [docs/RUNTIME_PLUGINS.md](docs/RUNTIME_PLUGINS.md) for the native DLL ABI, host capabilities, lifecycle, safe-point rules, reload behavior, and integration test.

## Event middleware pipeline

See [docs/EVENT_MIDDLEWARE_PIPELINE.md](docs/EVENT_MIDDLEWARE_PIPELINE.md) for typed composable middleware stages, ordering, mutation, cancellation, failure policy, diagnostics, and focused tests.

## Scope

This is an actively developing editor foundation, not yet a complete game engine. Rendering, viewport, physics, audio, scripting, asset importers, and game packaging remain future work. No Windows build or runtime test is claimed until verified with MSVC on Windows.

## World streaming

See [docs/WORLD_STREAMING.md](docs/WORLD_STREAMING.md) for asynchronous region loading, ECS-safe commits, persistence-before-unload, scheduler integration, diagnostics, and provider requirements.

## World persistence

See [docs/WORLD_PERSISTENCE.md](docs/WORLD_PERSISTENCE.md) for staged world snapshots, atomic scene-file commits, hierarchy validation, strict component-codec coverage, and failure-safe restore behavior.

## World state synchronization

See [docs/WORLD_STATE_SYNCHRONIZATION.md](docs/WORLD_STATE_SYNCHRONIZATION.md) for the bounded cross-thread command queue, owner-thread ECS commits, optimistic version checks, immutable snapshots, scheduler integration, diagnostics, and concurrency tests.

## Asynchronous scene loading

See [docs/ASYNC_SCENE_LOADING.md](docs/ASYNC_SCENE_LOADING.md) for worker-thread scene parsing and validation, non-blocking owner-thread commits, cancellation, failure handling, progress reporting, and integration tests.
## Scene reference management\n\nSee [docs/SCENE_REFERENCE_MANAGEMENT.md](docs/SCENE_REFERENCE_MANAGEMENT.md) for validated cross-scene entity links, strong/weak reference semantics, deletion protection, stale-link detection, and reference cleanup.\n\n## Scene instancing

See [docs/SCENE_INSTANCING.md](docs/SCENE_INSTANCING.md) for deep scene-template snapshots, independent scene/world instances, entity/component cloning, hierarchy preservation, ownership boundaries, and integration tests.


## Scene recovery

See [docs/SCENE_RECOVERY_SYSTEM.md](docs/SCENE_RECOVERY_SYSTEM.md) for validated disk checkpoints, automatic pre-overwrite backups, bounded retention, and fallback recovery.

## Scene runtime synchronization

See [docs/SCENE_RUNTIME_SYNCHRONIZATION.md](docs/SCENE_RUNTIME_SYNCHRONIZATION.md) for the scheduler-integrated final scene synchronization stage, per-consumer world-change cursors, scene-generation invalidation, full resynchronization, retry behavior, and runtime integration boundaries.

## Differential scene snapshots

See [docs/DIFFERENTIAL_SCENE_SNAPSHOTS.md](docs/DIFFERENTIAL_SCENE_SNAPSHOTS.md) for baseline-plus-delta snapshot chains, integrity checks, staged reconstruction, tombstone deletion, and snapshot retention rules.


## Asset reference resolution

See [docs/ASSET_PIPELINE.md](docs/ASSET_PIPELINE.md) for durable asset reference validation, stale-reference recovery by verified content identity, safe rebinding, ambiguity handling, and regression test coverage.

## Transactional scene saves

See [docs/TRANSACTIONAL_SCENE_SAVE.md](docs/TRANSACTIONAL_SCENE_SAVE.md) for verified previous-generation backups, atomic commit, read-back validation, rollback behavior, synchronous/asynchronous save integration, and focused tests.

## Transactional command execution

See [docs/TRANSACTIONAL_COMMAND_EXECUTION.md](docs/TRANSACTIONAL_COMMAND_EXECUTION.md) for all-or-nothing command preflight, dependency-ordered execution, RAII rollback of target/entity mutations, and focused rollback tests.


## Conditional command execution

See [docs/CONDITIONAL_COMMAND_EXECUTION.md](docs/CONDITIONAL_COMMAND_EXECUTION.md) for IF / ELSEIF / ELSE / ENDIF blocks, typed boolean expressions, scene-state variables, and transactional branch execution.

## Command scheduling

See [System 105 — Command Scheduling](Levels/Level_11_Control_Commands_and_Automation/CommandScheduling/README.md) for deadline-based execution, repeat intervals, pause/resume, cancellation, owner-thread dispatch, and scheduler tests.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
