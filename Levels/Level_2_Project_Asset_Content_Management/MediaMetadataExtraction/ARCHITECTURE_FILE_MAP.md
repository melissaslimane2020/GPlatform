# Media Metadata Extraction — Architecture File Map

| Concern | Authoritative file |
|---|---|
| Shared media metadata value types | `include/GPlatform/Project/MediaMetadata.hpp` |
| Public extraction contract | `include/GPlatform/Project/MediaMetadataExtractor.hpp` |
| WIC image metadata extraction | `src/MediaMetadataExtractor.cpp` |
| Media Foundation audio/video stream metadata extraction | `src/MediaMetadataExtractor.cpp` |
| Runtime source and include registration | `CMakeLists.txt` |

Asset Registry consumes the metadata contract and owns asset identity/index persistence. Media Library owns file operations and asynchronous media processing. The extraction implementation and metadata model belong exclusively to this module.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
