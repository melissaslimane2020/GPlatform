# System 84 — Frame Timing

## Sole ownership

This directory is the only implementation owner of System 84. It provides
one monotonic high-resolution clock based on Windows Query Performance
Counter and a shared 100-nanosecond time domain for capture timestamps.

## Public contract

- `include/GPlatform/Timing/FrameTiming.hpp` exposes the monotonic clock,
  counter conversion, video-frame timing contract, and dropped-interval data.
- `src/FrameTiming.cpp` implements QPC conversion with overflow checks and
  monotonic frame timestamp calculation.
- `tests/FrameTimingTests.cpp` verifies clock conversion, invalid inputs,
  frame duration, monotonic timestamp clamping, and missed-frame accounting.
- `CMakeLists.txt` defines the standalone `GPlatformFrameTiming` target
  and its module-owned tests.

## Integration boundary

Screen Recorder consumes this module through its public target dependency.
The recorder remains responsible for capture and encoding; it does not own
clock conversion or frame timestamp calculation. Other modules may consume
this API but must not duplicate its implementation.

## Timing contract

All times are expressed in 100-nanosecond units. The clock conversion avoids
multiplying the full QPC counter by the scale factor, preventing the overflow
in the former recorder-local conversion. Video timestamps are derived from
the shared monotonic session timeline, are clamped to the previous sample end,
and report missed frame intervals instead of silently fabricating elapsed
time. This module does not claim to own unrelated simulation clocks,
profiling timers, or Level 8 timeline playback time.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 9 may depend on systems in Level 9 and all lower levels (Levels 1 through 8). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
