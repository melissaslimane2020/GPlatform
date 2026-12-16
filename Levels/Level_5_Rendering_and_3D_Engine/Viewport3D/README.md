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
