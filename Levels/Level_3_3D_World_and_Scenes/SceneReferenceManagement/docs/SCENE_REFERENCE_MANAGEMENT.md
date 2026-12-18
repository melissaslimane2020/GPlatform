# Scene Reference Management

The public SceneReferenceManager API provides stable cross-scene entity references. The hosting scene system supplies a resolver from scene IDs to the currently owned World instances.

## Runtime behavior

- Each reference has its own stable ID, source scene/entity IDs, target scene/entity IDs, strength, purpose label, and captured EntityHandle values for both endpoints.
- Both endpoints must be live when a reference is added. Captured handles bind the record to the exact World identity and entity generation, preventing a replacement World or reused numeric entity ID from silently retargeting an old link.
- Duplicate logical links and unresolved endpoints are rejected.
- Incoming/outgoing queries, lookup by reference ID, full validation, and stale-reference pruning are available.
- A live strong source blocks deletion of the exact target instance through CanDeleteTarget; weak references never block. A stale source does not protect a target, and a stale target from a replaced World is not treated as the replacement entity.
- DestroyEntity validates and destroys using the captured live entity handle, then removes all inbound and outbound links touching the deleted entity. A failed or blocked deletion leaves the entity and references unchanged.
- SceneManager exposes the service through GetSceneReferenceManager and automatically removes both inbound and outbound links when an owned scene instance is destroyed or its active scene is replaced, reloaded, or closed. External scene owners must call RemoveAllForScene before permanently unregistering or destroying a scene.
- Direct World::DestroyEntity calls and scene destruction that bypass these managed cleanup methods can leave stale records. ValidateAll detects them and PruneUnresolved removes them.
- The manager stores no World or Entity pointers. Resolution always consults the injected resolver and validates the captured handles.

## Example

```cpp
SceneReferenceManager references;
references.SetWorldResolver(resolveWorld);
std::string error;
if (!references.Add(activeSceneId, playerId, instanceId, targetId,
        SceneReferenceStrength::Strong, "mission-target", &error))
{
    // Inspect error; no partial reference was inserted.
}

std::vector<std::string> blockers;
if (!references.CanDeleteTarget(instanceId, targetId, &blockers))
{
    // A live strong reference still points to this exact target instance.
}

// Before permanently unregistering a scene:
const std::size_t removed = references.RemoveAllForScene(instanceId);
```

## Verification

tests/SceneReferenceManagementTests.cpp covers cross-scene resolution, endpoint validation, strong and weak deletion semantics, inbound/outbound cleanup, scene cleanup, stale source and target handles after World replacement, same-World EntityId generation reuse, stale validation, and pruning. The test target is registered as GPlatform.SceneReferenceManagement in the root CMake configuration.

No Windows/MSVC build or runtime result is claimed unless separately executed and verified. This change has been source-reviewed but not built or executed in this environment.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within Levels/, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
