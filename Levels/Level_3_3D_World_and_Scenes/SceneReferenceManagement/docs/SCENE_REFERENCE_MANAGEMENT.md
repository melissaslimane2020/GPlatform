# Scene Reference Management

`include/GPlatform/Scene/SceneReferenceManager.hpp` provides stable cross-scene entity references. `SceneManager::GetSceneReferenceManager()` exposes the service and resolves scene IDs against the active scene and currently owned scene instances.

## Runtime behavior

- Each reference has its own stable ID, source scene/entity, target scene/entity, strength, and purpose label.
- Both endpoints are validated against live Worlds before a reference is accepted. Duplicate logical links and unresolved endpoints are rejected.
- References can cross from the active scene to an independently instantiated scene and between instances.
- Incoming/outgoing queries, lookup by reference ID, full validation, and stale-reference pruning are available.
- Strong incoming references block deletion through `CanDeleteTarget`; weak references do not. The caller must check this policy before destroying an entity, then explicitly remove or retain stale links as appropriate.
- The manager stores scene/entity identities rather than cached pointers. Every resolution consults SceneManager, so replacing an active scene or destroying an instance cannot leave dangling World or Entity pointers.
- Scene references are currently an in-memory editor/runtime registry. They are not yet included in the .gscene serialization format; persistence and automatic entity-destruction hooks remain separate integration work and are not claimed by this feature.

## Example

```cpp
auto& references = sceneManager.GetSceneReferenceManager();
std::string error;
if (!references.Add(activeScene.id, playerId, instanceId, targetId,
        SceneReferenceStrength::Strong, "mission-target", &error))
{
    // Inspect error; no partial reference was inserted.
}

std::vector<std::string> blockers;
if (!references.CanDeleteTarget(instanceId, targetId, &blockers))
{
    // A live strong reference still points to this target.
}
```

## Verification

`tests/SceneReferenceManagementTests.cpp` covers cross-scene resolution, endpoint validation, duplicate rejection, incoming/outgoing queries, strong-reference deletion protection, stale detection, pruning, and removal. The test target is registered as `GPlatform.SceneReferenceManagement`. No Windows/MSVC build or runtime result is claimed unless separately executed and verified.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
