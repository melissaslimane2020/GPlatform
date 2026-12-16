# Differential Scene Snapshots

`DifferentialSceneSnapshots/include/GPlatform/Scene/DifferentialSceneSnapshotSystem.hpp` stores immutable, entity-granular scene snapshot chains on top of the world's change journal and the registered `WorldSerializer` codecs.

## Capture contract

- The first capture for a scene is a baseline delta from world cursor zero. It records the entities and components that existed at that point.
- Later captures read only journal records after the prior capture cursor. Multiple mutations to one entity are coalesced by `IncrementalWorldSerializer`; deletions are represented as tombstones.
- Each snapshot records a stable ID, scene ID, parent snapshot ID, source change cursor, changed/deleted entity counts, payload size, and an FNV-1a integrity checksum.
- A capture is published only after the entire delta has been encoded successfully. The source scene is not mutated.
- A source World identity change or backwards cursor is rejected. Call `ClearHistory(sceneId)` before starting a new chain for a replaced World.

## Reconstruction contract

- `Restore` locates the requested snapshot and walks its parent links to the baseline.
- Every delta checksum and cursor is checked before replay. The deltas are applied in order to a separate staging World.
- The reconstructed hierarchy is validated before the destination is replaced. A failed decode, missing parent, checksum mismatch, or invalid hierarchy leaves the destination scene untouched.
- Successful restore preserves the destination World's EventBus, replaces its World, and marks the Scene dirty.
- `RemoveLeaf` only removes the newest snapshot, preventing removal of a delta still required by descendants. `ClearHistory` intentionally drops the complete chain.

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

This implementation is an in-memory snapshot-chain manager; it does not claim disk durability or cryptographic authentication. Keep the `WorldSerializer` alive for at least as long as the snapshot system and keep codec registrations stable for the chain's lifetime. Component mutations must pass through World APIs that record changes (for example, `UpdateComponent` or `MarkComponentChanged<T>`); mutating a component through a raw mutable pointer without marking it changed cannot be detected by the journal.

`GPlatform.DifferentialSceneSnapshots` covers baseline capture, entity-only subsequent deltas, hierarchy reconstruction, tombstone deletion, history listing, leaf-retention rules, and failure isolation. A Windows/MSVC build and test execution are not claimed until actually run on that toolchain.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
