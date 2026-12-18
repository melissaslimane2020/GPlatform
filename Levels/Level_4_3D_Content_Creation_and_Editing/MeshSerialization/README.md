# Mesh Serialization — System 41

## Sole ownership

This directory is the only authoritative implementation of GPlatform mesh serialization and persistence. Public declarations, binary-format implementation, build integration, tests, and documentation are owned here. No serializer implementation or duplicate serializer header is retained in Mesh Editing, Primitive Factory, or another module.

## Public API

- GPlatform/Modeling/Geometry/MeshSerializer.hpp — MeshSerializer::Save and MeshSerializer::Load for the native .gpmesh format.

## Current format and compatibility

- New saves use **GPMESH v2** (GPMESH2 followed by NUL), with fixed-width little-endian integers, IEEE-754 binary32 float bit patterns, an explicit payload byte length, and CRC-32/ISO-HDLC over the payload.
- Loads accept GPMESH v2 and the legacy **GPMESH v1** representation. V1 is host-native endian; migration is supported only on little-endian hosts, matching the legacy format's original byte representation.
- Loading v1 reconstructs a validated in-memory mesh. Saving that mesh writes v2. Migration is therefore an explicit load-then-save operation; the source file is never modified by Load.
- Unsupported versions, malformed sizes, trailing payload bytes, checksum mismatches, invalid topology, and resource-limit violations are rejected.
- V2 has a strict format contract. Unknown future versions are rejected; forward-version compatibility is not claimed.

## Persisted and derived data

The file stores the mesh name, vertex positions and vertex normals, and polygon face vertex indices. Edges, triangulated indices, and face normals are derived and rebuilt during loading. Editor selection state and selection mode are intentionally not persisted.

The loader restores stored vertex normals after rebuilding derived topology, so custom finite vertex normals are not silently replaced by recalculated normals.

## Integrity, limits, and failure behavior

- Maximum file size: 512 MiB.
- Maximum decoded-memory budget: 512 MiB, including bounded estimates for topology reconstruction.
- Maximum name size: 4 KiB.
- Maximum vertex count and face count: 10,000,000 each.
- Maximum polygon size: 65,536 vertices; aggregate polygon indices: 10,000,000; triangulated indices: 30,000,000.
- Counts and remaining input bytes are checked before allocation; face indices, finite vertex data, and reconstructed topology are validated.
- V2 CRC-32 detects accidental corruption. It is not a cryptographic authenticity mechanism.
- Save writes a sibling temporary file, flushes and closes it, then replaces the destination with a platform atomic rename primitive. A failed validation, write, close, or replacement does not intentionally truncate the previous destination.
- Load builds and validates a temporary Mesh, then replaces the caller's object only after complete success.

See FORMAT_AND_COMPATIBILITY.md for the byte-level contract and migration policy.

## Module layout

- include/ — sole public serializer header.
- src/ — sole serializer implementation.
- tests/ — dedicated persistence, corruption, compatibility, migration, and round-trip tests.
- CMakeLists.txt — standalone target, installation, and test registration.

## Integration

The module consumes the canonical mesh model from GPlatform::PrimitiveFactory and exports GPlatform::MeshSerialization. Editors and asset workflows are clients; they must not maintain their own serializer implementation.

This module does not initiate builds, tests, runtime checks, or GitHub Actions workflows.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within Levels/, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
