# Scene Manager (System 23)

## Authority

This directory is the single authoritative home of GPlatform's Scene Manager system. It owns scene creation, opening, activation, saving, save-as, reloading, closing, lifecycle transitions, serialization, recovery, dependencies, transitions, asynchronous save/load, and scene command operations. Cross-scene entity reference semantics and implementation are owned exclusively by the sibling `SceneReferenceManagement/` module.

No parallel Scene Manager implementation is maintained elsewhere in the repository.

## Layout

- `include/GPlatform/Scene/`: public scene-management interfaces and supporting contracts.
- `src/Scene/`: Scene Manager, serializer, and command processor implementations.
- `tests/`: tests dedicated to Scene Manager behavior and lifecycle subsystems.
- `docs/`: architecture, persistence, loading, recovery, transition, and command documentation.

## Lifecycle contract

The lifecycle states are Empty, Creating, Loading, Active, Saving, Closing, and Failed. Candidate scenes are loaded and validated before activation. Save operations use the transactional store; reload and close are explicit lifecycle operations. Lifecycle and activation events are published through the configured event bus.

## Ownership boundary

World/ECS implementation, world hierarchy, transform, rendering, profiling, foundation services, and external subsystem adapters remain owned by their respective systems. This directory contains the Scene Manager's own interfaces, implementations, tests, and documentation rather than copies of those systems.

## Migration note

Files were relocated without repairing external build-system references or unrelated source dependencies, as requested. No build or test execution is claimed.


Scene instancing is owned exclusively by the sibling `SceneInstancing/` module. Scene Manager consumes its public API but does not own a copy of its implementation, tests, or documentation.
