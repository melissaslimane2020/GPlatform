# World Persistence System

`GPlatform/Scene/WorldPersistenceSystem.hpp` provides a strict snapshot/restore boundary for a live ECS `World`.

## Runtime contract

- `Save` captures stable entity IDs, names, enabled flags, supported component values, and parent/child relationships into a staging world before writing.
- The staging snapshot is committed through the existing versioned `SceneSerializer` format. That serializer writes a temporary file, flushes it, and replaces the destination with a write-through move, so an incomplete write does not replace the last committed snapshot.
- `Load` parses into a separate candidate world, validates the hierarchy, and replaces the destination only after the candidate is valid. A corrupt or unsupported snapshot leaves the live destination unchanged.
- Entity IDs are persistent. Runtime world IDs, entity generations, event subscriptions, scheduler callbacks, system instances, jobs, GPU handles, and other process-local resources are intentionally recreated and are not serialized.
- Components without a registered persistence codec are rejected before saving. They are never silently omitted.

## Component codec coverage

The current codec set delegates to `SceneSerializer` and includes:

- `TransformComponent`
- `ModelComponent`
- `MaterialComponent`
- `TextureComponent`
- `AudioSourceComponent`
- `ActorKindComponent`

Entity name/enabled state and the hierarchy graph are also persisted. Adding a new persistent component requires extending `SceneSerializer::Save/Load` and adding round-trip and invalid-data tests before adding that type to the supported codec set.

## Scene schema compatibility and recovery

The scene file header is `GPLATFORM_SCENE <version>`. The migration registry currently accepts versions 1 through 9 and rejects version 0 and versions newer than the runtime:

| Source version | Migration behavior |
| --- | --- |
| 1-4 | Compatibility pass-through |
| 5 | Adds the legacy audio display name and playback defaults |
| 6 | Adds the audio spatial-blend value |
| 7-8 | Compatibility pass-through |
| 9 | Current schema |

Migration runs on a staged record collection. A missing migration step or a failed built-in migration rejects the load without committing the candidate scene. Legacy versions predating integrity trailers remain eligible for migration; version 9 requires a verified SHA-256 trailer. New saves always emit the current schema and checksum.

Known records are parsed line-by-line and must contain exactly the fields defined by their schema. Trailing tokens, duplicate component records, invalid numeric values, unresolved hierarchy links, and malformed asset references reject the candidate. The destination `Scene` is assigned only after every record and parent relationship has passed validation.

Unknown component records are deliberately retained as opaque complete lines. This supports partial forward-compatible restoration: components understood by this runtime are restored, while unfamiliar component payloads remain attached to the scene and can be written back by a later save. This is not permission to ignore malformed records for known component types.

## Example
```cpp
WorldPersistenceSystem persistence;
const auto saved = persistence.Save(world, "main-world", L"Main World", snapshotPath);
if (!saved) {
    // Keep the live world running; inspect saved.error.
}

const auto restored = persistence.Load(world, snapshotPath);
if (!restored) {
    // The destination world remains unchanged.
}
```

## Verification

`GPlatform.WorldPersistence` covers round-trip restoration of entity IDs, enabled state, transforms, model references, actor classification, and hierarchy; rejection of unregistered component types; and preservation of the destination when a corrupt file is loaded. It also exercises v5-to-v9 audio migration, rollback after a failed legacy migration, rejection of known records with trailing fields without destination mutation, and partial forward-compatible restoration with verbatim retention of unknown component records.

The test target is registered under `GPLATFORM_BUILD_TESTS`. It has not been run on the required Windows/MSVC toolchain unless a separate verified build report says otherwise.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
