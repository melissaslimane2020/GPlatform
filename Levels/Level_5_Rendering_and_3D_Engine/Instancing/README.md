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

The CPU batch is deliberately graphics-API neutral. The D3D11 adapter in
`GPlatformD3D11Instancing` creates and updates a dynamic per-instance vertex
buffer, invokes the caller's per-group state binder, binds the matrix stream at
input slot 1, and issues `DrawIndexedInstanced`. The caller's D3D11 input layout
must declare the four matrix float4 attributes as per-instance data with step
rate 1. The D3D12 adapter creates an upload-heap instance buffer through the backend,
updates its mapped contents, binds it at vertex slot 1 and issues
`DrawIndexedInstanced` with each group's first-instance offset. The Vulkan
mesh-resource owner exposes host-visible instance-buffer allocation/upload
and `vkCmdDrawIndexed` recording with first-instance and index-range arguments.
The Android OpenGLESBackend target compiles the shared builder and a GLES 3
executor that uploads the matrix stream, configures four divisor-1 attributes,
and issues `glDrawElementsInstanced` for each group. The caller binds the
program, VAO, mesh/index buffers and material through the group callback.

## Verification

With `GPLATFORM_BUILD_TESTS=ON`, the
`GPlatform.InstancedDrawBuilder` test checks deterministic material-safe
grouping, per-instance transform packing, provenance, empty input and
rejection of malformed metadata.
