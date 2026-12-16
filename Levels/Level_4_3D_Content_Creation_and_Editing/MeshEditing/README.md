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
