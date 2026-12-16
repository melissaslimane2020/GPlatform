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
