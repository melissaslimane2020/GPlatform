# Media Library — Architecture File Map

| Concern | Authoritative file |
|---|---|
| Project-scoped import, rename, move, copy, trash and restore | `src/MediaLibraryService.cpp` |
| Public file-operation contract and trash records | `include/GPlatform/Project/MediaLibraryService.hpp` |
| Metadata extraction dependency | `../MediaMetadataExtraction/` (authoritative owner) |
| File-operation and identity regression coverage | `tests/MediaLibraryTests.cpp` |
| Runtime target integration | `CMakeLists.txt` |

Asset identity remains owned by the sibling AssetRegistry module. This module is the only owner of Media Library file-operation behavior. Asynchronous processing is owned by `../AsyncMediaProcessing/`.
