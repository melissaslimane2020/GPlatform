# Mesh Editing — System 39

MeshEditing owns the renderer-independent editable mesh model and operations through GeometryCore.

- Vertices, edges, faces, triangle indices, validation, topology rebuilding, and normal recalculation.
- Vertex/edge/face selection and selected-component transforms.
- Primitive creation is owned by sibling [Primitive Factory — System 38](../PrimitiveFactory/README.md), which consumes GeometryCore and returns its Mesh type.
- Undo/redo, serialization, and higher-level mesh operations remain owned by their dedicated sibling systems.

GeometryCore exports GPlatform::GeometryCore. PrimitiveFactory links this target; GeometryCore does not link back to PrimitiveFactory. This preserves a single implementation owner and an acyclic dependency graph. The viewport is an integration client, not a duplicate mesh owner.
