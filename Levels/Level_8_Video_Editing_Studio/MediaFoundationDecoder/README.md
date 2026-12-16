# System 77 — Media Foundation Decoder

This directory is the single authoritative home of GPlatform's Media Foundation
sample decoder.

## Ownership

- Public API: `include/GPlatform/Media/MediaFoundationDecoder.hpp`
- Implementation: `src/MediaFoundationDecoder.cpp`
- Tests: `tests/MediaFoundationDecoderTests.cpp`
- CMake integration: this module exports the include paths and Windows Media
  Foundation link dependencies through `GPlatformMediaFoundationDecoder`.

## Responsibilities

- Decode video and audio samples through Media Foundation Source Reader.
- Preserve presentation timestamps and sample durations in Media Foundation's
  100-nanosecond time domain.
- Bound decoded-sample queues and provide blocking/non-blocking dequeue APIs.
- Support seeking and clock-driven sample selection for timeline clips.
- Expose decoder state, queue depth, decoded/dropped counters, and failures.

The runtime compiles the implementation from this module and links the module's
interface target. The top-level test target consumes the test source from here.
No legacy implementation, public header, or test source is maintained elsewhere.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
