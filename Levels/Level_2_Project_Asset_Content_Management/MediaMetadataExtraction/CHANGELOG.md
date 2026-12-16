# Changelog

## 2026-12-16
- Established MediaMetadataExtraction as the sole owner of media metadata value types and decoder-backed extraction.
- Moved the extractor implementation out of MediaLibrary.
- Split shared metadata value types from the Asset Registry declaration to avoid cyclic ownership.
- Registered the module with the runtime build.
