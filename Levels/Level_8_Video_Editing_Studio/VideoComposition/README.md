# System 76 — Video Composition

## Sole authoritative ownership

This directory is the only authoritative home of GPlatform System 76 (Video Composition). It owns the final-frame compositor that evaluates ordered video layers, opacity and source frames, plus deterministic CPU transition rasterization. No composition runtime implementation, public composition header or composition-specific test is owned by TimelineClips or another module.

## Responsibilities

- Compose multiple timeline video layers into one final BGRA frame.
- Respect deterministic track ordering, opacity, frame dimensions, output timestamps and duration selection.
- Rasterize transitions between outgoing and incoming frames, including dissolves, fades, dips, wipes, iris/radial masks, pushes, slides, zooms, blur dissolves and luma fades.
- Validate frame storage, dimensions, opacity and transition progress; fail closed on invalid input.
- Provide a deterministic CPU reference implementation suitable for correctness tests and future accelerated backends.

## Ownership boundaries

- System 70 TimelineClips owns the timeline document, track/clip placement, edit operations, timeline timebase, transition definitions and playback scheduling. It calls this module to render the composited frame; it does not own or duplicate the compositor implementation.
- System 76 owns evaluation of the supplied ordered layers and the pixel output for composition/transitions. It does not own timeline document state, clip editing, source media decoding, visual-effect stacks, color grading or audio mixing.
- Timeline transition enum/data contracts remain defined by TimelineClips and are consumed through its public header. This is a dependency, not duplicate ownership.

## Layout

- include/GPlatform/Timeline/TimelineVideoCompositionRuntime.hpp: public composition API.
- src/Timeline/TimelineVideoCompositionRuntime.cpp: CPU layer compositor and transition rasterizer.
- tests/TimelineVideoCompositionTests.cpp: composition, transition and invalid-input tests.
- CMakeLists.txt: standalone GPlatformVideoComposition library target.

## Build integration

The root runtime links GPlatformVideoComposition as a public dependency. The implementation is compiled exactly once by this module; timeline consumers receive its public include directory through the target dependency. The repository root registers the module's tests.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
