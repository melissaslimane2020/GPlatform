# Scene Instancing System

`include/GPlatform/Scene/SceneInstancingSystem.hpp` provides reusable scene templates and independently owned scene instances.

## Runtime behavior

- `RegisterTemplate` stores a deep snapshot of a source scene; later source edits do not mutate the registered template.
- `InstantiateTemplate` and `Instantiate` create a new Scene identity and a new ECS World for each instance.
- Entity IDs are remapped into the new World. Entity names, enabled state, copyable registered components, parent links, and sibling order are copied.
- The clone is validated with `WorldHierarchyManager` before it is published to the instance registry.
- Components that cannot be copied cause the whole candidate clone to be rejected. A partial instance is never registered.
- Each instance can be queried, modified, and destroyed independently. Removing a template does not invalidate instances already created from it.
- Created, destroyed, and failed operations publish typed events through the configured EventBus.
- `ReplaceTemplate` atomically replaces the stored template snapshot for future instances; existing instances remain unchanged.

## SceneManager integration

`SceneManager` exposes the instancing service directly through `RegisterSceneTemplate`, `ReplaceSceneTemplate`, `InstantiateSceneTemplate`, `InstantiateSceneCopy`, `GetSceneInstance`, and `DestroySceneInstance`. This keeps the active editing scene separate while allowing multiple scene instances to coexist. Its configured EventBus is also forwarded to the instance system.

Example:

```cpp
SceneManager scenes;
Scene& source = scenes.NewScene(L"Reusable Level");
const auto root = source.world.CreateEntity("Level Root");

std::string error;
if (!scenes.RegisterSceneTemplate("level-template", source, &error))
    throw std::runtime_error(error);

std::string instanceId;
if (!scenes.InstantiateSceneTemplate("level-template", instanceId, &error))
    throw std::runtime_error(error);

Scene* instance = scenes.GetSceneInstance(instanceId);
// Modify instance->world independently of source.world.
(void)root;
```

## Ownership and integration

The system owns all registered template snapshots and all instantiated Scene/World objects. It does not replace the active scene in `SceneManager`: callers can keep multiple instances alive concurrently and decide which one(s) to attach to runtime/editor systems. Call `SetEventBus` to route instance World and instancing events through the engine EventBus.

All operations are owner-thread operations. Runtime-only resources such as renderer handles, jobs, subscriptions, and external service objects are not duplicated by generic ECS component copying; resource-owning component types must provide an explicit clone policy before they can safely participate in instancing. Cross-entity references stored inside custom component payloads are copied byte-for-byte and require a type-specific remapping policy if they contain EntityIds.

## Verification

`GPlatform.SceneInstancing` tests template snapshot isolation, unique Scene/World identities, component and entity-state copying, hierarchy and sibling-order preservation, independent edits, independent destruction, template removal, and direct scene cloning. The test must be built and run with the supported Windows/MSVC toolchain; no build or runtime result is implied by adding the source.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
