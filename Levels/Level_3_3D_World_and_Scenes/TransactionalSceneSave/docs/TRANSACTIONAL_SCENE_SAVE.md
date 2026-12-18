# Transactional Scene Save System

TransactionalSceneStore.hpp provides the single transaction boundary used by synchronous SceneManager saves and asynchronous scene saves. Its implementation, report contract, failure-injection seam, tests, and this documentation live only in TransactionalSceneSave/.

## Transaction stages and failure reporting

The report distinguishes the original transaction failure (`failureStage`) from a subsequent rollback failure (`rollbackStage`). A failure probe can deterministically fail immediately before any named operation; production callers omit the probe and execute the real serializer and filesystem operations.

The audited stages are:

1. Path validation.
2. Destination-directory creation.
3. Destination existence inspection.
4. Reading and validating the current primary before any overwrite.
5. Copying the current primary to a unique sibling staging file.
6. Reading and validating the staged backup, including matching its scene identity to the primary.
7. Atomically promoting the staged backup to `.txn.bak`.
8. Serializing and atomically writing the new scene.
9. Reading the committed file back.
10. Validating the committed scene identity.
11. Staging the rollback copy.
12. Atomically promoting the rollback copy to the primary destination.
13. Reading and verifying the restored primary, including matching the previous scene identity.
14. Removing an invalid destination after a failed first save.

A failure during stages 1-8 leaves the original primary untouched. Failures during committed read-back or identity validation initiate rollback. If rollback itself fails, its exact stage is reported independently and the verified `.txn.bak` is retained when available. A first-save failure removes the invalid new destination; cleanup failure is reported as a rollback failure rather than a successful rollback.

## Save transaction

1. Save attempts are serialized within the process by a persistence mutex.
2. If a destination already exists, it must first deserialize successfully. An unreadable or corrupt primary is never overwritten by this API.
3. The previous committed file is copied to a unique sibling staging file, read back through SceneSerializer, checked against the primary scene identity, and atomically promoted to `.txn.bak` using a same-volume write-through move.
4. The new scene is written by SceneSerializer, which writes a sibling temporary file and replaces the primary using `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH`.
5. The new primary is read back and its scene identity is checked before the operation reports success.
6. If post-write validation fails, the verified `.txn.bak` generation is copied to a fresh sibling staging file and atomically restored. The restored file must deserialize and match the previous scene identity. A first-time save with no previous primary removes the invalid new file.

## Ownership and integration

- TransactionalSceneSave/ owns the transaction implementation, immediate rollback generation, report contract, tests, and this documentation.
- SceneManager::SaveCurrentScene and SaveCurrentSceneAs consume TransactionalSceneStore; SceneManager owns lifecycle and orchestration only.
- AsyncSceneSaver consumes the same store on its worker thread after its immutable scene snapshot has been created on the owner thread.
- SceneRecovery/ owns durable recovery checkpoints and recovery-point restoration. Its history is separate from the single immediate `.txn.bak` generation.

## Guarantees and boundaries

- A failed serializer write does not replace the primary because the serializer's own temporary-file replacement is atomic.
- The previous generation is preserved before the new write begins.
- A successful result means the new primary passed read-back deserialization and scene-ID validation.
- A rollback is reported as successful only after the restored file can be deserialized and its identity matches the previous committed scene.
- The mutex coordinates writers in this process. It is not a cross-process file lock.
- The backup is a single previous-generation slot, not an unlimited history.
- Windows/MSVC durability semantics depend on the underlying filesystem and storage device honoring flush/write-through requests.
- The failure probe is a deterministic test seam, not a substitute for testing the native filesystem implementation on Windows.

## Verification

GPlatform.TransactionalSceneStore is registered by this module when GPLATFORM_BUILD_TESTS=ON. The dedicated test executable now exercises preflight failures, existing-primary read failure, backup copy/validation/promotion failures, scene write failure, committed read-back failure, committed identity-validation failure, rollback copy/promotion/verification failures, wrong-identity rollback rejection, and successful and failed first-save cleanup. It also verifies the primary and rollback file identities after each relevant failure. These tests require the project's Windows/MSVC build environment; a source update alone is not a claim that they have run.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
