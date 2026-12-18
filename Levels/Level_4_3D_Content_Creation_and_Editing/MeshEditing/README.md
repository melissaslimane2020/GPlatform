# Mesh Editing — System 39

MeshEditing owns the renderer-independent editable mesh model through GeometryCore.

- Vertices, edges, faces, triangle indices, structural validation, topology rebuilding, and normal recalculation.
- Vertex/edge/face selection and selected-component transforms, including overlapping component expansion without duplicate vertex transforms.
- Primitive creation is owned by sibling [Primitive Factory — System 38](../PrimitiveFactory/README.md), which consumes GeometryCore and returns its Mesh type.
- Extrude, inset, bevel, and loop-cut algorithms are owned by sibling [Mesh Operations — System 40](../MeshOperations/README.md); operation tests cover sequential nested edits and failure preservation.
- Undo/redo, serialization, and higher-level editing workflows remain owned by their dedicated sibling systems.

GeometryCore exports GPlatform::GeometryCore. PrimitiveFactory links this target; GeometryCore does not link back to PrimitiveFactory. This preserves a single implementation owner and an acyclic dependency graph. The viewport is an integration client, not a duplicate mesh owner.

The current integrity validator checks finite data, face/index validity, duplicate faces, derived-edge consistency, manifold edge incidence, shared-edge winding, triangulation consistency, and selection validity. It does not yet diagnose geometric self-intersections, repair topology, or provide stable element IDs/remapping. These remain explicit future capabilities rather than implied guarantees.
