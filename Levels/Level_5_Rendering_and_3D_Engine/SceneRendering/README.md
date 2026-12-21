# SceneRendering

## Responsibility

SceneRendering is the backend-neutral Level 5 boundary between the immutable
Level 3 render snapshot and graphics-specific renderer implementations.

It consumes `GPlatform::Scene::RenderSnapshot` and produces a
`GPlatform::Renderer::RenderItemBatch`. The batch preserves the source world
identity, frame number and journal cursor, and copies each item's entity handle,
world transform, mesh/material identifiers and asset references, and optional
world-space bounds.

## Ownership and dependency direction

- Level 3 owns `RenderSnapshot` and all World/ECS capture operations.
- Level 5 SceneRendering owns `RenderItem`, `RenderItemBatch` and
  `RenderItemExtractor`.
- D3D11, D3D12 and Vulkan implementations may consume the resulting batch,
  but are not dependencies of this module.
- SceneRendering never queries or modifies World, resolves/loads assets,
  creates GPU resources, or calls a graphics API.

The target `GPlatformSceneRendering` links to `GPlatformRuntime` only to
consume Level 3's published snapshot contract and its owning include paths.
It exports its own public headers from this system's `include/` directory.

## Contract

`RenderItemExtractor::Extract(const Scene::RenderSnapshot&)` is a deterministic
value conversion. It preserves snapshot order and provenance and returns one
RenderItem for every RenderSnapshotItem. Missing material references and
missing bounds remain explicitly absent; no identifiers or bounds are fabricated.

The returned batch owns copies of all string/reference/matrix/bounds values.
It does not retain a pointer or reference to the snapshot, so the batch remains
valid independently of later World mutations or snapshot lifetime.

## Build and tests

The owning CMake target is `GPlatformSceneRendering`, with alias
`GPlatform::SceneRendering`. When `GPLATFORM_BUILD_TESTS=ON`, the
`GPlatformSceneRenderingTests` executable verifies metadata preservation,
asset identity, world transforms, bounds, snapshot independence and empty input.
