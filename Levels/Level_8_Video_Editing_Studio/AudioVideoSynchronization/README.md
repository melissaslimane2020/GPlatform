# System 79 — Audio/Video Synchronization

This directory is the sole authoritative home of GPlatform's audiovisual timeline synchronization subsystem.

## Responsibilities
- Map the audio device's monotonically increasing frame counter to the timeline's integer tick clock.
- Anchor and re-anchor after seeks, loops, scrubbing, stop/start, and playback-rate changes.
- Estimate and smooth clock drift with bounded correction in parts per million.
- Bridge playback snapshots to the audio device callback and timeline audio mixer.
- Flush stale queued PCM at discontinuities and expose drift, synchronization state, correction, and resynchronization counts.
- Preserve real-time callback constraints: no callback-side allocation, locks, or blocking operations.
- Keep Level 7's audio engine/device/DSP implementation independent; this Level 8 module consumes its public audio contract.

## Public API
Public header: `include/GPlatform/Audio/TimelineAudioMixer.hpp`.
It contains `AudioDeviceClockSynchronizer`, `TimelineAudioMixer`, and `TimelineAudioOutputBridge`.
The logical include path remains `GPlatform/Audio/TimelineAudioMixer.hpp`.

## Ownership
- Level 8 owns timeline placement, audiovisual synchronization, the timeline mixer bridge, and synchronization diagnostics.
- Level 7 continues to own the audio engine, device backend, DSP, and general audio processing.
- Level 7 must not depend on this module. This module depends on Level 7 public audio interfaces.

## Invariants
1. Timeline ticks are authoritative; device frames are mapped using sample rate and playback rate.
2. Clock corrections are bounded and smoothed to avoid abrupt changes.
3. Discontinuities flush stale PCM and establish a fresh clock anchor before playback resumes.
4. Drift is observable in ticks and milliseconds; synchronization status is explicitly reported.
5. The audio callback remains bounded and non-blocking.
6. There is one authoritative implementation; no synchronization/mixer implementation remains under Level 7.

## Build and tests
CMake target: `GPlatformAudioVideoSynchronization` (interface target).
Tests: `tests/AudioVideoSynchronizationTests.cpp`.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
