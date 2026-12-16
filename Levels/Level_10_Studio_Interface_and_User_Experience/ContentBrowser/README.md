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