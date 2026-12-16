# Media Metadata Extraction — Architecture File Map

| Concern | Authoritative file |
|---|---|
| Shared media metadata value types | `include/GPlatform/Project/MediaMetadata.hpp` |
| Public extraction contract | `include/GPlatform/Project/MediaMetadataExtractor.hpp` |
| WIC image metadata extraction | `src/MediaMetadataExtractor.cpp` |
| Media Foundation audio/video stream metadata extraction | `src/MediaMetadataExtractor.cpp` |
| Runtime source and include registration | `CMakeLists.txt` |

Asset Registry consumes the metadata contract and owns asset identity/index persistence. Media Library owns file operations and asynchronous media processing. The extraction implementation and metadata model belong exclusively to this module.
