# Timeline Offline Renderer — Level 8 Video Editing Studio

## Sole ownership

This directory is the sole authoritative home of GPlatform System 80, Timeline Offline Renderer. Its public API, implementation, and system-specific unit tests live only here. No duplicate implementation or test copy is maintained elsewhere in the repository.

## Responsibilities

- Deterministic frame-by-frame rendering outside interactive playback.
- Snapshot-based timeline evaluation so an export is isolated from concurrent edits.
- Reuse of the shared timeline composition and visual-effects evaluation path used by preview.
- Injected frame decoding/provider and output sink boundaries.
- Cooperative cancellation between frames.
- Export statistics: rendered and failed frame counts, last presentation timestamp, and completion state.
- Validation of frame rate, export range, and bounded frame count.

## Layout

- `include/GPlatform/Timeline/`: public offline-renderer API.
- `src/Timeline/`: offline-renderer implementation.
- `tests/`: offline-renderer unit tests.

## Dependencies and boundaries

This system consumes the Timeline Engine for document snapshots and frame-rate/timebase semantics, and the VideoComposition/visual-effects runtime for the same composition/effect evaluation used by interactive preview. It does not own timeline editing, interactive playback/decoder scheduling, video composition, effect definitions, or media encoding/container implementations. The injected frame provider and frame sink remain integration boundaries.

## Build ownership

The root CMake build registers this system's implementation and test from this directory. Shared Timeline Engine and visual-effects sources remain owned by the TimelineClips module.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
