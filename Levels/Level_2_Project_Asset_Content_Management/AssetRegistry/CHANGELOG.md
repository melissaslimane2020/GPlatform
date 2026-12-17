# Changelog

## Unreleased

- Hardened asset-root validation against absolute paths and parent traversal.
- Canonicalized scan and byte-load targets and excluded symbolic links from indexing.
- Reject persisted index records whose paths escape the configured asset directory.
- Fixed duplicate SHA-256 serialization in tombstone records.
- Added dedicated path-security regression coverage and registered it with the test suite.

## 1.1.0 — 2026-12-17
- Added generation-stamped immutable Registry snapshots with owned AssetRecord storage.
- Added GUID, normalized path and SHA-256 lookup indexes to each snapshot.
- Published successful Scan/Clear mutations under an exclusive lock; snapshot capture copies under a shared lock.
- Retained legacy reference-returning APIs for compatibility and documented their concurrency/lifetime limitations.


## 2026-12-16

- Established `AssetRegistry/` as the single authoritative module directory.
- Relocated the existing public header and implementation from the ProjectManagement subtree without changing their API or namespace.
- Documented persistent GUID, metadata, hashing, query, and shared-dependency ownership.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
