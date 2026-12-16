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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
