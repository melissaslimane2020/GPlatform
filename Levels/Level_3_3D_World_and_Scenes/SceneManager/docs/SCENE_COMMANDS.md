# Scene Commands

GPlatform currently includes a deterministic local command processor. It applies a deliberately small, explicit set of scene operations; it is not an LLM and does not yet interpret unrestricted game descriptions.

Enter one operation per line in **Describe Your Game**, then choose **Apply Instructions**.

## Supported operations

Create a cube entity:

```text
create cube
create a cube name=Player
add cube name=Floor
أنشئ مكعب
أضف مكعب
```

Create a generic entity (the current viewport represents renderable entities with the built-in cube mesh):

```text
create entity name=Enemy
create object name=CameraMarker
أنشئ كائن name=خصم
```

Move the currently selected entity (or the last entity created in the same submission):

```text
move x=2 y=0 z=-4
set position x=0 y=1.5 z=0
حرك x=1 y=0 z=2
```

Rotate and scale:

```text
rotate x=0 y=1.57 z=0
scale x=2 y=1 z=2
```

Rename and reset:

```text
rename name=MainCharacter
reset transform
```

Only axes explicitly supplied are changed. Rotation values are in radians. Scale values are multiplicative factors. The processor reports applied and rejected lines; unsupported instructions are not silently treated as successful.

## Current boundaries

- Commands operate on the active scene and its ECS entities.
- The Direct3D 11 viewport draws the active entities using their Transform position, rotation, and scale.
- The built-in geometry is currently a colored cube mesh; mesh import, materials, lights, cameras, terrain, animation, physics, and unrestricted natural-language game generation are not implemented by this command processor.
- The AI-provider integration is a later layer. It should translate user requests into validated scene commands rather than writing arbitrary project files.


## Deterministic entity target resolution

`EntityTargetResolver` resolves exactly one selector at a time: a live entity ID, an exact name (ASCII case-insensitive), a generation-checked `EntityHandle`, or the current selection handle. It returns explicit `NotFound`, `Ambiguous`, `StaleHandle`, and `InvalidRequest` outcomes. Duplicate names are never resolved by choosing the first entity, and a failed explicit selector never falls back to the current selection.

`SceneCommandProcessor::Apply` has an overload accepting `EntityTargetQuery`. It resolves the target before applying any command; unresolved or ambiguous targets are rejected without mutating the scene. The legacy ID overload also validates the entity against the live World before each command.

`tests/Core/EntityTargetResolutionTests.cpp` covers ID, exact-name, current-selection and stale-handle resolution, duplicate-name ambiguity, invalid multi-selector requests, and end-to-end command application/non-mutation on ambiguity.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.


## Command execution ordering, concurrency and cancellation

Command batches are preflighted as a whole, then executed in the stable topological order produced by the command dependency graph. Source order is retained for conflicting writes to the same transform channel and around entity creation/reset operations. Independent scene objects can proceed concurrently; calls targeting the same `Scene` are serialized through a bounded lock-stripe table so preflight, mutation, and rollback cannot interleave between processor calls.

The `Apply` overloads accept an optional pointer to an atomic cancellation flag. A caller may set the flag from another thread. The processor checks it between commands and immediately before commit. If observed, the active transaction rolls back created entities, the initial target state, and the original dirty flag. Cancellation after the final check is treated as arriving after the batch's commit point. This synchronization covers command-processor callers; direct concurrent mutation of the same `World` through unrelated APIs remains outside this contract.
