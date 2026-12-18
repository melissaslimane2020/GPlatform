# Differential Scene Snapshots (System 34)

## Authority

This directory is the only authoritative home of GPlatform's Differential Scene Snapshots system. All system-specific public interfaces, snapshot-chain implementation, tests, and documentation live here. No duplicate implementation, test suite, or dedicated documentation for this system may be maintained elsewhere in the repository.

## Responsibilities

- Capture an initial baseline for a scene.
- Capture subsequent changes as entity-granular deltas using the world's change journal.
- Represent entity deletions as tombstones and coalesce repeated changes through the incremental serializer.
- Maintain immutable, ordered snapshot chains with parent IDs, source cursors, payload sizes, and integrity checksums.
- Optionally publish each captured delta as a versioned `.gssnap` file and rebuild linear histories by scanning a storage directory on reopen.
- Reconstruct any retained snapshot by replaying its baseline and subsequent deltas into a staging World.
- Validate checksums, cursor continuity, chain ancestry, and reconstructed hierarchy before replacing the destination scene.
- Preserve the live destination scene when reconstruction fails.
- Enforce safe leaf-only removal and explicit history clearing.

## Layout

- `include/GPlatform/Scene/DifferentialSceneSnapshotSystem.hpp`: public API and snapshot-chain implementation.
- `tests/DifferentialSceneSnapshotSystemTests.cpp`: baseline, differential capture, replay, deletion, retention, failure isolation, durable reopen/restore, payload and parent-link corruption, missing intermediate-delta rejection, component schema-version incompatibility and migration, and durable deletion tests.
- `docs/DIFFERENTIAL_SCENE_SNAPSHOTS.md`: behavioral contract, codec requirements, limits, and example.
- `docs/SNAPSHOT_FILE_FORMAT.md`: version-1 durable envelope, bounds, publication, and recovery contract.

## Dependencies and boundaries

This module consumes the public APIs of Scene Manager, World Persistence, ECS World, and World Hierarchy. Those dependencies remain authoritative in their own modules; this directory contains no copies of them. The system's ownership is limited to differential scene snapshot semantics and reconstruction.

## Persistence boundary

The default constructor remains in-memory. Call `OpenStorage(directory, &error)` before the first capture to enable durable file publication and recover existing histories. The facade rejects a late storage open if transient snapshots already exist, rather than silently discarding them. With storage open, every successful `Capture` writes and flushes a temporary file, then publishes it by same-directory rename before the in-memory history advances. Reopening scans and verifies every committed `.gssnap` file; abandoned `.tmp` files are discarded. The current format is version 1, uses explicit little-endian fields, limits payloads to 256 MiB and stable IDs to 60 UTF-8 bytes, and retains FNV-1a only as a non-cryptographic corruption check.

Public history operations on one facade are serialized by a coarse mutex; storage I/O therefore blocks other operations on that instance. The supplied WorldSerializer must outlive the facade. This is a first durable-storage slice, not yet a crash-proof database: the implementation does not issue platform-specific file/directory fsync or FlushFileBuffers calls, has no multi-process writer lock or separate catalog transaction log, and has no schema fingerprint/migration registry. A reopened history is restore-only because a new process cannot safely infer continuation of the source World's runtime journal identity/cursor. Linear history only is supported; branch creation, checkpoints, retention quotas, compression, SHA-256/BLAKE3, and authenticated integrity remain unimplemented. Persistent component types must be registered with the supplied `WorldSerializer`, and component mutations must be recorded by World APIs or explicitly marked changed.

## Verification

The test target is registered in the repository root CMake configuration and points to this module's test source. No build or test execution is claimed unless performed separately.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
