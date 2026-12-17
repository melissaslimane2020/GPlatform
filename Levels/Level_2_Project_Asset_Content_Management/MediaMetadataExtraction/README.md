# Media Metadata Extraction

MediaMetadataExtraction is the authoritative Level 2 owner of the media metadata contract and the Windows WIC / Media Foundation extraction implementation.

## Implemented behavior

- ExtractMetadata accepts a typed request and returns a value-owned result with outcome, detected kind, provider identity, schema version, diagnostics, source size, retained metadata size and elapsed time.
- Content kind is selected from bounded file-signature inspection. The caller's MediaKind is a hint; a mismatch is diagnosed and does not override the signature. Ambiguous containers use AudioVideo rather than a guessed stream kind.
- The input boundary rejects empty/missing sources, non-regular files, reparse-point sources and inputs above the configured byte budget.
- A restrictive read-only Windows file handle is held during provider execution to prevent concurrent writes/deletion while WIC or Media Foundation reopens the source.
- WIC extracts first-frame dimensions, bounded metadata query values with native PROPVARIANT types where supported, a compatibility string view, and a bounded ICC profile retained as typed binary data.
- Media Foundation extracts source presentation duration plus independently measured per-stream duration from each stream's sample timestamps and sample durations, and decoder-exposed audio/video properties. It maps presentation-descriptor entries to Source Reader stream identifiers through IMFStreamDescriptor::GetStreamIdentifier before querying native stream types.
- WIC preserves supported PROPVARIANT values as typed strings, signed/unsigned integers, floating-point values and booleans; unsupported safe values retain a string fallback with their native VARTYPE recorded. ICC profiles are also retained as bounded binary values. Legacy string tags remain available for compatibility.
- MetadataFieldProvenance is part of AssetMetadata and MetadataExtractionResult. AssetRegistry persists typed values, field provenance and complete per-stream properties in index format v7, reads v6/v5/v4 indexes, and re-extracts old records that lack provenance. Typed values, raw text, provenance count and aggregate bytes are bounded before publication.
- Cancellation is observed before provider invocation, during WIC tag/Media Foundation stream enumeration and bounded per-stream sample scans, while applying result limits and before publication. Individual WIC/MF calls are synchronous and cannot currently be preempted while inside the Windows API.
- Duration overrun is detected after a synchronous provider returns. It is not a hard provider interruption.
- SHA-256 remains owned and computed by AssetRegistry. The extractor never invents or overwrites it.
- The module bool adapter takes the neutral MediaKind. AssetRegistry retains a separate AssetType overload as a migration adapter, so the core extraction header stays independent of AssetRegistry.
- AssetRegistry's security test includes a WIC-backed PNG fixture, registry-owned SHA-256 verification, and a v7 serialization round-trip covering all six MetadataValue alternatives, field provenance and stream-scoped duration/bitrate/color/HDR attributes.

## Public contract

- include/GPlatform/Project/MediaMetadata.hpp: typed metadata values, namespaced tags, stream descriptors and persistable field provenance.
- include/GPlatform/Project/MediaMetadataExtractor.hpp: neutral media kind, request/options, typed outcomes, diagnostics and result.
- src/MediaMetadataExtractor.cpp: signature detection, input policy, WIC and Media Foundation providers.
- CMakeLists.txt: module-owned static target, alias and optional tests.
- tests/MediaMetadataExtractionTests.cpp: contract and input-boundary tests; WIC 1x1 and PNG tEXt typed-value fixtures; generated PCM WAV, single-stream AVI and four-track AVI (two audio plus two video tracks with intentionally distinct properties and durations) Media Foundation fixtures.

## Build integration

The module exports GPlatform::MediaMetadataExtraction. GPlatformRuntime links that target; the extractor source is not compiled a second time into the runtime. The module target is included in the runtime install/export set.

## Ownership boundaries

AssetRegistry owns asset identity, persistence, indexing and SHA-256. It maps its AssetType to this module's neutral MediaKind, requests metadata, and stores the returned AssetMetadata. This module does not include AssetRegistry headers or own asset IDs, registry persistence, project scans, thumbnails, waveforms or UI.

## Explicit limitations

- Only Windows WIC and Media Foundation providers are implemented.
- Signature detection recognizes a bounded initial set of image/audio/video signatures. It is not a complete container parser and does not prove that a file is well-formed.
- WIC currently reads the first frame. Full multi-frame inventory, typed EXIF/IPTC/XMP, orientation normalization and complete color metadata remain incomplete.
- Media Foundation measures a stream duration only after reaching that stream's end-of-stream and obtaining valid durations for its samples; a bounded partial scan is not published as a complete duration. It also reports average bitrate, audio channel mask, video color primaries/transfer/matrix/range and HDR transfer classification. Container- or codec-specific HDR mastering metadata, rotation and language are not yet complete.
- Per-field provenance and typed tag values are implemented for currently exposed WIC/MF fields. Field-specific normalization, full EXIF/IPTC/XMP mapping and complete stream provenance remain incomplete.
- Provider calls are synchronous. Cancellation and duration limits cannot interrupt a blocked WIC/MF call.
- Format fixture tests are source code only until run on the supported Windows/MSVC toolchain.

See API_CONTRACT.md, FORMAT_SUPPORT_MATRIX.md and SECURITY_AND_RESOURCE_LIMITS.md.
