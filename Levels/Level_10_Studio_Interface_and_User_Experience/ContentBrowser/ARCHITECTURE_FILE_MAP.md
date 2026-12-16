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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
