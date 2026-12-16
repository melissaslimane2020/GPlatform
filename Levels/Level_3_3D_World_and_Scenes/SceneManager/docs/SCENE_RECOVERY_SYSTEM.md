# Scene Recovery System

`include/GPlatform/Scene/SceneRecoverySystem.hpp` provides disk-backed scene checkpoints and validated fallback recovery.

## Operations

- `CreateCheckpoint(scene, scenePath)` writes a complete versioned `.gscene` snapshot into a sibling `.recovery` directory, reads it back through `SceneSerializer`, validates the hierarchy, then commits it under its final checkpoint name.
- `CheckpointFile(scenePath)` first loads the existing primary scene. It checkpoints only a readable, valid existing file; it is intended to run before overwriting a known-good scene file.
- `Recover(sceneManager, scenePath)` tries the primary scene first, then recovery checkpoints newest-first. Every candidate must deserialize, have a stable scene ID, and pass hierarchy validation before activation.
- Failed candidates are skipped. If none is valid, the current active scene is not replaced.
- Retention is bounded by the constructor argument (minimum one checkpoint); older checkpoints are pruned after a new checkpoint is committed.
- The result reports whether recovery succeeded, whether a backup rather than the primary file was used, the selected source path, the number of candidates checked, and any failure reason.

## Integration

Include the header and create a checkpoint before the editor overwrites an existing scene:

```cpp
SceneRecoverySystem recovery{5};
const auto checkpoint = recovery.CheckpointFile(sceneManager.GetCurrentPath());
if (!checkpoint)
{
    // Do not overwrite the only known-good scene; surface checkpoint.error.
}
else
{
    // Continue with the normal scene save operation.
}
```

On startup or after a load failure, call `Recover(sceneManager, intendedScenePath)`. It validates each candidate before using `SceneManager::ReplaceCurrentScene` or `ActivateLoadedScene`; a failed scan leaves the currently active scene untouched.

## Boundaries

This system provides validated versioned-file checkpoints and fallback selection. It does not claim byte-level repair of arbitrary corrupted files, recovery of unsaved in-memory edits after process termination, or cryptographic tamper detection. Checkpoints must be created while the scene is still readable, before the primary file is overwritten. Recovery is synchronous and should be invoked from the scene-owning/editor thread.

## Verification status

The implementation is header-only. A Windows/MSVC build and runtime test has not been run as part of this change; no successful build or runtime validation is claimed.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
