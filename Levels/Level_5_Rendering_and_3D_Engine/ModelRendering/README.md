# System 45 — Model Rendering

This directory is the sole authoritative home of GPlatform's model/scene GPU
representation and draw-submission implementation.

## Responsibilities

- Convert project mesh vertex data into GPU vertex buffers.
- Upload index data into GPU index buffers and validate index references.
- Retain GPU model resources keyed by stable asset identifiers.
- Bind model materials and textures and submit indexed drawing commands.
- Accept model, material, and texture payloads from its runtime/editor consumers.
- Own preview-mesh upload and deterministic cleanup of its GPU resources.
- Render scene content through the shared Direct3D 11 Render Core supplied by
  its caller.

This module owns renderer-side representations and drawing. It does not own
project asset identity/registry, runtime snapshot loading, the D3D11 device or
swap chain, or editor viewport interaction.

## Authoritative layout

- `include/GPlatform/Renderer/D3D11SceneRenderer.hpp` — renderer-facing model
  and scene submission API.
- `src/Renderer/D3D11SceneRenderer.cpp` — vertex/index buffer creation,
  model/material/texture GPU resources, and draw submission.
- `CMakeLists.txt` — the `GPlatformModelRendering` library target.

The runtime asset synchronization contract is owned by **RuntimeRenderer**, not
by ModelRendering:

- `RuntimeRenderer/include/GPlatform/Renderer/RuntimeAssetResolver.hpp`
- `RuntimeRenderer/src/Renderer/RuntimeAssetResolver.cpp`

RuntimeRenderer's resolver reads runtime project snapshots, requests CPU asset
residency, and supplies completed payloads to this module through the
`D3D11SceneRenderer` public methods. ModelRendering does not contain a second
resolver or asset registry.

## Build and integration

The `GPlatformModelRendering` target depends on `GPlatformRuntime` and
`GPlatformD3D11RenderCore`. RuntimeRenderer and Viewport3D construct a
`D3D11SceneRenderer` with a reference to their active `D3D11RenderCore`;
the caller owns and initializes the core and controls frame boundaries.

## Ownership boundaries

Level 2 remains authoritative for source assets and their identifiers. Level 3
remains authoritative for scenes and entity components. Level 4 remains
authoritative for editable mesh data. Direct3D11RenderCore remains responsible
for device, context, swap-chain, frame-target, and shared GPU-lifetime
ownership. RuntimeRenderer owns runtime snapshot-to-asset synchronization.
Viewport3D owns editor viewport interaction. ModelRendering owns only model
rendering and renderer-side GPU representations.

## Single source of truth

`D3D11SceneRenderer` is implemented only in this module. Runtime asset
resolution is implemented only in RuntimeRenderer. The former
`SceneRenderer/` directory and former Level 2 runtime-resolver source location
are not alternate implementations.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 5 may depend on systems in Level 5 and all lower levels (Levels 1 through 4). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
