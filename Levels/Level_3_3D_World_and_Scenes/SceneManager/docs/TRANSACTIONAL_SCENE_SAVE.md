# Transactional Scene Save System

`GPlatform/Scene/TransactionalSceneStore.hpp` provides the transaction boundary used by synchronous SceneManager saves and the asynchronous scene saver.

## Save transaction

1. Serialize save attempts are serialized within the process by a persistence mutex.
2. If a destination already exists, it must first deserialize successfully. An unreadable or corrupt primary is never overwritten by this API.
3. The previous committed file is copied to a unique sibling staging file, read back through `SceneSerializer`, and atomically promoted to `.txn.bak` using a same-volume write-through move.
4. The new scene is written by `SceneSerializer`, which writes a sibling temporary file, appends and verifies its SHA-256 envelope on subsequent reads, and replaces the primary using `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH`.
5. The new primary is read back and its scene identity is checked before the operation reports success.
6. If post-write validation fails, the verified `.txn.bak` generation is copied to a fresh sibling staging file and atomically restored. A first-time save with no previous primary removes the invalid new file instead.

The report exposes the destination, rollback path, whether a previous generation was preserved, whether the commit succeeded, whether rollback was verified, and the failure reason.

## Integration

- `SceneManager::SaveCurrentScene` and `SaveCurrentSceneAs` use `TransactionalSceneStore`.
- `AsyncSceneSaver` uses the same store on its worker thread after its immutable scene snapshot has been created on the owner thread.
- Existing recovery checkpoints remain a separate retained recovery history; `.txn.bak` is the immediate previous committed generation used by this transaction.

## Guarantees and boundaries

- A failed serializer write does not replace the primary because the serializer's own temporary-file replacement is atomic.
- The previous generation is preserved before the new write begins.
- A successful result means the new primary passed read-back deserialization and scene-ID validation.
- A rollback is reported as successful only after the restored file can be deserialized.
- The mutex coordinates writers in this process. It is not a cross-process file lock.
- The backup is a single previous-generation slot, not an unlimited history. The scene recovery system remains responsible for bounded checkpoint history.
- Windows/MSVC durability semantics depend on the underlying filesystem and storage device honoring flush/write-through requests.

## Verification

`GPlatform.TransactionalSceneStore` covers initial commit, replacement with a verified previous-generation backup, read-back validation, and preservation of the prior primary when the new scene fails serialization. Build and run with `GPLATFORM_BUILD_TESTS=ON` on the supported Windows 10/11 x64 Visual Studio 2022 toolchain. No Windows build or runtime test is claimed by the source change alone.
