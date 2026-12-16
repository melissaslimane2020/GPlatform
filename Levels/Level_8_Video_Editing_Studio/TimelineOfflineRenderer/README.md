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
