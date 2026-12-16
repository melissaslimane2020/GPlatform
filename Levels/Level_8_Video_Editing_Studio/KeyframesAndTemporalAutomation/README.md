# System 72 — Keyframes and Temporal Automation

## Sole authoritative ownership

This directory is the only authoritative implementation home for GPlatform System 72.
The public API is `include/GPlatform/Timeline/Keyframes.hpp`; the module owns keyframe
data, property channels, validation, key insertion/removal, interpolation and temporal
evaluation. No duplicate keyframe or interpolation type definitions are kept in the
TimelineClips module.

## Supported animated properties

- Opacity / transparency.
- Volume and pan.
- Position X/Y.
- Scale X/Y.
- Rotation.

Audio fade-in and fade-out are represented as automation properties. The actual audio
DSP, device callback and mixing remain owned by Level 7; this module only supplies
time-varying control values to timeline consumers.

## Time and evaluation

All key positions use signed 64-bit 100-nanosecond ticks, local to the animated clip
or object. Lanes reject negative timestamps, non-finite values, invalid interpolation
modes and duplicate timestamps. Supported interpolation is Constant, Linear, Ease In,
Ease Out and Ease In/Out. Evaluation clamps to the first/last key outside the key range.

## Layout

- `include/GPlatform/Timeline/Keyframes.hpp`: public, header-only API.
- `tests/KeyframesAndTemporalAutomationTests.cpp`: focused unit coverage.
- `CMakeLists.txt`: module target and test registration.

## Integration boundary

TimelineClips stores and edits per-clip automation lanes and consumes the API from this
module. The timeline remains the owner of clip placement, trim/split operations,
undo/redo and project serialization. Level 7 remains the owner of audio processing.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
