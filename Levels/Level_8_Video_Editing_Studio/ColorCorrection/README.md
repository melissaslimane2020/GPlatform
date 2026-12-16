# System 73 — Color Correction

## Sole authoritative ownership

This directory is the only authoritative implementation home for GPlatform System 73 (Color Correction) for video clips. It owns clip-level correction parameters, validation, transfer-function helpers, tone mapping and the color-correction processor contract. Creative grading, curves, color wheels, hue-selective grading and .cube LUT processing belong exclusively to System 74 in ../ColorGrading/.

## Capabilities

- Per-clip exposure, contrast, pivot, saturation, temperature and tint.
- Per-channel lift, gamma and gain with parameter validation.
- Linear/sRGB conversion and None, Reinhard, ACES and Neutral tone mapping.
- Neutral-state detection and clip-level correction evaluation contracts.

## Layout

- `include/GPlatform/Timeline/ColorCorrection.hpp`: public correction parameters and color-science helpers.
- `tests/TimelineColorCorrectionTests.cpp`: focused correction tests.
- `CMakeLists.txt`: exported interface target and include path.

## Ownership boundary

TimelineClips owns timeline structure, clip placement, playback, composition and effect-stack orchestration. It consumes this module's correction parameters and processing contract but does not own duplicate correction definitions. System 74 owns the separate creative color-grading pipeline and LUT implementation.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
