# Geometry Core — Mesh Data Model

This module owns the renderer-independent editable mesh representation.

- include/GPlatform/Modeling/Geometry/Mesh.hpp defines Vec3, vertices, edges, faces, Mesh, validation, topology rebuilding, normals, selection, transforms, and legacy primitive declarations.
- src/Mesh.cpp implements only mesh data-model and editing behavior.
- GPlatform::GeometryCore is independently linkable and installable.

Primitive algorithms and configurable creation are owned by the sibling [Primitive Factory — System 38](../../PrimitiveFactory/README.md), which links GeometryCore. GeometryCore never depends on PrimitiveFactory. This module has no rendering, scene, asset-storage, or editor-UI dependency.
