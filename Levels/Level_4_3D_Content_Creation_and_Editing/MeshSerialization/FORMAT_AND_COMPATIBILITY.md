# GPMESH binary format and compatibility policy

## Status

The writer emits GPMESH v2. The reader accepts v2 and the legacy v1 layout described below. A successful v1 load followed by Save migrates the asset to v2. Load never rewrites its input file.

## GPMESH v2 byte layout

All integer fields and float bit patterns are little-endian. Floats are IEEE-754 binary32.

| Offset | Field | Size | Meaning |
|---:|---|---:|---|
| 0 | Signature | 8 bytes | ASCII GPMESH2 followed by NUL |
| 8 | Version | u32 | Exactly 2 |
| 12 | Payload size | u64 | Number of payload bytes, excluding the 20-byte prefix and 4-byte checksum |
| 20 | Payload | variable | Fields described below |
| 20 + payload size | CRC-32 | u32 | CRC-32/ISO-HDLC of the payload only |

The file must end immediately after the checksum. The declared payload size must match the exact file length. No trailing or unknown payload bytes are accepted.

### Payload

1. Mesh name byte length (u32), then that many name bytes.
2. Vertex count (u32), then face count (u32).
3. Each vertex, in order: position x/y/z and normal x/y/z, each as one little-endian binary32 (24 bytes per vertex).
4. Each face, in order: polygon vertex count (u32), followed by that many vertex indices (u32 each).

The format persists only the mesh name, vertex positions, vertex normals, and polygon face indices. Face normals, unique edges, and triangulated indices are derived and rebuilt. Selection lists and selection mode are editor state and are not persisted.

## Legacy GPMESH v1

The v1 signature is GPMESH1 followed by NUL, then a host-native u32 version (1), host-native u32 name length, name bytes, host-native u32 vertex count, host-native u32 face count, vertex records (six host-native floats), then face records (host-native u32 count and indices).

V1 did not specify byte order or float representation. It can only be read where the host representation matches the original little-endian IEEE-754 layout. Big-endian hosts reject v1 rather than guessing. V1 has no checksum or declared payload length; it is bounded by the same total file, element, name, polygon, and decoded-memory limits as v2.

## Validation and resource limits

- Maximum file bytes: 512 MiB.
- Maximum decoded-memory budget: 512 MiB, including estimates for stored normals and topology reconstruction.
- Maximum name length: 4,096 bytes.
- Maximum vertices: 10,000,000.
- Maximum faces: 10,000,000.
- Maximum vertices per face: 65,536.
- Maximum aggregate polygon indices: 10,000,000.
- Maximum triangulated indices: 30,000,000.

The reader verifies the signature and version, payload length, checksum, all counts against remaining bytes before allocation, every face index against the vertex count, and the reconstructed Mesh invariants. It rejects NaN and infinity through the canonical Mesh validation contract. The destination Mesh is replaced only after complete validation.

CRC-32 is intended to detect accidental corruption. It does not authenticate a file against deliberate modification.

## Compatibility and migration policy

- The v2 writer is deterministic for identical mesh data and field order.
- The v2 reader accepts exactly version 2 and rejects unknown versions.
- The v1 reader is retained as a compatibility path for the documented legacy host representation.
- Migration is performed by loading a v1 file and saving the resulting Mesh. This writes a new v2 file through the normal transactional save path.
- No automatic in-place migration, unknown extension fields, or forward compatibility is claimed.
- A future format revision must use a new explicit version/signature and add fixtures plus migration and corruption tests before it becomes the writer format.

## Transactional persistence

Save serializes and validates the complete payload before touching the destination. It writes a sibling temporary file, flushes and closes it, then replaces the destination using an atomic same-volume replacement primitive (MoveFileExW with replace/write-through on Windows, or filesystem rename on POSIX). A failure before replacement leaves the prior destination untouched. The implementation does not claim power-loss durability beyond the guarantees of the platform replacement primitive and stream flush.
