# Mesh Editing — System 39

This is the sole authoritative directory for GPlatform Mesh Editing. The complete existing polygon-mesh editing foundation, its public API, implementation, operations, tests, and editor-modeling documentation have been relocated here. No duplicate implementation remains under PrimitiveFactory or elsewhere.

## Capabilities

- Vertex, edge, and face mesh topology; validation, edge rebuilding, triangulation, and normal recalculation.
- Single, additive, and select-all component selection.
- Translation, Euler rotation, and non-uniform scaling of selected components.
- Geometry snapshot undo/redo is owned exclusively by the sibling [Geometry Undo/Redo — System 42](../GeometryUndoRedo/README.md) module.
- Mesh operations are owned exclusively by System 40 in the sibling MeshOperations module.
- Existing primitive creation implementation is retained as a nested dependency/component so that its mesh consumers continue to use this single mesh model.
- Existing D3D11 viewport remains an integration client; it does not own a separate mesh-editing implementation.

## Ownership

The sole authoritative module path is `Levels/Level_4_3D_Content_Creation_and_Editing/MeshEditing/`. All source, public headers, tests, and system documentation are inside this directory. The root build includes this module only through its top-level CMakeLists.txt.

This migration is a source-tree ownership change; no build, test, runtime, or visual validation is claimed. No GitHub Actions workflow is started by this change.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
