# 3D Viewport (System 48)

The single authoritative implementation of the editor's 3D viewport.

## Responsibilities
- Native Direct3D 11 viewport window, swap-chain/device lifecycle and resize.
- Scene rendering and editor overlays.
- Perspective camera orbit, zoom/distance control and viewport mouse interaction.
- Scene/entity and modeling-element picking, selection and transform gizmos.
- Model and mesh preview integration.
- Video-frame preview presentation on the viewport/render thread.

## Layout
- `include/GPlatform/Renderer/D3D11Viewport.hpp`: public viewport API and state.
- `src/D3D11Viewport.cpp`: implementation.

## Integration
The editor host remains in `include/GPlatform/Editor/EditorPanels.hpp` and `src/Editor/EditorPanels.cpp`; it owns and invokes this module but is not a second viewport implementation. The root CMake configuration includes this module's public include directory and compiles its source from this directory.

This directory is the sole authoritative home for System 48. Do not add parallel implementations elsewhere.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 5 may depend on systems in Level 5 and all lower levels (Levels 1 through 4). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
