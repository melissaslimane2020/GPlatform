# Differential Scene Snapshot File Format

## Status

Version 1 is implemented by the owning DifferentialSceneSnapshotSystem. This document describes the bytes currently written by the implementation, not a promise of compatibility with future versions.

## File naming

A committed record uses the .gssnap extension. The filename is the lowercase hexadecimal encoding of the UTF-8 bytes of sceneId, followed by a dot, followed by the lowercase hexadecimal encoding of snapshotId. Both IDs are limited to 60 bytes. Temporary publication files use the .tmp extension and are not committed records.

## Binary envelope

All integer fields are unsigned little-endian. Strings are encoded as a 32-bit byte length followed by exactly that many UTF-8 bytes.

| Order | Field | Encoding |
|---|---|---|
| 1 | Magic | 8 bytes: GPSSNAP1 |
| 2 | Format version | u32, currently 1 |
| 3 | Scene ID | length-prefixed string |
| 4 | Snapshot ID | length-prefixed string |
| 5 | Parent snapshot ID | length-prefixed string, empty for baseline |
| 6 | Source cursor | u64 |
| 7 | Payload checksum | u64 FNV-1a |
| 8 | Changed entity count | u64 |
| 9 | Deleted entity count | u64 |
| 10 | Payload byte count | u64 |
| 11 | Baseline flag | u8, only 0 or 1 |
| 12 | Delta payload | exactly payload byte count bytes |

## Reader limits and validation

- Each metadata string is limited to 4096 bytes by the envelope reader.
- Scene and snapshot IDs are additionally limited to 60 bytes.
- Delta payloads are limited to 256 MiB before allocation.
- The reader checks magic, exact format version, field bounds, exact file length, baseline flag, and FNV-1a before accepting a record.
- The storage opener builds candidate histories off to the side. It publishes them to the live facade only after all files validate, every filename matches its embedded scene/snapshot IDs, and every scene forms exactly one linear baseline-to-leaf chain.
- Recovery replays every delta in order with the active WorldSerializer and checks the resulting cursor and hierarchy before publishing any history. A component schema-version change without every required registered migration is therefore rejected during recovery, not deferred until a later restore.
- Multiple roots, duplicate IDs, missing parents/deltas, cycles, skipped ancestry, cursor regressions, and branches are rejected.
- Unknown file extensions are ignored. Abandoned .tmp files and .delete.tmp tombstones are removed during recovery.

## Publication and deletion

Capture writes the complete envelope and payload to a unique temporary sibling in the same directory, flushes and closes the stream, then renames the temporary file to the final .gssnap name. Existing immutable names are not intentionally overwritten. The in-memory history is advanced only after this publication succeeds.

Leaf removal and history clearing first rename committed records to .delete.tmp tombstones. Recovery does not treat tombstones as committed records. Cleanup failures can leave tombstones for the next recovery pass.

## Integrity and security boundary

FNV-1a is a non-cryptographic corruption detector. It does not authenticate the producer, prevent malicious modification, or provide collision-resistant security. Version 1 has no encryption, MAC, signature, compression, or persisted schema fingerprint/migration registry. Component schema compatibility is instead established by replaying each delta through the active WorldSerializer, which enforces registered component versions and migration steps.

## Durability boundary

The implementation flushes the C++ stream and uses same-directory rename for namespace publication. It does not yet invoke platform-specific file and directory synchronization primitives (fsync/FlushFileBuffers), so it does not claim survival of sudden power loss or all filesystem crash scenarios. It also assumes a single writer process per storage directory; no inter-process lock or transactional catalog exists.

## Reopen behavior

OpenStorage reconstructs the ordered in-memory linear history by scanning committed files and validating each record. Reopened histories support listing and restore. Capture append is intentionally rejected because the source World's runtime journal identity and cursor are not persisted and cannot safely be inferred from snapshot metadata alone. Start a new history only after explicitly clearing the old history or through a future branch/session-continuation design.