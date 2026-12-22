# Instancing

## Ownership

Level 5 Instancing owns the backend-neutral transformation of frame-local
render items into instanced indexed-draw groups. It consumes Level 5
SceneRendering values and does not query Level 3 World state, load assets, or
own graphics API resources.

## Build contract

`GPlatformInstancing` publishes
`GPlatform/Renderer/InstancedDrawBuilder.hpp` and links to
`GPlatformSceneRendering`. The module is configured by the repository root
after SceneRendering and before graphics-specific consumers.

## Grouping and instance-buffer contract

The caller resolves each render item's pipeline, mesh, material and indexed
subrange into one `InstancedDrawMetadata` record. The builder groups only
items whose complete draw state matches: pipeline, mesh, material, first
index and index count. This prevents material state from leaking between
instances and avoids combining incompatible submeshes.

Each group references a contiguous range in the batch's tightly packed
`InstanceTransform` array. Each transform is a 16-byte-aligned, 64-byte
matrix record suitable for upload as a per-instance vertex stream or storage
buffer. `firstInstance` and `instanceCount` provide the draw arguments for
APIs with indexed-instanced commands. `sourceItemIndices` retains provenance
for picking, diagnostics and per-entity bookkeeping.

The output preserves world/frame/journal provenance from the immutable input
batch. Every source item appears exactly once. Invalid or incomplete metadata,
non-finite transforms, empty binding keys, zero index counts and 32-bit draw
range overflow are rejected before a backend can record GPU work.

## Backend integration boundary

The batch is deliberately graphics-API neutral. A backend uploads
`instanceBuffer` once for the frame (or uses its frame-ring allocation),
binds the instance stream/storage range, resolves each group's pipeline/mesh/
material bindings, and records one indexed-instanced draw per group. D3D11,
D3D12, GLES 3 and Vulkan expose the necessary low-level mechanisms, but their
existing scene submission paths are separate owners and must consume this
contract explicitly; this module never calls an API or fabricates a GPU handle.

## Verification

With `GPLATFORM_BUILD_TESTS=ON`, the
`GPlatform.InstancedDrawBuilder` test checks deterministic material-safe
grouping, per-instance transform packing, provenance, empty input and
rejection of malformed metadata.
