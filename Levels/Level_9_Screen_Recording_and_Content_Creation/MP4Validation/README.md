# System 85 — MP4 Validation

## Sole ownership

This directory is the only authoritative implementation of finalized MP4
validation in GPlatform. No MP4 validator implementation, private header, or
parallel validation target may live elsewhere in the repository.

## Public contract

- `include/GPlatform/Recording/Mp4Validator.hpp` exposes
  `Mp4ValidationReport` and `ValidateFinalizedMp4`.
- `src/Mp4Validator.cpp` implements validation using Windows Media
  Foundation Source Reader APIs.
- `tests/MP4ValidationTests.cpp` verifies invalid metadata is rejected before
  any media-file access and that failure is never reported as valid.
- `CMakeLists.txt` defines the standalone `GPlatformMP4Validation` target
  and its module-owned test.

## Validation guarantees

The validator reopens the finalized output after the sink writer has been
released, enumerates native streams, requires exactly one H.264 video stream,
checks the configured dimensions and frame rate, checks every audio stream as
stereo 48 kHz AAC, reads each stream through end-of-stream, rejects empty
tracks, and verifies that decoded video sample count is not lower than the
number submitted to the muxer. A failed check returns a failing HRESULT,
leaves `report.valid` false, and provides an explanatory error where possible.

The recorder must not publish a successful-completion state until finalization
and this validation both succeed. This module does not own capture, encoding,
audio acquisition, or the recording session lifecycle.

## Dependencies

- Windows Media Foundation (`mfplat`, `mfreadwrite`, `mfuuid`).
- C++20 and the Windows SDK.

## Integration

Level 9 composes this target with `add_subdirectory(MP4Validation)` and links
`GPlatformMP4Validation` into the recorder. Consumers include only the public
header; implementation files are compiled exclusively by this module.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 9 may depend on systems in Level 9 and all lower levels (Levels 1 through 8). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
