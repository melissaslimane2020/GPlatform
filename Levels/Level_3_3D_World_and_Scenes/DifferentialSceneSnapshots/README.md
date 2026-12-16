# Differential Scene Snapshots (System 34)

## Authority

This directory is the only authoritative home of GPlatform's Differential Scene Snapshots system. All system-specific public interfaces, snapshot-chain implementation, tests, and documentation live here. No duplicate implementation, test suite, or dedicated documentation for this system may be maintained elsewhere in the repository.

## Responsibilities

- Capture an initial baseline for a scene.
- Capture subsequent changes as entity-granular deltas using the world's change journal.
- Represent entity deletions as tombstones and coalesce repeated changes through the incremental serializer.
- Maintain immutable, ordered snapshot chains with parent IDs, source cursors, payload sizes, and integrity checksums.
- Reconstruct any retained snapshot by replaying its baseline and subsequent deltas into a staging World.
- Validate checksums, cursor continuity, chain ancestry, and reconstructed hierarchy before replacing the destination scene.
- Preserve the live destination scene when reconstruction fails.
- Enforce safe leaf-only removal and explicit history clearing.

## Layout

- `include/GPlatform/Scene/DifferentialSceneSnapshotSystem.hpp`: public API and snapshot-chain implementation.
- `tests/DifferentialSceneSnapshotSystemTests.cpp`: baseline, differential capture, replay, deletion, retention, and failure-isolation tests.
- `docs/DIFFERENTIAL_SCENE_SNAPSHOTS.md`: behavioral contract, codec requirements, limits, and example.

## Dependencies and boundaries

This module consumes the public APIs of Scene Manager, World Persistence, ECS World, and World Hierarchy. Those dependencies remain authoritative in their own modules; this directory contains no copies of them. The system's ownership is limited to differential scene snapshot semantics and reconstruction.

## Persistence boundary

The current implementation stores snapshot chains in memory. It does not claim durable disk storage or cryptographic authentication. Persistent component types must be registered with the supplied `WorldSerializer`, and component mutations must be recorded by World APIs or explicitly marked changed.

## Verification

The test target is registered in the repository root CMake configuration and points to this module's test source. No build or test execution is claimed unless performed separately.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
