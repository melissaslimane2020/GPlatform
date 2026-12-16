# World Persistence (System 33)

This is the sole authoritative home for GPlatform world persistence.

## Responsibilities
- Save and restore stable entity IDs, names, enabled state, supported component payloads, and parent/child hierarchy.
- Validate archive envelopes, schema versions, component records, hierarchy references, and integrity before replacing a live world.
- Reject unsupported component types rather than silently dropping data.
- Preserve the destination world when loading fails.
- Support full snapshots and incremental entity deltas, including deletions and consumer cursors.
- Exclude process-local handles, subscriptions, jobs, GPU resources, and system instances from persisted data.

## Layout
- `include/GPlatform/Scene/WorldPersistenceSystem.hpp`: public save/load boundary and events/results.
- `include/GPlatform/Scene/WorldSerializer.hpp`: versioned binary ECS archive and component codecs.
- `include/GPlatform/Scene/IncrementalWorldSerializer.hpp`: incremental snapshots and deltas.
- `include/GPlatform/Scene/SceneSerializer.hpp`: versioned scene snapshot file format.
- `include/GPlatform/Scene/SceneIntegrity.hpp`: file envelope and SHA-256 integrity.
- `include/GPlatform/Scene/SceneSchemaMigration.hpp`: schema migration registry.
- `src/Scene/SceneSerializer.cpp`: scene snapshot implementation.
- `tests/`: persistence and schema migration coverage.
- `docs/WORLD_PERSISTENCE.md`: runtime contract and codec documentation.

## Ownership
All persistence implementation files live here. Scene Manager may consume the public scene serializer API, but owns no duplicate implementation. ECS World and World Hierarchy remain dependencies, not duplicate persistence systems.

## Build and verification
The root CMake configuration registers this module's include path and source. Test targets remain registered at the root while test sources live here. This is a structural migration; no build, test, runtime validation, or GitHub Actions workflow is run.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
