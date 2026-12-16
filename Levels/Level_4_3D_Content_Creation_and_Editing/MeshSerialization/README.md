# Mesh Serialization — System 41

## Sole ownership

This directory is the only authoritative implementation of GPlatform mesh serialization and persistence. Public declarations, binary-format implementation, build integration, tests, and documentation are owned here. No serializer implementation or duplicate serializer header is retained in Mesh Editing, Primitive Factory, or another module.

## Public API

- `GPlatform/Modeling/Geometry/MeshSerializer.hpp` — `MeshSerializer::Save` and `MeshSerializer::Load` for the native `.gpmesh` format.

## Current format and behavior

- Versioned binary format with the `GPMESH1` signature.
- Persists mesh name, vertex positions and normals, and polygon face vertex indices.
- Rebuilds derived edges and triangulated indices when loading.
- Enforces bounded name, vertex, face, and polygon-size inputs.
- Validates source topology before saving and validates reconstructed topology before replacing the destination mesh on load.
- Reports file, header, truncation, count, and topology failures through the optional error string.

The format is version 1 and stores scalar fields in the host's native binary representation; cross-endian portability and forward-version migration are not claimed.

## Module layout

- `include/` — sole public serializer header.
- `src/` — sole serializer implementation.
- `tests/` — dedicated persistence and round-trip tests.
- `CMakeLists.txt` — standalone target, installation, and test registration.

## Integration

The module consumes the canonical mesh model from `GPlatform::PrimitiveFactory` and exports `GPlatform::MeshSerialization`. Editors and asset workflows are clients; they must not maintain their own serializer implementation.

This migration does not initiate builds, tests, runtime checks, or GitHub Actions workflows.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
