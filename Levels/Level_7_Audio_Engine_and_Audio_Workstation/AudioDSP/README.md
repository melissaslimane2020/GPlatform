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
