# Level 4 — 3D Content Creation and Editing

Level 4 owns 3D content authoring and editable source representations. Level 2 owns asset identity, registration, storage, and import/export; Level 3 owns worlds, scenes, and runtime scene state. Generic rendering and infrastructure remain with their lower-level owners.

## Systems

- Primitive and procedural mesh creation: [Primitive Factory — System 38](PrimitiveFactory/README.md).
- Editable mesh data and modeling operations: [Mesh Editing — System 39](MeshEditing/README.md).
- Mesh operations: [System 40](MeshOperations/README.md).
- Versioned mesh serialization: [System 41](MeshSerialization/README.md).
- Geometry undo/redo: [System 42](GeometryUndoRedo/README.md).

PrimitiveFactory has its own source directory, settings API, implementation, dedicated tests, and installable GPlatform::PrimitiveFactory target. It depends on GPlatform::GeometryCore, which owns the shared mesh model. The dependency is one-way; GeometryCore does not depend on PrimitiveFactory. Other authoring capabilities must not be inferred to exist merely because they are in the architectural scope.

Same-level dependencies must use public contracts and remain acyclic. Build declarations do not prove that a build or test has been executed; report only actual verification.
