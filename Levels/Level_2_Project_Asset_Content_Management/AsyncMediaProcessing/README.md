# Asynchronous Media Processing

## System 16 — GPlatform

This directory is the sole authoritative owner of asynchronous media-processing jobs.

### Responsibilities
- Queue and execute media-processing jobs on background workers.
- Publish job snapshots with queued/running/completed/failed/cancelled states and percentage progress.
- Support cooperative cancellation and orderly worker shutdown.
- Generate media thumbnails and audio waveform artifacts.
- Surface warnings and actionable error information to callers.
- Reuse the shared Asset Registry identity and Media Metadata Extraction contract rather than maintaining duplicate indexes or metadata parsers.

### Layout
- `include/GPlatform/Project/MediaProcessingService.hpp`: public job, snapshot, asset-reference and service contract.
- `src/MediaProcessingService.cpp`: worker pool, job lifecycle, cancellation and artifact processing.
- `include/GPlatform/Project/MediaArtifactCache.hpp` and `src/MediaArtifactCache.cpp`: content-keyed artifact lookup, access-time updates, and byte/entry quota eviction.
- `tests/MediaProcessingTests.cpp`: processing regression tests.
- `CMakeLists.txt`: sole build registration for this system.

### Implemented artifact safety
- Generated image and waveform files are written to per-job temporary files and published with a same-volume Windows atomic replace operation.
- Artifact directories are keyed by source SHA-256, pipeline version, and asset type, so replacing file bytes while retaining the Asset Registry ID cannot point consumers at the previous derivative.
- `GPLATFORM_BUILD_TESTS=ON` registers `GPlatform.AsyncMediaProcessing` with CTest; the regression covers same-ID source replacement and verifies that the published artifact path follows the new content digest.

- The service now uses the cache for image thumbnails and audio waveforms. Audio cache hits validate and reload the waveform payload, not just its path.

### Ownership boundary
Media Library owns project-scoped file operations only. Asset Registry owns asset identity. Media Metadata Extraction owns metadata extraction. Generic threading/job scheduling remains in Level 1 Foundation; this system owns media-specific job orchestration and processing. No second Media Processing implementation may be added elsewhere.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
