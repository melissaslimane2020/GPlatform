# Primitive Factory — System 38

## Canonical ownership and actual location

Primitive Factory is implemented as the nested `GeometryCore` module at
`Levels/Level_4_3D_Content_Creation_and_Editing/MeshEditing/GeometryCore/`.
This is its sole authoritative source and documentation location. There is no
separate `PrimitiveFactory/` directory.

The module exports the standalone, independently linkable and installable
CMake target `GPlatform::PrimitiveFactory`. A standalone build target does
not imply a separate source directory: the primitive factory and the
renderer-independent mesh core intentionally share this module and its mesh
model.

## Public API

- `include/GPlatform/Modeling/Geometry/Mesh.hpp` — `Mesh`, `Vec3`,
  topology and selection data, mesh validation/rebuilding, component
  transforms, and the `PrimitiveFactory` API.
- `src/Mesh.cpp` — mesh-core behavior and primitive mesh generation.

`PrimitiveFactory` creates Cube, Plane, Circle, UV Sphere, Cylinder, Cone,
Torus, and Capsule meshes. Segment and ring counts are bounded; generated
topology and normals are rebuilt before return.

## Module layout

- `include/` — public mesh and primitive factory API.
- `src/` — canonical mesh-core and primitive factory implementation.
- `tests/` — dedicated primitive factory and mesh-core tests.
- `CMakeLists.txt` — standalone exported target, installation, and test registration.

## Integration

The editor and runtime consume the exported `GPlatform::PrimitiveFactory`
target. The parent [Mesh Editing — System 39](../README.md) directory is the
Level 4 ownership boundary for mesh editing; GeometryCore supplies its shared
renderer-independent mesh model and primitive creation implementation.
Geometry Undo/Redo — System 42 consumes the canonical mesh model through this
target. The editor viewport is an integration client; it does not own or
duplicate primitive generation. Level 2 owns asset registration/storage,
Level 3 owns scene/world state, and Level 5 owns rendering infrastructure.

## Verification

When `GPLATFORM_BUILD_TESTS=ON`, the module registers
`GPlatform.PrimitiveFactory`. The test covers the supported primitive
generators, basic topology and index validity, mesh selection/transforms, and
invalid mesh rejection. Undo/redo behavior is tested by its owning
`GPlatform.GeometryUndoRedo` module, not by this target's tests.

Source ownership and CMake registration are documented here; they do not
constitute a claim that a build or test run has been executed.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** Primitive Factory source and documentation live in this nested GeometryCore module. Its exported target is standalone; its source directory is not. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
