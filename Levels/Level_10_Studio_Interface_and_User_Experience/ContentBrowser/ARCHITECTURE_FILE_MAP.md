# Content Browser — Architecture File Map

| Concern | Authoritative file |
|---|---|
| Project-scoped import, rename, move, copy, trash and restore | src/MediaLibraryService.cpp |
| Public file-operation contract and trash records | include/GPlatform/Project/MediaLibraryService.hpp |
| Asset identity and indexed metadata | Level 2 AssetRegistry (dependency owner) |
| Metadata extraction | Level 2 MediaMetadataExtraction (dependency owner) |
| Asynchronous processing | Level 2 AsyncMediaProcessing (dependency owner) |
| File-operation regression coverage | tests/ContentBrowserTests.cpp |
| Runtime target integration | CMakeLists.txt and the Level 1 runtime build |

The Level 10 Editor UI consumes this module. Asset identity, metadata extraction, and asynchronous processing remain owned by their respective independent systems; this module is the sole owner of Content Browser file-operation behavior.