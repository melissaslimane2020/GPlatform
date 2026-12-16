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
