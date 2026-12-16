# Transactional Scene Save System

TransactionalSceneStore.hpp provides the single transaction boundary used by synchronous SceneManager saves and asynchronous scene saves. Its implementation and tests live only in TransactionalSceneSave/.

## Save transaction

1. Save attempts are serialized within the process by a persistence mutex.
2. If a destination already exists, it must first deserialize successfully. An unreadable or corrupt primary is never overwritten by this API.
3. The previous committed file is copied to a unique sibling staging file, read back through SceneSerializer, and atomically promoted to .txn.bak using a same-volume write-through move.
4. The new scene is written by SceneSerializer, which writes a sibling temporary file and replaces the primary using MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH.
5. The new primary is read back and its scene identity is checked before the operation reports success.
6. If post-write validation fails, the verified .txn.bak generation is copied to a fresh sibling staging file and atomically restored. A first-time save with no previous primary removes the invalid new file.

The report exposes the destination, rollback path, whether a previous generation was preserved, whether the commit succeeded, whether rollback was verified, and the failure reason.

## Ownership and integration

- TransactionalSceneSave/ owns the transaction implementation, immediate rollback generation, report contract, tests, and this documentation.
- SceneManager::SaveCurrentScene and SaveCurrentSceneAs consume TransactionalSceneStore; SceneManager owns lifecycle and orchestration only.
- AsyncSceneSaver consumes the same store on its worker thread after its immutable scene snapshot has been created on the owner thread.
- SceneRecovery/ owns durable recovery checkpoints and recovery-point restoration. Its history is separate from the single immediate .txn.bak generation.

## Guarantees and boundaries

- A failed serializer write does not replace the primary because the serializer's own temporary-file replacement is atomic.
- The previous generation is preserved before the new write begins.
- A successful result means the new primary passed read-back deserialization and scene-ID validation.
- A rollback is reported as successful only after the restored file can be deserialized.
- The mutex coordinates writers in this process. It is not a cross-process file lock.
- The backup is a single previous-generation slot, not an unlimited history.
- Windows/MSVC durability semantics depend on the underlying filesystem and storage device honoring flush/write-through requests.

## Verification

GPlatform.TransactionalSceneStore is registered by this module when GPLATFORM_BUILD_TESTS=ON. The tests cover initial commit, replacement with a verified previous-generation backup, and preservation of the prior primary when a new scene fails serialization. No Windows build or runtime test is claimed by this migration alone.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
