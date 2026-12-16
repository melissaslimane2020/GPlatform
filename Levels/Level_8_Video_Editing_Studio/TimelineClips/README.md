# Timeline Engine — Level 8 Video Editing Studio

## Sole ownership

This directory is the sole authoritative home of GPlatform System 68, the video-editing Timeline Engine. No timeline-engine implementation, public header, or system-specific test is owned by another level; technical color correction is exclusively owned by Level 8 ColorCorrection, while creative grading, curves, wheels, hue bands and LUT processing are exclusively owned by Level 8 ColorGrading.

## Responsibilities

- Rational frame rates and frame-accurate timebase conversion.
- Timeline document state, validation, snapshots, tracks, clips, source in/out points, timeline positions, durations and end positions.
- Track ordering and enable/visibility/lock/mute/solo state.
- Clip references to automation lanes, transitions, markers and timeline evaluation integration.
- Playback transport, deterministic clock advancement, seeking, frame stepping, scrubbing, looping and playback-rate control.
- Timeline serialization and playback scheduling.
- Timeline document evaluation, clip scheduling, visual-effect orchestration and playback.
- Offline rendering and timeline playback/export integration tests.

## Layout

- `include/GPlatform/Timeline/`: public API and data model.
- `src/Timeline/`: implementation units.
- `tests/`: unit, integration and offline-rendering tests.

## Boundaries

System 72 (KeyframesAndTemporalAutomation) exclusively owns keyframe data, interpolation, lane validation and property-value evaluation. TimelineClips consumes that API and owns clip placement, edit operations, synchronization and playback orchestration. Level 8 owns audiovisual timeline placement, sequencing, synchronization and video-editing playback orchestration. System 76 VideoComposition exclusively owns final-frame layer compositing and transition rasterization. Level 7 remains the owner of the audio DSP/mixer engine; the timeline consumes its contracts. Level 2 remains the owner of project identity, asset registry, asset references and import lifecycle. This module does not own a duplicate global asset registry or project manager.

## Time and edit invariants

Timeline positions use integer 100-nanosecond ticks and rational frame rates. Frame rates are never reduced to rounded floating-point identities. Clip source ranges are half-open; source in/out, playback rate, timeline start, duration and end are validated before state publication. Editing state is independent of workstation UI state.

## Build ownership

The repository's root CMake test registration and runtime target compile the sources from this directory directly. The owning paths are kept here; no copy remains under Level 2.
