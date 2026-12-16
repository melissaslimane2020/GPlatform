# Scene Manager (System 23)

## Authority

This directory is the single authoritative home of GPlatform's Scene Manager system. It owns scene creation, opening, activation, saving, save-as, reloading, closing, lifecycle transitions, serialization, dependencies, asynchronous scene saving. Asynchronous scene loading is owned exclusively by the sibling `AsyncSceneLoading/` module. Cross-scene entity reference semantics and implementation are owned exclusively by the sibling `SceneReferenceManagement/` module.

No parallel Scene Manager implementation is maintained elsewhere in the repository.

## Layout

- `include/GPlatform/Scene/`: public scene-management interfaces and supporting contracts.
- `src/Scene/`: Scene Manager and serializer implementations.
- `tests/`: tests dedicated to Scene Manager behavior and lifecycle subsystems.
- `docs/`: architecture and persistence documentation.

Command parsing, parameter extraction, and command validation are owned exclusively by `Levels/Level_11_Control_Commands_and_Automation/CommandParser/`. Scene Manager consumes typed command contracts but does not maintain a parallel parser implementation, parser tests, or parser documentation.

## Lifecycle contract

The lifecycle states are Empty, Creating, Loading, Active, Saving, Closing, and Failed. Synchronous scene operations validate candidate scenes before activation. Background parsing and owner-thread activation are delegated to `AsyncSceneLoading/`. Save operations delegate to the sibling TransactionalSceneSave/ module; transaction implementation, rollback policy, and transaction-specific tests are not owned here. Reload and close are explicit lifecycle operations. Lifecycle and activation events are published through the configured event bus.

## Ownership boundary

World/ECS implementation, world hierarchy, transform, rendering, profiling, foundation services, and external subsystem adapters remain owned by their respective systems. This directory contains the Scene Manager's own interfaces, implementations, tests, and documentation rather than copies of those systems. Scene and world transition orchestration is owned exclusively by the sibling `SceneWorldTransition/` module.


Scene instancing is owned exclusively by the sibling `SceneInstancing/` module. Scene Manager consumes its public API but does not own a copy of its implementation, tests, or documentation. Recovery-point creation, integrity validation, and recovery-point fallback/restoration are owned exclusively by the sibling `SceneRecovery/` module. Transactional file replacement and immediate previous-generation rollback are owned exclusively by the sibling `TransactionalSceneSave/` module. Differential scene snapshot capture, chain management, and reconstruction are owned exclusively by the sibling `DifferentialSceneSnapshots/` module.


Transactional command execution, including command-batch state capture, commit, rollback policy, and transaction-specific tests, is owned exclusively by `Levels/Level_11_Control_Commands_and_Automation/TransactionalCommandExecution/`. Scene Manager's command processor consumes that public contract; Scene Manager does not own a parallel transaction implementation or transaction-specific test suite.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
