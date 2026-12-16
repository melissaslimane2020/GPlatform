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
- `tests/MediaProcessingTests.cpp`: processing regression tests.
- `CMakeLists.txt`: sole build registration for this system.

### Ownership boundary
Media Library owns project-scoped file operations only. Asset Registry owns asset identity. Media Metadata Extraction owns metadata extraction. Generic threading/job scheduling remains in Level 1 Foundation; this system owns media-specific job orchestration and processing. No second Media Processing implementation may be added elsewhere.
