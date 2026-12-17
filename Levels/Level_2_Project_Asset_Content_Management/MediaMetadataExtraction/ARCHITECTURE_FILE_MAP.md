# Media Metadata Extraction — Architecture File Map

| Concern | Authoritative file |
|---|---|
| Shared media metadata value types | include/GPlatform/Project/MediaMetadata.hpp |
| Typed request/result/provider-neutral API | include/GPlatform/Project/MediaMetadataExtractor.hpp |
| Signature detection, input boundary, WIC and Media Foundation providers | src/MediaMetadataExtractor.cpp |
| Module-owned static target, alias and test registration | CMakeLists.txt |
| Module-owned implementation source registration | src/CMakeLists.txt |
| Contract and input-boundary tests, including a 1x1 PNG provider fixture | tests/MediaMetadataExtractionTests.cpp |
| Public API semantics and limitations | API_CONTRACT.md |
| Implemented signature/provider coverage | FORMAT_SUPPORT_MATRIX.md |
| Resource limits and security boundary | SECURITY_AND_RESOURCE_LIMITS.md |
| AssetType migration adapter owned by the consumer | ../AssetRegistry/include/GPlatform/Project/AssetRegistry.hpp and ../AssetRegistry/src/AssetRegistry.cpp |

AssetRegistry consumes the neutral public contract and owns asset identity, index persistence and SHA-256. The extractor implementation is compiled only by this module target and linked into GPlatformRuntime.
