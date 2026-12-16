# System 62 — Audio Automation

This directory is the single authoritative home of GPlatform's audio automation system.

## Responsibilities

- Frame-accurate automation keyframes stored in sorted order.
- Linear interpolation between adjacent keys and endpoint hold outside the key range.
- Safe insertion, replacement, deletion, clearing, and transactional bulk assignment.
- Stable destination bindings for audio buses, DSP effects, audio sources, and audio voices.
- Parameter identity for gain/volume, pitch, spatial controls, and supported DSP parameters.

## Public API

Include `<GPlatform/Audio/AudioAutomation.hpp>` and link the header-only CMake target `GPlatform::AudioAutomation`.

`AudioAutomationLane` is the keyframe curve. `AudioAutomationBinding` identifies the target and parameter. `AudioAutomationTrack` combines both into one validated automation track.

Keyframe values are finite and range-checked on insertion/assignment (default range: 0.0–4.0). Duplicate frame insertion replaces the existing key. Bulk assignment validates into a temporary lane and leaves the original lane unchanged on failure.

## Build and tests

The parent Audio Engine level adds this module to the build. Enable `GPLATFORM_AUDIO_BUILD_TESTS=ON` to build and register the focused unit test:

```sh
cmake -S . -B build -DGPLATFORM_AUDIO_ONLY_BUILD=ON -DGPLATFORM_AUDIO_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

This module is platform-neutral and does not own an audio device backend. Runtime application of evaluated values is performed by the audio destination integration layer.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 7 may depend on systems in Level 7 and all lower levels (Levels 1 through 6). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
