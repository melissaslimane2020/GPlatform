# System 89 — Content Browser

## نظام تصفح الأصول وإدارتها

This directory is the sole authoritative owner of the Content Browser asset file-operation service and its regression tests.

### Responsibilities
- Import external files into the active project's asset directory without overwriting existing assets.
- Browse registered project assets through the shared Asset Registry, including search, type filtering, sorting, and metadata display in the editor host.
- Rename, copy, and move selected assets while refreshing the shared registry.
- Soft-delete assets into a persistent project trash and restore them after editor restarts.
- Preserve stable asset IDs and indexed metadata through supported file operations.
- Expose the service consumed by the Level 10 Editor UI.

### Ownership boundaries
- AssetRegistry remains the sole owner of asset identity and indexed metadata.
- MediaMetadataExtraction remains the sole owner of metadata extraction.
- AsyncMediaProcessing remains the sole owner of asynchronous media processing.
- This module owns Content Browser file operations; it does not duplicate those sibling systems.

### Layout
- include/GPlatform/Project/MediaLibraryService.hpp: public project-scoped asset operation contract.
- src/MediaLibraryService.cpp: import, rename, move, copy, trash, and restore implementation.
- tests/ContentBrowserTests.cpp: regression coverage for file operations and asset identity.
- CMakeLists.txt: registers module sources and include paths.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
