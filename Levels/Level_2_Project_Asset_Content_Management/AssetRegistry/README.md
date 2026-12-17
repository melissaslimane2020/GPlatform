# GPlatform Asset Registry

The Asset Registry is the single authoritative project asset index for GPlatform.

## Public API

- Public header: `include/GPlatform/Project/AssetRegistry.hpp`
- Implementation: `src/AssetRegistry.cpp`
- Namespace: `GPlatform::Project`
- Main type: `AssetRegistry`

## Responsibilities

- Recursively index regular files under a caller-selected project asset directory.
- Assign a persistent GUID to each indexed path and preserve it across scans.
- Detect asset categories from file extensions.
- Record file size and last-modified timestamp.
- Calculate SHA-256 content digests and expose duplicate lookup.
- Retain media metadata when the media metadata extractor can provide it.
- Query and sort indexed assets and load asset bytes through the shared resource manager.

## Persistent index

The current implementation stores its project-local index in `.gplatform-assets` at the project root. This is generated runtime data, not a second source-code implementation. The registry writes a temporary index and replaces the previous index atomically on Windows.

GUID tombstones are retained for paths that disappear from a scan, allowing a file restored at its original path to recover its previous identifier.

## Deterministic index serialization

Discovered assets and retained tombstones are serialized in normalized relative-path order. This makes the authoritative `.gplatform-assets` index byte-stable across equivalent rescans, allowing project transaction journals to verify exact post-images after a project is reopened.

## Path and index safety

Scan() accepts only a project-relative asset directory. It canonicalizes the project and asset roots, rejects roots that escape the project, excludes symbolic-link entries, and validates every persisted index path against the configured asset directory before using it. LoadBytesById() revalidates the stored relative path and canonical target before passing the file to the shared resource manager.

A malformed or traversal-bearing persisted path causes the scan to fail closed; it is not silently treated as a missing asset. The current symlink policy is exclusion rather than following links.

GUID tombstones serialize the metadata tail exactly once, preserving the index record layout used by the reader.

## Shared platform dependencies

The registry intentionally consumes shared facilities rather than copying them into this module:

- `GPlatform/Core/Guid.hpp` for GUID creation.
- `GPlatform/Core/ResourceManager.hpp` for resource loading.
- `GPlatform/Project/MediaMetadataExtractor.hpp` for optional media metadata.

These are dependencies, not alternate Asset Registry implementations.

## Ownership rule

All Asset Registry source, public API, module documentation, and future registry-specific tests belong in this directory. Other GPlatform modules may depend on the public API, but must not maintain their own asset index, GUID registry, or competing registry implementation.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.


## Immutable query snapshots

`CaptureSnapshot()` returns a generation-stamped immutable copy of the current records with indexes for GUID, normalized relative path, and verified SHA-256. Snapshot-owned records and indexes remain valid for the lifetime of the returned shared pointer, including while a later successful `Scan()` publishes a newer generation.

Concurrent systems should capture one snapshot per operation/batch and retain it throughout that operation. The legacy `GetAssets()`, `FindById()`, and `FindByPath()` reference/pointer APIs are retained for compatibility and must not be retained across concurrent `Scan()` or `Clear()`; they do not provide snapshot lifetime guarantees.
