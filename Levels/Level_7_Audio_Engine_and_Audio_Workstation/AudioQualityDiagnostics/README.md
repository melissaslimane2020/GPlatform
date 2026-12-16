# System 67 — Audio Quality Diagnostics

This directory is the sole authoritative implementation of GPlatform audio-quality diagnostics.

## Responsibilities

- Measure per-block peak and RMS levels without dynamic allocation.
- Count analyzed PCM samples and blocks.
- Detect clipping-level and non-finite floating-point samples.
- Sanitize non-finite samples before they reach the audio device path.
- Detect large adjacent-sample discontinuities as click candidates.
- Track discontinuities crossing audio-block boundaries.
- Maintain cumulative counters and peak/delta high-water marks.

## Runtime contract

AudioQualityDiagnostics::ProcessBlock is called by the audio engine after its bus DSP/gain stage. It uses fixed storage, performs no allocation, and does not acquire a mutex. The audio callback is the single writer; observers read atomic snapshots through GetStats.

Click and clipping thresholds are explicit initial heuristics (0.8 sample delta and 0.999 absolute sample amplitude). A click candidate is a diagnostic signal, not a psychoacoustic proof of an audible click. Silence is reported as a silent block, not automatically classified as a dropout. Device/timeline underrun and overrun counters remain owned by the audio buffering/device contracts and are surfaced through the diagnostics integration adapter.

## Layout

- include/GPlatform/Audio/AudioQualityDiagnostics.hpp — public stats and processing API.
- src/AudioQualityDiagnostics.cpp — sole PCM diagnostics implementation.
- tests/AudioQualityDiagnosticsTests.cpp — focused signal-quality regression tests.
- Integrations/RuntimeDiagnostics/AudioDiagnosticsAdapter.cpp — Foundation diagnostics adapter.

Engine and DSP modules call this module through its public API. They do not own duplicate click/clipping/peak/RMS scanning implementations. All System 67 source, public API, tests, documentation, and audio-specific diagnostics adapter files belong here.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 7 may depend on systems in Level 7 and all lower levels (Levels 1 through 6). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
