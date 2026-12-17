# Differential Scene Snapshots

`DifferentialSceneSnapshots/include/GPlatform/Scene/DifferentialSceneSnapshotSystem.hpp` stores immutable, entity-granular scene snapshot chains on top of the world's change journal and the registered `WorldSerializer` codecs.

## Capture contract

- The first capture for a scene is a baseline delta from world cursor zero. It records the entities and components that existed at that point.
- Later captures read only journal records after the prior capture cursor. Multiple mutations to one entity are coalesced by `IncrementalWorldSerializer`; deletions are represented as tombstones.
- Each snapshot records a stable ID, scene ID, parent snapshot ID, source change cursor, changed/deleted entity counts, payload size, and an FNV-1a integrity checksum.
- A capture is published only after the entire delta has been encoded successfully. If durable storage has been opened, the file is flushed and renamed into its final same-directory name before the in-memory chain advances. The source scene is not mutated.
- A source World identity change or backwards cursor is rejected. Call `ClearHistory(sceneId)` before starting a new chain for a replaced World.

## Reconstruction contract

- `Restore` locates the requested snapshot and walks its parent links to the baseline.
- Every delta checksum and cursor is checked before replay. The deltas are applied in order to a separate staging World.
- The reconstructed hierarchy is validated before the destination is replaced. A failed decode, missing parent, checksum mismatch, or invalid hierarchy leaves the destination scene untouched.
- Successful restore preserves the destination World's EventBus, replaces its World, and marks the Scene dirty.
- `RemoveLeaf` only removes the newest snapshot, preventing removal of a delta still required by descendants. `ClearHistory` intentionally drops the complete chain.

## Durable storage (format version 1)

The default constructor remains transient/in-memory. Call OpenStorage before the first Capture to enable file persistence. The method refuses to replace non-empty transient histories, avoiding silent loss:

```cpp
DifferentialSceneSnapshotSystem snapshots(serializer);
std::string storageError;
if (!snapshots.OpenStorage("Project/SnapshotHistory", &storageError))
    throw std::runtime_error(storageError);

const auto durable = snapshots.Capture(scene, "checkpoint-001");
if (!durable) throw std::runtime_error(durable.error);

DifferentialSceneSnapshotSystem reopened(serializer);
if (!reopened.OpenStorage("Project/SnapshotHistory", &storageError))
    throw std::runtime_error(storageError);
```

Each .gssnap file contains GPSSNAP1 magic, format version, scene/snapshot/parent IDs, source cursor, FNV-1a checksum, changed/deleted entity counts, payload length, baseline flag, and delta bytes. Integer fields are little-endian. The reader validates version, metadata lengths, exact file length, payload budget, and checksum before publishing recovered history. The payload ceiling is 256 MiB; scene and snapshot IDs are limited to 60 UTF-8 bytes so encoded filenames remain portable.

Capture writes to a unique .tmp sibling, flushes and closes it, then renames it to the immutable .gssnap name. Recovery treats malformed or corrupt .gssnap files as a failed open and does not partially replace in-memory histories. Abandoned .tmp files and deletion tombstones are removed during recovery. RemoveLeaf and ClearHistory stage durable files out of the committed namespace before removing history.

This implementation does not yet promise power-loss durability: it does not call OS-specific file and directory synchronization primitives. It also has no cross-process writer lock, transactional catalog/manifest, schema fingerprint/migration registry, cryptographic hash, or MAC/signature. FNV-1a detects accidental changes only and is not tamper protection. Histories remain linear. Reopened histories can be restored but cannot be appended to because the runtime World journal identity/cursor is not persisted or re-established. A coarse per-facade mutex serializes Capture, Restore, listing, and storage I/O; the supplied WorldSerializer must outlive the facade.

## Codec registration

The snapshot system uses the exact component schemas registered in the supplied `WorldSerializer`. Register every persistent component type used by the scene before capturing or restoring. Unregistered component schemas are rejected by the serializer; the system does not silently omit them. `RegisterCoreComponents()` currently registers the portable Transform codec only.

## Example

```cpp
WorldSerializer serializer;
serializer.RegisterCoreComponents();
// Register project-specific component codecs here.

DifferentialSceneSnapshotSystem snapshots(serializer);
const auto first = snapshots.Capture(scene, "baseline");
if (!first) throw std::runtime_error(first.error);

// Mutate scene.world through APIs that append WorldChangeRecords.
const auto second = snapshots.Capture(scene, "after-lighting-edit");
if (!second) throw std::runtime_error(second.error);

std::string error;
if (!snapshots.Restore(scene, "baseline", &error))
    throw std::runtime_error(error);
```

## Limits and verification

Keep the `WorldSerializer` alive for at least as long as the snapshot system and keep codec registrations stable for the chain's lifetime. Component mutations must pass through World APIs that record changes (for example, `UpdateComponent` or `MarkComponentChanged<T>`); mutating a component through a raw mutable pointer without marking it changed cannot be detected by the journal.

`GPlatform.DifferentialSceneSnapshots` covers baseline capture, entity-only subsequent deltas, hierarchy reconstruction, tombstone deletion, history listing, leaf-retention rules, failure isolation, durable reopen/restore, and corruption rejection. These tests were added to the existing test source without creating a duplicate CTest registration. A Windows/MSVC build and test execution are not claimed until actually run on that toolchain.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
