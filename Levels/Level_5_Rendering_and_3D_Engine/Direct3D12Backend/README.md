# Direct3D 12 Backend

This module adds a real Direct3D 12 device backend under Level 5. It is deliberately independent of the existing D3D11 device, swap chain, viewport, model renderer, and runtime renderer. It does not create a second D3D11 core or silently route D3D11 consumers through D3D12.

## Public contract

- `IRenderBackend.hpp` defines the API-neutral lifecycle, upload-buffer, resource-handle, submission, fence-wait, and device-generation contract.
- `D3D11BackendAdapter` adapts the existing externally-owned `D3D11RenderCore` and its `D3D11GpuLifetime` queue to that contract.
- `D3D12Backend` owns its D3D12 device, direct command queue, fence, event, upload buffers, and deferred-retirement queue.

Resource handles carry both an ID and device generation. A handle from an earlier device generation is rejected. `MappedData` exposes the persistently mapped CPU address for upload-buffer writes; that address is borrowed and becomes invalid when its handle is retired or the backend shuts down. Callers must not overwrite bytes while submitted GPU work may still read them; use fence-aware reuse or a ring-buffer strategy. Resource retirement is associated with the last fence signaled after submitted work; resources remain retained until that fence completes. D3D12 command lists must be submitted through `Execute`, which executes them on the owned queue and signals the completion fence immediately afterward. `WaitIdle` inserts a new fence point and waits with a caller-supplied timeout.

## Current implementation boundary

Implemented: hardware-device creation with WARP fallback, optional forced-WARP mode for tests, direct queue creation, fence/event synchronization, CPU-visible upload-buffer allocation and mapping, generation-checked handles, deferred resource destruction, command-list execution, bounded fence waits, and explicit shutdown.

Not yet implemented: DXGI swap-chain/presentation ownership, graphics/compute pipeline-state construction, descriptor-heap allocation, default-heap/static GPU buffers with staging copies, textures, render targets, shader compilation, D3D12 model rendering, or migration of the editor/player consumers. The module is a functional low-level backend foundation, not a complete D3D12 renderer. Unsupported resource classes are not advertised by the common contract.

## Threading and lifetime

Initialization binds the D3D12 backend to the calling render thread. Device creation, resource creation/retirement, command-list execution, fence submission/wait, and shutdown are render-thread operations. A command list and every resource it references must remain valid until its following queue fence completes. Retiring a resource before submitting the commands that use it is a caller error. The D3D11 adapter delegates thread enforcement to the existing `D3D11GpuLifetime` contract.

The D3D12 backend must be shut down before its native resources or command lists are used again. Device-loss recovery is not automatic in this initial backend; recreate the backend explicitly and rebuild resources from their owning CPU-side sources. The D3D11 adapter must be shut down before its referenced `D3D11RenderCore` is destroyed.

## Build and verification

The root CMake project builds `GPlatformRenderingBackend` after `GPlatformD3D11RenderCore`. With `GPLATFORM_BUILD_TESTS=ON`, `GPlatformD3D12BackendTests` creates a WARP device, allocates and inspects a real D3D12 upload buffer, submits and waits for a fence, retires the resource, and checks stale-handle rejection. This test must run on Windows with the Windows SDK and D3D12 runtime; adding the test does not itself mean it has been built or executed.
