# System 49 — Runtime Renderer

This is the single authoritative module for standalone game rendering and the `GPlatformPlayer` executable. It runs the game without linking the editor or editor panels.

## Ownership

- `include/GPlatform/Renderer/D3D11RuntimeRenderer.hpp`: standalone renderer public API.
- `include/GPlatform/Renderer/RuntimeAssetResolver.hpp`: runtime project asset-to-GPU synchronization API.
- `src/Renderer/D3D11RuntimeRenderer.cpp`: D3D11 device-backed frame rendering, resize, presentation and shutdown.
- `src/Renderer/RuntimeAssetResolver.cpp`: project model/material/texture resolution and GPU cache lifecycle.
- `src/PlayerMain.cpp`: independent Win32 player host, project/package loading, game input, runtime frame loop and window lifecycle.
- `CMakeLists.txt`: owns `GPlatformD3D11RuntimeRenderer` and `GPlatformPlayer` targets.

## Build integration

The parent build adds this directory as a CMake subdirectory after the shared D3D11 render core and model-rendering dependencies are declared. The player target links the runtime renderer and engine runtime only; it does not link `GPlatform` (the editor executable).

## Authority rule

No Runtime Renderer implementation or Player host source is maintained elsewhere in the repository. Shared rendering primitives remain in their own engine modules and are consumed as dependencies, not duplicated here.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 5 may depend on systems in Level 5 and all lower levels (Levels 1 through 4). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
