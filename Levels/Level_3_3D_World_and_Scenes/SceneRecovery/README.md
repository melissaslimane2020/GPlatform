# Scene Recovery (System 35)

## Authority
This directory is the only authoritative home of GPlatform's Scene Recovery system. Its public API, on-disk recovery-point creation, integrity validation, primary/backup selection, transactional restore implementation, tests, and documentation live here. No duplicate Scene Recovery implementation, tests, or dedicated documentation may be maintained elsewhere.

## Responsibilities
- Validate scene/world entity metadata, supported component values, asset references, transforms, audio parameters, actor kinds, and hierarchy invariants.
- Create durable recovery points on disk using the versioned scene persistence format.
- Create uniquely named recovery points in a configured backup directory.
- Validate a candidate recovery point without mutating the live world.
- Restore a valid primary scene transactionally.
- If the primary scene is missing, unreadable, corrupt, or invalid, try `.gscene` backups newest-first and restore the first valid candidate.
- Stage and validate every candidate before replacing the live world; preserve the live destination if all candidates fail.
- Preserve the destination event bus when committing a recovered world.
- Report the selected checkpoint, validation results, errors, and attempted candidates.

## Layout
- `include/GPlatform/Scene/SceneRecoverySystem.hpp`: public recovery and validation API.
- `tests/SceneRecoverySystemTests.cpp`: validation, disk checkpoint, transactional restore, corruption, and backup-fallback tests.
- `docs/SCENE_RECOVERY.md`: operational contract, storage layout, failure handling, and usage.

## Dependencies
Scene Recovery consumes the public persistence/serialization, ECS World, and World Hierarchy APIs. Those systems remain authoritative in their own modules; this directory contains no copies of their implementations.

## Ownership rule
Scene Manager owns scene lifecycle and orchestration. Scene Recovery exclusively owns recovery-point validation, backup selection, and restoration semantics. Differential snapshots remain owned by `DifferentialSceneSnapshots/`; they are not a substitute for durable disk recovery points.

## Verification
The root CMake test target points directly to this module's test source. No build or test execution is claimed unless performed separately.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
