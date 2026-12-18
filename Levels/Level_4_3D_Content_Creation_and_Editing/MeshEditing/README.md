# Mesh Editing — System 39

This directory is the authoritative Level 4 ownership boundary for mesh editing.
The renderer-independent mesh core is implemented in the nested
`GeometryCore` module. That core also supplies Primitive Factory — System 38
through the standalone exported `GPlatform::PrimitiveFactory` target. These
capabilities share the canonical mesh model and implementation; they are not
duplicated in separate source trees or libraries.

## Capabilities

- Renderer-independent polygon mesh data: vertices, edges, faces, triangle
  indices, validation, topology rebuilding, and normal recalculation.
- Single, additive, and select-all component selection.
- Translation, Euler rotation, and non-uniform scaling of selected components.
- Primitive mesh creation through the nested [GeometryCore / Primitive Factory — System 38](GeometryCore/README.md) implementation.
- Geometry snapshot undo/redo is owned exclusively by the sibling [Geometry Undo/Redo — System 42](../GeometryUndoRedo/README.md) module.
- Mesh serialization is owned exclusively by the sibling [Mesh Serialization — System 41](../MeshSerialization/README.md) module.
- Mesh operations are owned by System 40 in the sibling MeshOperations module.
- The D3D11 viewport is an integration client; it does not own a separate mesh-editing or primitive-generation implementation.

## Ownership and build integration

The canonical mesh implementation and Primitive Factory source are located at
`Levels/Level_4_3D_Content_Creation_and_Editing/MeshEditing/GeometryCore/`.
The nested module exports `GPlatform::PrimitiveFactory`, and this directory
includes it through `add_subdirectory(GeometryCore)`. The root build includes
MeshEditing through its Level 4 path. The exported target is independently
linkable and installable, but its source ownership remains in GeometryCore.

No parallel `PrimitiveFactory/` directory, duplicate mesh model, or alternate
primitive generator is part of the architecture.

The source-tree layout and build declarations establish ownership and
integration; they do not by themselves prove a successful build, test run,
runtime behavior, or visual validation.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and its nested core must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
