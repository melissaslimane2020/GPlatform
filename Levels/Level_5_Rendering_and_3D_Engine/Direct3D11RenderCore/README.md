# System 43 — Direct3D 11 Render Core

This directory is the sole authoritative home of the GPlatform Direct3D 11 render-core implementation.

## Scope

- Direct3D 11 device and immediate/deferred-context ownership.
- DXGI presentation and swap-chain lifecycle.
- Render-core viewport and frame presentation.
- Runtime and scene rendering adapters.
- D3D11 video-frame presentation.

## Layout

- `include/GPlatform/Renderer/`: public D3D11 interfaces.
- `src/Renderer/`: implementation units.

## Authoritative sources

All System 43 implementation files are maintained here. The former top-level `include/GPlatform/Renderer/D3D11*` and `src/Renderer/D3D11*` locations are retired. Build integration that needs these files must reference this module.

## Build integration

The repository root CMake configuration references the moved viewport implementation from this directory. Public headers are rooted at this module's `include` directory; consumers should add that directory to their include search path. The sibling `RenderQuality` module is added here as an independently buildable CPU reference and image-quality regression target.

## Ownership boundary

This module owns D3D11 device/render-core lifecycle, swap-chain and frame-presentation responsibilities. Higher-level rendering systems may consume its public interfaces but must not define competing D3D11 core implementations.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 5 may depend on systems in Level 5 and all lower levels (Levels 1 through 4). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.

## Implemented GPU lifetime and device-recovery contract

The D3D11 core owns a render-thread submission/retirement queue:

- Producers may enqueue upload or resource commands from worker threads. Commands execute FIFO on the render thread through the immediate context.
- Each submitted batch ends with a reusable `D3D11_QUERY_EVENT`. At most one batch is in flight; the next batch is not submitted until `GetData` reports completion, so the event query is never reused while pending. This conservative policy prioritizes provable lifetime ordering over queue depth.
- GPU COM references and caller-supplied `shared_ptr<void>` CPU payloads remain retained by the in-flight batch until the event query completes.
- Resize waits for the queue to become idle before releasing size-dependent render targets. Healthy shutdown drains pending work and fences before notifying resource owners to release their objects. Device-loss abandonment drops obsolete device-bound work and references because that device can no longer execute it.
- The runtime video presenter defers old frame textures/views and presenter pipeline objects through the same queue, and registers loss/recreation callbacks so its GPU objects are rebuilt after a successful device recovery.
- `Present` and `ResizeBuffers` classify removed/reset/hung device results. `DeviceFailureReason()` exposes the removed reason when available.
- `RecoverDevice()` recreates the D3D11 device, swap chain, back-buffer and depth resources, increments the device generation, and invokes registered resource-owner callbacks. Owners must release old-generation objects in `onLost` and rebuild from their authoritative CPU/asset source after recovery.

### Queue usage

Call `core.GpuLifetime().Enqueue(...)` from producer threads for operations that must execute on the render thread. Call `Retire(ComPtr<IUnknown>)` for a GPU object and `Retire(shared_ptr<void>)` for CPU-side payloads after their final submitted use. The render loop calls `Present`, which processes the queue and polls the event query. `Process` and `WaitIdle` are render-thread-only.

## HDR, lighting, shadows and post-processing verification boundary

The D3D11 device core currently creates an SDR `R8G8B8A8_UNORM` swap chain and a depth/stencil target. This is not evidence of an end-to-end HDR presentation path or GPU shadow/post-processing passes. The sibling `RenderQuality` module provides a deterministic CPU reference for linear HDR values, diffuse lighting, PCF shadow visibility, exposure, bloom, tone mapping, sRGB output conversion, luminance/clipping diagnostics and PSNR image regression. It is a quality oracle, not a GPU implementation. HDR swap-chain/output color-space negotiation, floating-point GPU scene targets, GPU lighting and shadow passes, post-processing integration and hardware image validation remain explicitly unverified.

### Verification status

`GPlatformD3D11GpuLifetimeTests` is registered when `GPLATFORM_BUILD_TESTS=ON`. It covers worker-thread submission ordering, render-thread execution, CPU/GPU retention through an event-query fence, wrong-thread rejection, injected device-loss transition and device recreation callbacks through the hardware-first/WARP-fallback path. These tests must be built and run on a Windows toolchain; injected device loss is not a substitute for physical driver-removal testing. The new CPU reference tests are registered as `GPlatform.RenderQuality` and can validate deterministic rendering math independently of a GPU.

### D3D11 hardware capability query

`D3D11RenderCore::QueryCapabilities()` now reports independently queried support for FP16 render-target creation, FP16 shader sampling, D32 depth/stencil textures, Shader Model 5, an active HDR10 monitor, and HDR10 swap-chain presentation support. Monitor capability and swap-chain presentation capability are intentionally separate. These flags describe the active device/output only; they do not assert that the scene renderer currently owns an FP16 scene target or executes GPU lighting, shadow, bloom, or tone-mapping passes.
