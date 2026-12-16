# Primitive Factory — System 38

## Sole ownership

This directory is the single authoritative implementation of GPlatform's primitive mesh creation and its renderer-independent editable mesh foundation. No implementation, duplicate source, or alternate primitive generator is maintained elsewhere in the repository.

## Public API

- `GPlatform/Modeling/Geometry/Mesh.hpp` — mesh data model, topology validation/rebuild, normals, selection, transforms, and `PrimitiveFactory`.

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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
