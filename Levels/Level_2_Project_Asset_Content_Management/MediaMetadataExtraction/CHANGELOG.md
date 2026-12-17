# Changelog

## 2026-12-17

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
