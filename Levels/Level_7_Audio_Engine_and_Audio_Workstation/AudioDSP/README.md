# System 60 — Audio Digital Signal Processing (Audio DSP)

## Canonical ownership

This directory is the sole authoritative implementation home for System 60.
All DSP algorithms, public DSP headers, DSP-specific tests, build integration,
and DSP documentation belong here. The audio engine consumes this module
through the public `GPlatform::AudioDSP` CMake target and public header.

The previous engine-local header location is intentionally removed; no second
DSP implementation is maintained.

## Included processing

The processing chain currently exposes parametric EQ, low-pass/high-pass and
shelf filters, compressor, look-ahead true-peak limiter, reverb, room reverb,
delay, saturation, gain ramp, stereo pan, tremolo, and bit crusher.

## Processing contract

- Interleaved IEEE-754 float PCM; sample rate 8–192 kHz; 1–8 channels.
- Bounded effect-chain capacity and fixed-capacity processing state.
- Effect parameters are validated before insertion or update.
- Effects are ordered, enableable, removable, movable, and configurable.
- Processing is stateful and reports processed frames, invalid samples,
  clipping, and true-peak overshoots.
- The callback processing path is designed to avoid allocation and blocking;
  effect creation/configuration occurs outside the real-time processing path.

## Public API

`GPlatform/AudioDSP/AudioDspChain.hpp`

Namespace: `GPlatform::Audio`

## Build

The Level 7 build adds this module before the audio engine. The module exports
`GPlatformAudioDSP` / `GPlatform::AudioDSP`; the audio engine links it
publicly so existing engine consumers inherit the canonical include path.

## Ownership rule

Do not add DSP implementation copies under Engine, Runtime, Foundation, or
other levels. New DSP algorithms, their tests, and DSP-owned documentation
must be added under this directory.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 7 may depend on systems in Level 7 and all lower levels (Levels 1 through 6). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
