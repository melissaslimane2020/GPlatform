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
