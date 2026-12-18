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

The repository root CMake configuration references the moved viewport implementation from this directory. Public headers are rooted at this module's `include` directory; consumers should add that directory to their include search path.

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

The D3D11 core now owns a render-thread submission/retirement queue:

- Producers may enqueue upload or resource commands from worker threads. Commands execute FIFO on the render thread through the immediate context.
- Each submitted batch ends with a reusable `D3D11_QUERY_EVENT`. At most one batch is in flight; the next batch is not submitted until `GetData` reports completion, so the event query is never reused while pending. This conservative policy prioritizes provable lifetime ordering over queue depth.
- GPU COM references and caller-supplied `shared_ptr<void>` CPU payloads remain retained by the in-flight batch until the event query completes.
- Resize waits for the queue to become idle before releasing size-dependent render targets. Healthy shutdown drains pending work and fences before notifying resource owners to release their objects. Device-loss abandonment drops obsolete device-bound work and references because that device can no longer execute it.
- The runtime video presenter now defers old frame textures/views and presenter pipeline objects through the same queue, and registers loss/recreation callbacks so its GPU objects are rebuilt after a successful device recovery.
- `Present` and `ResizeBuffers` classify removed/reset/hung device results. `DeviceFailureReason()` exposes the removed reason when available.
- `RecoverDevice()` recreates the D3D11 device, swap chain, back-buffer and depth resources, increments the device generation, and invokes registered resource-owner callbacks. Owners must release old-generation objects in `onLost` and rebuild from their authoritative CPU/asset source in `onRestored`. The core cannot infer or reload arbitrary higher-level asset data by itself.

### Queue usage

Call `core.GpuLifetime().Enqueue(...)` from producer threads for operations that must execute on the render thread. Call `Retire(ComPtr<IUnknown>)` for a GPU object and `Retire(shared_ptr<void>)` for CPU-side payloads after their final submitted use. The render loop calls `Present`, which processes the queue and polls the event query. `Process` and `WaitIdle` are render-thread-only.

### Verification status

`GPlatformD3D11GpuLifetimeTests` is registered when `GPLATFORM_BUILD_TESTS=ON`. It covers worker-thread submission ordering, render-thread execution, CPU/GPU retention through an event-query fence, wrong-thread rejection, injected device-loss transition, and device recreation callbacks through the core's hardware-first/WARP-fallback path. The suite now also exercises repeated WARP swap-chain resize/target recreation, verifies that invalid zero-size resize requests preserve the last valid target set, and creates a real vertex buffer from the newly restored device inside the resource-owner callback. These tests have been added but have **not** been built or run in this change. Injected device loss validates the recovery state machine; it is not a substitute for physical driver-removal testing on hardware. Resize rollback is attempted if the swap chain accepts new dimensions but a dependent back-buffer/depth target cannot be recreated; if rollback also fails, the core enters the device-recovery path rather than exposing a partially initialized target set.
