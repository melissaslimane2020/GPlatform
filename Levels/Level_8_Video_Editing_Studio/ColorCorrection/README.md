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
