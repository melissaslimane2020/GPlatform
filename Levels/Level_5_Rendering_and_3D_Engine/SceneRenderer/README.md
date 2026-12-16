# System 44 — Scene Renderer

This directory is the sole authoritative home of the GPlatform Scene Renderer implementation and its renderer-facing runtime asset synchronization.

## Scope

- Traverse enabled scene entities and consume their transform, model, material, and texture components.
- Resolve scene asset GUIDs to project mesh, material, and texture assets.
- Upload mesh vertex/index buffers and texture resources to the GPU.
- Cache GPU model, material, and texture resources and release them deterministically.
- Bind scene transforms, material constants, textures, and samplers and issue indexed draw calls.
- Keep scene rendering separate from device/swap-chain ownership and editor viewport interaction.

## Authoritative layout

- `include/GPlatform/Renderer/D3D11SceneRenderer.hpp` — public scene-rendering interface and GPU resource cache declarations.
- `src/Renderer/D3D11SceneRenderer.cpp` — scene traversal, GPU uploads, material/texture binding, and draw submission.
- `include/GPlatform/Renderer/RuntimeAssetResolver.hpp` — runtime asset-to-renderer synchronization contract.
- `src/Renderer/RuntimeAssetResolver.cpp` — runtime asset resolution and GPU cache lifecycle synchronization.

## Ownership boundary

System 44 owns scene entity rendering and the renderer-specific asset synchronization that feeds it. System 43 retains Direct3D 11 device, context, swap-chain, frame-target, and viewport/presentation ownership. Scene/world storage, mesh authoring, and project asset source data remain owned by their respective systems; this module consumes those contracts and owns only renderer-side GPU representations.

## Single source of truth

The four implementation files listed above are maintained only in this directory. Their former locations in `Direct3D11RenderCore` and `ResourceManagementPipeline` have been retired. No parallel Scene Renderer implementation is authoritative elsewhere.
