# Media Library — Architecture File Map

| Concern | Authoritative file |
|---|---|
| Project-scoped import, rename, move, copy, trash and restore | `src/MediaLibraryService.cpp` |
| Public file-operation contract and trash records | `include/GPlatform/Project/MediaLibraryService.hpp` |
| Metadata extraction | `src/MediaMetadataExtractor.cpp` and `include/GPlatform/Project/MediaMetadataExtractor.hpp` |
| Asynchronous thumbnails / waveform processing | `src/MediaProcessingService.cpp` and `include/GPlatform/Project/MediaProcessingService.hpp` |
| File-operation and identity regression coverage | `tests/MediaLibraryTests.cpp` |
| Processing regression coverage | `tests/MediaProcessingTests.cpp` |
| Runtime target integration | `CMakeLists.txt` |

Asset identity remains owned by the sibling AssetRegistry module. This module is the only owner of Media Library behavior.
