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
- Level 5 SceneRendering owns `RenderItem`, `RenderItemBatch`,
  `RenderItemExtractor`, `RenderQueueMetadata`, `RenderQueue` and
  `RenderQueueBuilder`.
- D3D11, D3D12 and Vulkan implementations may consume the resulting batch and
  queues, but are not dependencies of this module.
- SceneRendering never queries or modifies World, resolves/loads assets,
  creates GPU resources, or calls a graphics API.

The target `GPlatformSceneRendering` links to `GPlatformRuntime` only to
consume Level 3's published snapshot contract and its owning include paths.
It exports its own public headers from this system's `include/` directory.
The queue builder implementation is compiled from
`Submission/RenderQueueBuilder.cpp` into this same owning target.

## Snapshot extraction contract

`RenderItemExtractor::Extract(const Scene::RenderSnapshot&)` is a deterministic
value conversion. It preserves snapshot order and provenance and returns one
RenderItem for every RenderSnapshotItem. Missing material references and
missing bounds remain explicitly absent; no identifiers or bounds are fabricated.

The returned batch owns copies of all string/reference/matrix/bounds values.
It does not retain a pointer or reference to the snapshot, so the batch remains
valid independently of later World mutations or snapshot lifetime.

## Render queue contract

The render front-end supplies one `RenderQueueMetadata` record for each item
in the immutable `RenderItemBatch`. The metadata contains the resolved
pipeline key, material key, positive linear camera distance and transparency
classification. This keeps backend/material resolution outside the queue
builder while giving sorting explicit, frame-local inputs.

`RenderQueueBuilder::Build` returns indices into the original batch, so it
does not duplicate render-item data or change ownership. Every input item is
placed in exactly one queue:

- Opaque items sort by pipeline, then material, then increasing camera depth.
  This groups compatible state and places nearer geometry first within a group.
- Transparent items sort by decreasing camera depth (back-to-front). Pipeline
  and material grouping is deliberately not applied to blended items because
  it can change alpha-compositing results. A stable sort preserves original
  submission order for equal depths.

A metadata count mismatch, negative depth or non-finite camera depth is rejected
with `std::invalid_argument`; invalid values are never allowed into a comparator
that requires a strict weak ordering.

## Build and tests

The owning CMake target is `GPlatformSceneRendering`, with alias
`GPlatform::SceneRendering`. When `GPLATFORM_BUILD_TESTS=ON`, the
`GPlatformSceneRenderingTests` executable verifies snapshot metadata,
asset identity, world transforms, bounds, snapshot independence and empty input.
The separate `GPlatformRenderQueueBuilderTests` executable verifies opaque
pipeline/material/depth ordering, transparent back-to-front ordering and
equal-depth stability, complete item partitioning, invalid metadata rejection
and empty input.
