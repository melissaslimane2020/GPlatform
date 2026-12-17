# Changelog

## Unreleased

- Added bounded per-stream Media Foundation sample scans, measuring each stream's end time independently from sample timestamps and sample durations; incomplete scans do not publish partial durations.
- Extended the AssetRegistry persistence contract to v7, retaining v4/v5/v6 readers and persisting per-stream bitrate, channel mask, duration, color attributes and HDR transfer classification.
- Expanded registry persistence coverage with four distinct audio/video stream records and independent durations, codecs, dimensions, bitrates and channel layouts. Added a real four-track AVI fixture containing two audio and two video tracks with intentionally different durations and technical properties; Windows Media Foundation execution remains pending.

## 2026-12-17

- Added schema-2 typed metadata values for strings, signed/unsigned integers, floating-point values, booleans and bounded binary payloads; retained the legacy string-tag view.
- Added hard ceilings for request limits so metadata and provenance cannot exceed the AssetRegistry v6 persistence contract.
- Preserved WIC PROPVARIANT types where supported, recorded native VARTYPE identifiers, and retained ICC profiles as bounded typed binary values.
- Moved field provenance into the shared MediaMetadata contract and attached it to AssetMetadata as well as MetadataExtractionResult.
- Upgraded AssetRegistry persistence to index format v6 for typed values and provenance, retained v5/v4 readers, and re-extracts legacy records without provenance.
- Added a registry round-trip test for all six MetadataValue alternatives and provenance.
- Added a PNG tEXt fixture to exercise typed WIC string extraction and aggregate typed-value byte limits.
- Mapped Media Foundation presentation descriptor entries to Source Reader stream identifiers through IMFStreamDescriptor::GetStreamIdentifier.
- Added generated PCM WAV and uncompressed single-frame AVI fixtures for Media Foundation integration coverage; runtime execution remains pending.

- Added the missing module-owned CMakeLists.txt with GPlatformMediaMetadataExtraction and GPlatform::MediaMetadataExtraction.
- Linked the module target into GPlatformRuntime and included it in the runtime install/export set.
- Removed the extractor's compile-time dependency on AssetRegistry's AssetType by introducing module-owned MediaKind; retained the old AssetType overload as a consumer-owned AssetRegistry adapter.
- Added typed extraction requests, options, outcomes, diagnostics, schema version, provider identity, elapsed time and resource metrics.
- Added signature-based media-kind detection, including an AudioVideo kind for ambiguous containers; declared media kind is now only a hint.
- Added read-only/reparse-point checks, source-size limits, fixed-buffer WIC tag conversion, provider-side tag/stream bounds, aggregate metadata limits and bounded ICC retention.
- Kept SHA-256 computation and ownership in AssetRegistry.
- Migrated AssetRegistry to the typed extraction API while preserving its existing metadata persistence and hash flow.
- Added module-owned contract/input-boundary tests and a real WIC 1x1 PNG fixture; extended AssetRegistry's consumer integration test to verify metadata association and registry-owned SHA-256.
- Build and test execution remain pending on the supported Windows/MSVC toolchain.
