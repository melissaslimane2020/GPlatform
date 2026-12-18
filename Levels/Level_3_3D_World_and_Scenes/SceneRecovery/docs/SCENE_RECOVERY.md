# Scene Recovery — System 35

## Purpose
Scene Recovery protects scenes against damaged or unreadable primary files by maintaining durable recovery points and restoring from the newest valid backup when necessary.

## Recovery-point lifecycle
1. Before a destructive scene operation, call `CreateRecoveryPoint` with the live World, stable scene ID/name, and configured backup directory.
2. The system validates the world before writing. Invalid worlds are not checkpointed.
3. The persistence serializer writes the versioned `.gscene` file using its atomic replacement behavior.
4. Retain multiple recovery points according to the application's storage policy; this system does not silently delete backups.

## Restore behavior
- `ValidateCheckpoint` parses and validates a candidate in an isolated staging World.
- `Recover` loads and validates a specified checkpoint, then replaces the destination only after validation succeeds.
- `RecoverWithFallback` tries the primary scene first, then regular (non-symlink) `.gscene` files ordered by modification time newest-first. Equal timestamps are resolved by ascending generic path, so filesystem directory iteration order cannot change the selected candidate.
- Each attempt is isolated. A corrupt candidate cannot partially modify the active World.
- The destination EventBus is preserved when the staged World is committed.
- Corrupt or invalid candidates are rejected and the next candidate is attempted; the result preserves the exact ordered list of attempted paths, including candidates rejected before a successful restore.
- If no candidate is valid, the active World remains unchanged and the result reports the failure and every attempted path.

## Validation coverage
Validation checks stable/non-zero unique entity IDs, non-empty entity names, finite transform values, non-zero finite scale, non-empty model/material/texture asset GUIDs, unique audio source IDs, valid audio parameters, supported actor kinds, and world hierarchy consistency.

## Storage and trust boundaries
Recovery points use the existing versioned scene serializer and registered component codecs. Components without supported persistent codecs are rejected by the persistence layer rather than silently omitted. Backup files are local recovery data, not cryptographically authenticated artifacts; deployments requiring tamper resistance must add an authenticated storage layer.

## Example
```cpp
GPlatform::Scene::SceneRecoverySystem recovery;
const auto saved = recovery.CreateRecoveryPoint(world, sceneId, sceneName, projectRecoveryDirectory);
if (!saved.success) { /* Do not perform the destructive operation. */ }
const auto restored = recovery.RecoverWithFallback(activeWorld, primaryScenePath, projectRecoveryDirectory);
if (!restored.success) { /* Keep the current world and report restored.error. */ }
```

## Guarantees
- No recovery candidate is applied before parsing and validation complete.
- A failed candidate leaves the destination unchanged.
- The first valid candidate wins: primary first, then newest backup; ties are resolved deterministically by path.
- Recovery attempts and the selected checkpoint are returned to the caller.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
