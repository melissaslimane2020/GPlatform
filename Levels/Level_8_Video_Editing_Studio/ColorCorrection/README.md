# System 73 — Color Correction

## Sole ownership
This directory is the sole authoritative home of GPlatform System 73 (Color Correction) for video clips. Its public API, grading/LUT support, validation contracts and system-specific tests live here only. No duplicate Color Correction or Color Grading headers or tests are owned by another module.

## Capabilities
- Per-clip exposure, contrast, pivot, saturation, temperature and tint.
- Per-channel lift, gamma and gain with parameter validation.
- Linear/sRGB conversion and None, Reinhard, ACES and Neutral tone mapping.
- Master, RGB and luma curves with monotone interpolation.
- Shadow, midtone and highlight color wheels.
- Six hue-selective bands for hue, saturation and luma adjustments.
- .cube 1D/3D LUT parsing, domain handling, caching, trilinear and tetrahedral interpolation.
- Neutral-state detection and clip-level serialization/evaluation contracts through the timeline API.

## Layout
- `include/GPlatform/Timeline/`: public color correction and grading APIs.
- `tests/`: color correction and color grading tests.
- `CMakeLists.txt`: exported interface target and include path.

## Ownership boundary
TimelineClips owns timeline structure, clip placement, playback, composition and visual-effect orchestration. It consumes this module's color parameters and processing contracts but does not own duplicate color-correction or color-grading definitions.

## Build
The root project adds this directory as a CMake subdirectory and links `GPlatformColorCorrection` publicly to `GPlatformRuntime`, making the single public include root available to timeline consumers.
