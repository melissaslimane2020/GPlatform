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

## Shared platform dependencies

The registry intentionally consumes shared facilities rather than copying them into this module:

- `GPlatform/Core/Guid.hpp` for GUID creation.
- `GPlatform/Core/ResourceManager.hpp` for resource loading.
- `GPlatform/Project/MediaMetadataExtractor.hpp` for optional media metadata.

These are dependencies, not alternate Asset Registry implementations.

## Ownership rule

All Asset Registry source, public API, module documentation, and future registry-specific tests belong in this directory. Other GPlatform modules may depend on the public API, but must not maintain their own asset index, GUID registry, or competing registry implementation.
