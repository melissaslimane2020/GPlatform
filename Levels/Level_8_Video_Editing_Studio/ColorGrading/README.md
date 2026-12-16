# System 74 — Color Grading

## Sole authoritative ownership

This directory is the only authoritative home of GPlatform System 74 (Color Grading). The public grading model, validation, curves, color wheels, hue-selective controls, .cube LUT parser/cache/interpolation, CPU grading processor, and grading-specific tests are owned here. No grading implementation or grading-specific test remains under another module.

## Capabilities

- Master, red, green, blue and luma curves with monotone interpolation.
- Shadow, midtone and highlight color wheels.
- Six hue-selective bands with hue shift, saturation and luma controls.
- .cube 1D/3D LUT parsing, domain validation, bounded caching, trilinear and tetrahedral interpolation.
- Parameter validation, neutral-state detection and deterministic CPU frame grading.
- Per-clip grading state is stored by TimelineClips and serialized as part of the timeline document; TimelineClips consumes this module's public API and does not duplicate its processing implementation.

## Layout

- `include/GPlatform/Timeline/ColorGrading.hpp`: public grading API and LUT contracts.
- `src/ColorGrading.cpp`: frame grading implementation.
- `tests/TimelineColorGradingTests.cpp`: grading, LUT, undo/redo, preview and serialization integration coverage.
- `CMakeLists.txt`: `GPlatformColorGrading` library target.

## Ownership boundary

System 73 ColorCorrection owns technical correction parameters and color-science helpers. System 74 owns creative grading. TimelineClips owns timeline structure, clip placement, serialization, effect ordering and preview/export orchestration; it calls this module through `ApplyColorGrading`. The root build only registers and links this module and does not own a second grading implementation.
