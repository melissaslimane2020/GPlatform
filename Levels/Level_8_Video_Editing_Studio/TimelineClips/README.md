# Timeline Engine — Level 8 Video Editing Studio

## Sole ownership

This directory is the sole authoritative home of GPlatform System 68, the video-editing Timeline Engine. No timeline-engine implementation, public header, or system-specific test is owned by another level; technical color correction is exclusively owned by Level 8 ColorCorrection, while creative grading, curves, wheels, hue bands and LUT processing are exclusively owned by Level 8 ColorGrading.

## Responsibilities

- Rational frame rates and frame-accurate timebase conversion.
- Timeline document state, validation, snapshots, tracks, clips, source in/out points, timeline positions, durations and end positions.
- Track ordering and enable/visibility/lock/mute/solo state.
- Clip references to automation lanes, transitions, markers and timeline evaluation integration.
- Timeline document evaluation and non-destructive edit-state management.
- Timeline serialization and deterministic offline-render input evaluation.
- Shared visual-effect evaluation used by preview and offline rendering.
- Timeline model and offline-rendering tests.

## Layout

- `include/GPlatform/Timeline/`: public API and data model.
- `src/Timeline/`: implementation units.
- `tests/`: unit, integration and offline-rendering tests.

## Boundaries

System 72 (KeyframesAndTemporalAutomation) exclusively owns keyframe data, interpolation, lane validation and property-value evaluation. TimelineClips consumes that API and owns clip placement, edit operations, and timeline document evaluation. System 78 (TimelinePlaybackRuntime) exclusively owns interactive transport, decoder scheduling, audiovisual synchronization, and preview-frame delivery. System 76 VideoComposition exclusively owns final-frame layer compositing and transition rasterization. Level 7 remains the owner of the audio DSP/mixer engine; the timeline consumes its contracts. Level 2 remains the owner of project identity, asset registry, asset references and import lifecycle. This module does not own a duplicate global asset registry or project manager.

## Time and edit invariants

Timeline positions use integer 100-nanosecond ticks and rational frame rates. Frame rates are never reduced to rounded floating-point identities. Clip source ranges are half-open; source in/out, playback rate, timeline start, duration and end are validated before state publication. Editing state is independent of workstation UI state.

## Build ownership

The repository's root CMake test registration and runtime target compile the sources from this directory directly. Interactive playback implementation and its tests are exclusively owned by the sibling TimelinePlaybackRuntime module.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
