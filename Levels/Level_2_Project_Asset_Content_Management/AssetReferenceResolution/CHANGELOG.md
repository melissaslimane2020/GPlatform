## [Unreleased]

- Moved the canonical `AssetReference`, `AssetType`, `ProjectId` and `RegistryNamespace` value contracts into the shared public header `include/GPlatform/Project/AssetReference.hpp`; AssetRegistry and the resolver consume the same definitions.
- Added durable `AssetReference` metadata to Scene model/material/texture/audio-source components and Timeline clips while retaining legacy GUID fields.
- Added Scene schema v9 `ASSET_REFERENCE` records and Timeline binary schema v5 reference payloads with backward-compatible reads of earlier versions.
- Added `ProjectDocument::RebindAssetReferences()`: one snapshot-based `RebindPlan` updates actual Scene/Timeline owners and commits all supplied files through `ProjectFileTransactionStore`.
- Added `ProjectDocument::UndoLastAssetRebind()` for post-restart Undo, including exact journal file-set validation before restoring backups.
- Added integration coverage for stale GUID recovery by path+SHA, Scene/Timeline round-trip persistence, project restart, and durable Undo.

# Changelog

## 1.1.0 — 2026-12-17
- Added conservative GUID-first resolution policy; an existing identity conflict is terminal by default.
- Added precise TypeMismatch, ContentMismatch, Missing, HashMalformed, HashUnavailable, InvalidRegistryContext and IoError outcomes.
- Added SHA-256 validation and case normalization.
- Validated canonical project/asset roots and enforced asset-root containment during resolution.
- Added policy, malformed digest, uppercase digest, type conflict and invalid-root tests.
- Added a move-only SecureAssetHandle and OpenResolvedAsset(): reject path-component reparse points, verify the opened handle's final path remains under the canonical asset root, hash the opened bytes, and retain the same handle for bounded reads.
- Added immutable Registry snapshots with generation and GUID/path/SHA-256 indexes; resolver batches use one snapshot instead of scanning all assets for every reference.
- Added tests for pinned-handle reads, rename exclusion while pinned, optional symlink escape rejection, snapshot lifetime and stable batch generations.
- Follow-up hardening: full Registry legacy API thread-safety and automatic project-wide Scene discovery. Durable rebinding currently operates on the Scene documents explicitly supplied by the caller.


## 1.0.0
- Established Asset Reference Resolution as a dedicated authoritative Level 2 module.
- Relocated the public API, implementation and tests into this directory.
- Updated build registration to compile and test the relocated files.
- Clarified ProjectManagement's ownership boundary.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
