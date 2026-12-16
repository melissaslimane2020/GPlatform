# System 78 — Timeline Playback Runtime

This directory is the sole authoritative home of interactive audiovisual timeline playback in GPlatform.

## Ownership

- Public transport/runtime API: `include/GPlatform/Timeline/`.
- Playback controller, runtime coordinator, and decoder scheduler implementations: `src/`.
- Playback transport and end-to-end audiovisual playback tests: `tests/`.
- CMake integration and exported include boundary: this module's `CMakeLists.txt`.

## Responsibilities

- Interactive play, pause, stop, seek, frame seek, scrub, loop, and playback-rate control.
- Clock-driven timeline advancement and active-clip evaluation for playback.
- Per-clip audio/video decoder lifetime, queue scheduling, seeking, and failure tracking.
- Synchronization between timeline time, decoded audio blocks, and video presentation timestamps.
- Audio mixer submission, pitch-preservation coordination, and playback audio bridge synchronization.
- Preview-frame delivery and playback lifecycle coordination with the video viewport.
- Playback status, decoder diagnostics, and runtime error reporting.

## Dependencies and boundaries

- System 68 `TimelineClips` owns the editable timeline document, clip/track model, serialization, and offline-render evaluation. This runtime consumes those contracts; it does not duplicate the timeline model.
- System 77 `MediaFoundationDecoder` owns media decoding and decoded-sample contracts.
- Level 7 owns the audio engine, timeline mixer, and pitch-preservation DSP contracts.
- System 76 `VideoComposition` owns final-frame layer composition and transition rasterization.
- Level 5 owns the D3D11 viewport and rendering backend.

These are dependencies, not alternate owners of System 78. No System 78 implementation, public API, or playback-specific test is maintained outside this directory.

## Build ownership

The module exports its include roots through `GPlatformTimelinePlaybackRuntime`. The editor/runtime and playback integration test compile the implementation from this directory. No legacy playback implementation or playback test remains under `TimelineClips` or another level.
