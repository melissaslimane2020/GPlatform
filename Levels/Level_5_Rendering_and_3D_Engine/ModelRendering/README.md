# System 45 — Model Rendering

This directory is the sole authoritative home of GPlatform's model-rendering implementation.

## Responsibilities

- Convert project mesh vertex data into GPU vertex buffers.
- Upload index data into GPU index buffers and validate index references.
- Retain GPU model resources keyed by stable asset GUIDs.
- Bind model materials and textures and submit indexed drawing commands.
- Resolve scene model/material/texture references through the runtime asset provider.
- Synchronize GPU cache entries with the scene's currently referenced assets and release stale resources.
- Own preview-mesh upload and deterministic GPU resource cleanup.

## Authoritative layout

- `include/GPlatform/Renderer/D3D11SceneRenderer.hpp` — renderer-facing model and scene submission API.
- `src/Renderer/D3D11SceneRenderer.cpp` — vertex/index buffer creation, model/material/texture GPU resources, and draw submission.
- `include/GPlatform/Renderer/RuntimeAssetResolver.hpp` — runtime asset-reference synchronization contract.
- `src/Renderer/RuntimeAssetResolver.cpp` — GUID resolution, cache synchronization, and stale-resource cleanup.
- `CMakeLists.txt` — the `GPlatformModelRendering` library target.

## Ownership boundaries

Level 2 remains authoritative for source assets and their GUIDs. Level 3 remains authoritative for scenes and entity components. Level 4 remains authoritative for editable mesh data. The Direct3D 11 Render Core remains responsible for device, context, swap-chain, and frame-target ownership. This module owns only model rendering and renderer-side GPU representations.

## Single source of truth

The four implementation files listed above are stored only in this directory. The former `SceneRenderer/` directory and the former Level 2 runtime-resolver source location are not alternate implementations.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 5 may depend on systems in Level 5 and all lower levels (Levels 1 through 4). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
