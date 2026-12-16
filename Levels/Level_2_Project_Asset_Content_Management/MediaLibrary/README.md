# Media Library

## نظام مكتبة الوسائط

This is the single authoritative implementation of GPlatform's project-scoped Media Library.

### Responsibilities
- Import external media into the project asset library without overwriting existing files.
- Rename, move and copy registered media while refreshing the shared Asset Registry.
- Move assets to a persistent project trash and restore them.
- Preserve stable asset IDs and metadata across supported file operations.
- Run asynchronous media processing jobs, exposing thumbnails, waveforms and processing snapshots to consumers.
- Consume metadata through the sibling MediaMetadataExtraction module; Media Library does not own or implement metadata extraction.

### Layout
- `include/GPlatform/Project/`: public Media Library service and processing contracts.
- `src/`: Media Library file-operation and processing implementations.
- `tests/`: regression and processing tests.
- `CMakeLists.txt`: registers this module's sources and public include directory with `GPlatformRuntime`.

### Ownership boundary
The Asset Registry remains the authoritative owner of asset identity and indexed metadata. Media Library calls its public API; it does not create a competing registry. Asset Reference Resolution, Asset Import Pipeline and Project Management remain sibling systems and may consume this module through its public API.

No Media Library implementation or tests should be added under ProjectManagement or another directory.
