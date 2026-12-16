# Primitive Factory — System 38

## Sole ownership

This directory is the single authoritative implementation of GPlatform's primitive mesh creation and its renderer-independent editable mesh foundation. No implementation, duplicate source, or alternate primitive generator is maintained elsewhere in the repository.

## Public API

- `GPlatform/Modeling/Geometry/Mesh.hpp` — mesh data model, topology validation/rebuild, normals, selection, transforms, `PrimitiveFactory`, and bounded undo/redo.
- `GPlatform/Modeling/Geometry/MeshOperations.hpp` — extrusion, inset, bevel, and loop-cut operations.
- `GPlatform/Modeling/Geometry/MeshSerializer.hpp` — native `.gpmesh` serialization.

`PrimitiveFactory` creates Cube, Plane, Circle, UV Sphere, Cylinder, Cone, Torus, and Capsule meshes. Segment and ring counts are bounded; generated topology and normals are rebuilt before return.

## Module layout

- `include/` — sole public headers.
- `src/` — sole implementation sources.
- `tests/` — dedicated primitive/mesh system tests.
- `docs/MODELING_STUDIO.md` — capabilities and known limitations.
- `CMakeLists.txt` — standalone module target, installation, and test registration.

## Integration

The editor and runtime consume the exported `GPlatform::PrimitiveFactory` target. The editor viewport is an integration client; it does not own or duplicate primitive generation or mesh operations. Level 2 owns asset registration/storage, Level 3 owns scene/world state, and Level 5 owns rendering infrastructure.

## Verification

When `GPLATFORM_BUILD_TESTS=ON`, the module registers `GPlatform.PrimitiveFactory`. This migration does not initiate builds, tests, workflows, or CI.
