# Project Management System

## نظام إدارة المشاريع

This directory is the single authoritative home for GPlatform's project-management implementation.

It owns:
- Project creation, opening, closing, identity, manifest, settings and persistence.
- Project documents, recovery and autosave.
- Project creation, documents, recovery and persistence. Media Library is owned exclusively by the sibling `MediaLibrary` module; durable asset-reference resolution is owned by the dedicated `AssetReferenceResolution` module.
- The corresponding project tests.

The Asset Registry and Asset Import Pipeline are independent Level 2 systems with their own authoritative directories. This module consumes their public APIs where required.

The Scene runtime and general-purpose audio subsystems remain separate engine systems; this module consumes their public APIs where required. Distributable project packaging, cooking, and export are owned exclusively by `Levels/Level_6_Game_Runtime_and_Execution/GamePackagingAndCooker/`.

The independent video-editing Timeline Engine is owned exclusively by `Levels/Level_8_Video_Editing_Studio/TimelineEngine/`. This module owns only project management and its project-specific tests.

Build orchestration remains registered by the repository's top-level CMake files.

## Durable ProjectDocument file transactions

`ProjectDocument::Save()` now coordinates its actual project-owned file set through `ProjectFileTransactionStore`:

- the selected Timeline document and its legacy `.bak` sidecar;
- the project manifest and its `.bak` sidecar;
- the authoritative `.gplatform-assets` AssetRegistry index.

ProjectDocument first refreshes AssetRegistry so the authoritative project namespace and generation are known. That refresh is the Registry's own single-file atomic index update. The coordinated Timeline/manifest save then assigns a transaction GUID, records that Registry identity and generation, and stages verified pre-images of the refreshed index plus the Timeline, manifest and backup sidecars under `.gplatform/transactions/preparing`. It hashes them with SHA-256, writes and flushes a PREPARED journal, then atomically promotes that staging directory to `current` before changing the Timeline or manifest. A process interruption while staging cannot leave a half-created active journal.

After Timeline serialization, AssetRegistry scanning and manifest persistence all succeed, post-images are copied and hashed and the COMMITTED state is flushed. A committed journal is retained as `.gplatform/transactions/last`. If project opening finds an active PREPARED journal, it restores the pre-images before loading the manifest, Timeline or Registry. A committed journal left in the active slot is promoted to the undo slot during recovery.

`ProjectDocument::UndoLastSave()` verifies that every current file still matches the transaction's recorded post-image before restoring the pre-images. Its UNDOING state is journaled before restoration, so an interrupted Undo is completed by the next project recovery. Undo is rejected if any coordinated file has been changed externally.

This protocol provides crash-recoverable coordinated replacement, not a claim that multiple filesystem paths are natively atomic. The journal and backups live inside the project under `.gplatform/transactions`; retain this directory with the project if post-restart Undo is required.

## Durable AssetReference rebinding across Scene and Timeline

The canonical `Project::AssetReference` value now lives in `include/GPlatform/Project/AssetReference.hpp` and is shared by AssetRegistry/Resolver, Scene components and Timeline clips. Scene model, material, texture and audio-source components retain their legacy GUID fields for runtime/source compatibility while carrying the complete reference metadata. Timeline clips likewise retain `assetId` and keep it synchronized with their durable reference.

Scene schema v9 writes typed `ASSET_REFERENCE` records containing GUID, expected asset type, project-relative last-known path, SHA-256 and Registry ProjectId. Timeline binary schema v5 stores the same identity fields per clip. Older Scene schemas and Timeline versions remain readable; GUID-only records are upgraded in memory when a rebind operation collects them.

`ProjectDocument::RebindAssetReferences()` is the integrated operation. It refreshes the authoritative AssetRegistry, collects references from the supplied Scene objects and Timeline clips, builds one `RebindPlan` against one Registry snapshot, and refuses unresolved references unless the caller explicitly enables partial rebinding. The plan is applied to the actual component/clip owners, then every affected Scene file and the Timeline file is saved under one `ProjectFileTransactionStore` journal. A failed save restores the in-memory references and the disk pre-images.

`ProjectDocument::UndoLastAssetRebind()` requires the exact Timeline and Scene file set that participated in the last transaction. It restores the durable pre-images only when their committed post-image hashes still match, then reloads the restored documents. This supports Undo after application restart and prevents accidentally undoing an unrelated ProjectDocument transaction.

`RebindAllProjectAssetReferences()` discovers project-owned `.gscene` files recursively, skips the AssetRegistry asset directory and internal `.gplatform`/`.git` directories, does not follow directory symlinks, canonicalizes each result, and loads every discovered Scene before building the shared plan. `UndoLastProjectAssetRebind()` repeats discovery so the caller does not need to maintain a Scene path list across restarts. The explicit-list APIs remain available when a caller intentionally wants a bounded subset.

The coordinated transaction journal now supports up to 4096 files (4095 Scene documents plus one Timeline), replacing the former 64-file ceiling. `RebindAssetReferences()` accepts an optional `afterDocumentSaved` observer; returning false injects a controlled failure after the selected document has actually been written, allowing rollback behavior to be tested deterministically. Requiring existing regular files ensures post-restart Undo can reload every restored document. Scene and Timeline paths are canonicalized and must remain inside the project root. AssetRegistry remains the only owner of the asset index; this workflow stores references in their owning Scene/Timeline documents and does not create a parallel asset database.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.


## Project creation and startup-open validation

`ProjectManager::Create()` now stages a complete project tree in a unique sibling directory. It creates the Assets, Scenes and Timelines directories, writes the versioned manifest, serializes the startup Scene and Timeline through their owning public serializers, then reads all three documents back before publishing the directory. A non-empty destination is rejected without merging or overwriting user files. An existing empty destination is displaced only for the final directory publication; a failed publication attempts to restore it. The active manager state is updated only after publication succeeds.

`ProjectManager::Open()` now validates the canonical project root and resolves the startup Scene, asset directory and startup Timeline to canonical filesystem paths. Resolved references must remain within the project root; the asset path must be a directory and both startup documents must be regular files that parse successfully. A failed candidate open leaves the active manager unchanged.

Manifest loading is bounded to 1 MiB, rejects duplicate and unknown fields, validates the GUID shape and required schema fields, and preserves the caller's output object on failure. Serialization validates identity and project-relative references before writing. Version 1 remains readable with the legacy default startup Scene; version 2 requires its complete declared path fields.

The focused integration fixture now checks rejection of non-empty project destinations, duplicate/unknown manifest keys, and missing startup Scene/Timeline references. These are source-level additions; execute the Windows/MSVC test target before treating them as runtime-verified. The creation protocol stages and validates before publication, but it is not a claim of power-loss durability for every directory metadata operation on every filesystem.
