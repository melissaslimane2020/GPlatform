# Asynchronous Media Processing

## System 16 — GPlatform

This directory is the sole authoritative owner of asynchronous media-processing jobs.

### Responsibilities
- Queue and execute media-processing jobs on background workers.
- Publish job snapshots with queued/running/completed/failed/cancelled states and percentage progress.
- Support cooperative cancellation and orderly worker shutdown.
- Generate image thumbnails, decoded first-frame video thumbnails, and audio waveform artifacts.
- Surface warnings and actionable error information to callers.
- Reuse the shared Asset Registry identity and Media Metadata Extraction contract rather than maintaining duplicate indexes or metadata parsers.

### Layout
- `include/GPlatform/Project/MediaProcessingService.hpp`: public job, snapshot, asset-reference and service contract.
- `include/GPlatform/Project/IMediaProcessingBackend.hpp`: injectable platform boundary for hashing, image/video decoding, audio decoding, and atomic publication.
- `src/WindowsMediaProcessingBackend.cpp`: Windows BCrypt, WIC, COM, and Media Foundation implementation.
- `src/MediaProcessingService.cpp`: worker pool, job lifecycle, cancellation and platform-independent artifact orchestration.
- `include/GPlatform/Project/MediaArtifactCache.hpp` and `src/MediaArtifactCache.cpp`: content-keyed artifact lookup, access-time updates, and byte/entry quota eviction.
- `tests/MediaProcessingTests.cpp`: processing regression tests.
- `CMakeLists.txt`: sole build registration for this system.

### Implemented artifact safety
- Generated image and waveform files are written to per-job temporary files and published with a same-volume Windows atomic replace operation.
- Artifact directories are keyed by source SHA-256, pipeline version, and asset type, so replacing file bytes while retaining the Asset Registry ID cannot point consumers at the previous derivative.
- `GPLATFORM_BUILD_TESTS=ON` registers `GPlatform.AsyncMediaProcessing` with CTest; the regression covers same-ID source replacement and verifies that the published artifact path follows the new content digest.

- The service routes hashing, image/video thumbnail generation, audio decoding, and atomic publication through an injectable backend. The Windows backend uses BCrypt, WIC, and Media Foundation.
- Video thumbnail generation decodes the first video sample to RGB32, converts it to a bounded BGRA image, scales to at most 512 pixels on the longest edge, and publishes a PNG through the same atomic cache path.
- The integration regression synthesizes an uncompressed AVI file, submits it through the real worker service, and reopens the generated PNG with WIC to validate the artifact.

### Ownership boundary
Media Library owns project-scoped file operations only. Asset Registry owns asset identity. Media Metadata Extraction owns metadata extraction. Generic threading/job scheduling remains in Level 1 Foundation; this system owns media-specific job orchestration and processing. No second Media Processing implementation may be added elsewhere.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.


### Scheduler, retry and job recovery

- Jobs expose `MediaJobPriority::Low`, `Normal`, `High`, and `Critical`. The scheduler selects the highest-priority ready job and preserves FIFO order within each priority. Delayed retries do not block ready work at other priorities.
- Retry is bounded to three total attempts. Transient SHA-256/backend exceptions are retried with exponential delays of 250ms and 500ms. Deterministic media decode failures remain terminal processing results with warnings instead of being retried pointlessly.
- Pending and in-flight jobs are atomically persisted to `.gplatform-media-jobs.bin` in the project root. The versioned journal retains job IDs, asset IDs, relative source paths, priority, attempt count, sequence order, and remaining retry delay. A new service instance restores pending jobs; a job found in Running state at crash time is safely re-queued.
- Graceful shutdown is a pause, not a user cancellation: queued work remains persisted, and already-running work is allowed to finish. Explicitly cancelled jobs are omitted from recovery.
- Recovery rejects malformed/oversized journals, duplicate or invalid IDs, unsafe relative paths, out-of-root files, and unsupported priority/attempt/delay values. The journal is bounded to 8 MiB and 1024 restored jobs.
- Completed job history and full result snapshots are intentionally not persisted; only work that still needs execution is recovered.

### Expanded regression coverage

The integration executable now includes deterministic priority ordering with an injected gated backend, transient failure/retry verification, restart recovery with stable job IDs, multi-worker queue pressure with concurrent producers and cancellation, traversal/symlink rejection, malformed audio/video container handling, corrupt-journal fail-closed behavior, and the generated-AVI/WIC thumbnail check.

**Verification status:** Build = `NOT_RUN`; CTest = `NOT_RUN`; Runtime = `NOT_RUN`. The expanded tests are source-registered but have not been executed on Windows.


### Bounded execution, backpressure and cancellation

- Admission is capped at 256 queued jobs and 1024 tracked jobs; a full queue rejects new work instead of growing without bound.
- The worker pool is capped at two concurrent decoders. Source files larger than 512 MiB are rejected both at enqueue and immediately before processing, protecting against files that change while queued.
- Video decoding rejects decoded frames larger than 40 MiB before allocating the BGRA conversion buffer. With two workers, service-owned video frame/conversion buffers are bounded to 160 MiB in aggregate; codec-internal allocations remain implementation-specific.
- Cancelling a queued job removes it from the queue immediately and returns capacity. Running cancellation is checked again under the completion lock, closing the race that could previously publish Completed after Cancel.
- Regression coverage now exercises running and queued cancellation, immediate queue-capacity recovery, rejection under sustained backpressure, and sparse oversized-source rejection.
