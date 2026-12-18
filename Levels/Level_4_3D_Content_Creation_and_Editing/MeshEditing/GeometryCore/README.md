# Geometry Core — Mesh Data Model

This module owns the renderer-independent editable mesh representation.

- include/GPlatform/Modeling/Geometry/Mesh.hpp defines Vec3, vertices, edges, faces, Mesh, validation, topology rebuilding, normals, selection, and component transforms.
- src/Mesh.cpp implements only mesh data-model and editing behavior.
- GPlatform::GeometryCore is independently linkable and installable.

Mesh::Validate checks finite vertex/normal data, face index and degeneracy rules, duplicate faces, edge-to-face topology agreement, manifold edge incidence and shared-edge winding, triangle-index consistency, and selection index uniqueness/ranges. Open boundary edges are permitted. It does not claim to detect geometric self-intersections or provide repair diagnostics.

RebuildTopology safely skips malformed faces while rebuilding derived edges and triangle indices; it does not silently rewrite invalid source faces. RecalculateNormals skips unsafe faces and uses area-weighted accumulation. Call Validate after a mutation to determine whether the source mesh is structurally valid.

Primitive algorithms and configurable creation are owned by the sibling [Primitive Factory — System 38](../../PrimitiveFactory/README.md), which links GeometryCore. GeometryCore never depends on PrimitiveFactory. This module has no rendering, scene, asset-storage, or editor-UI dependency.

When GPLATFORM_BUILD_TESTS is enabled, GPlatform.MeshTopologyIntegrity exercises component selection/transforms, topology consistency, malformed inputs, winding, manifold incidence, and mesh integrity.
