# Level 4 — 3D Content Creation and Editing

## Purpose

This level owns the authoring tools and workflows used to create, modify, and
prepare three-dimensional content objects that are subsequently organized in
worlds and scenes.

## Scope

The level contains cohesive content-authoring systems, including:

- Primitive and procedural mesh/object creation, implemented by [Primitive Factory — System 38](MeshEditing/GeometryCore/README.md). Its canonical source module is nested under Mesh Editing and exports the standalone `GPlatform::PrimitiveFactory` build target; there is no separate `PrimitiveFactory/` directory.
- Editable geometry, mesh topology, and modeling operations, implemented by the shared mesh core under [Mesh Editing — System 39](MeshEditing/README.md).
- Geometry before/after snapshots and bounded undo/redo history, owned exclusively by [Geometry Undo/Redo — System 42](GeometryUndoRedo/README.md).
- Versioned mesh serialization and persistence, owned exclusively by [Mesh Serialization — System 41](MeshSerialization/README.md).
- Sculpting, deformation, and shape-editing workflows.
- Object-level construction tools, modifiers, and non-destructive editing.
- Mesh inspection, validation, optimization, and authoring-time previews.
- Content-authoring interactions and editor tools dedicated to creating or
  changing 3D objects.
- Packaging and handoff of authored objects to Level 2 asset/content workflows
  and placement/consumption by Level 3 world and scene systems.

## Ownership boundaries

Level 4 owns the authoring process and editable source representation of
created 3D content. Level 2 remains responsible for project identity, asset
registration, storage, import/export pipelines, and content lifecycle. Level 3
remains responsible for worlds, scenes, spatial composition, and runtime scene
state. Generic rendering, graphics-device, memory, job, event, and diagnostics
services remain in their lower-level infrastructure owners.

Level 4 may depend on Levels 1, 2, and 3 through explicit APIs. Levels 1–3 must
not depend on Level 4. Circular dependencies are forbidden.

## Implementation status

Primitive Factory (System 38) is implemented in
`MeshEditing/GeometryCore`: its public mesh and primitive API is declared in
`include/GPlatform/Modeling/Geometry/Mesh.hpp`, implemented in
`src/Mesh.cpp`, built and installed through the standalone
`GPlatform::PrimitiveFactory` target, and covered by
`GPlatform.PrimitiveFactory` tests. The implementation is intentionally
co-located with the renderer-independent mesh core; it is not a separate
top-level module directory.

Geometry Undo/Redo (System 42) and Mesh Serialization (System 41) have their
own canonical module directories and build targets. Other tools and workflows
listed in this level's scope must not be inferred to be implemented merely
because they are architectural responsibilities.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** each system's source and documentation must remain in its actual owning module under this level. A separately exported build target does not imply a separate source directory. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
