# System 43 — Direct3D 11 Render Core
## Official Technical Assessment, Professional Architecture and Implementation Roadmap

**Repository:** `melissaslimane2020/GPlatform`  
**Canonical module:** `Levels/Level_5_Rendering_and_3D_Engine/Direct3D11RenderCore/`  
**Target branch:** `main`  
**Document status:** Architecture and implementation plan; this document does not claim that planned capabilities are implemented.

---

## 1. Executive definition

Direct3D11RenderCore is the low-level Windows graphics backend and frame-presentation foundation for GPlatform. Its responsibility is to own and expose the Direct3D 11 device/context lifecycle, DXGI presentation chain, back-buffer/depth targets, resize and frame boundaries, and narrowly scoped GPU-resource creation facilities.

It is **not** intended to become the entire renderer. Scene traversal, render queues, materials, lighting, PBR, shadows, post-processing, editor tools, asset ownership and cross-platform policy belong to their respective systems. The render core should provide stable, explicit contracts to those systems without absorbing their responsibilities.

The intended production data path is:

`Scene / Renderable Data → Render Submission → D3D11 Backend → GPU Resources & Pipeline State → Render Passes → Frame Targets → Post Process → Swap Chain → Display`

The current implementation only covers a small foundational portion of this path. A successful initialization and a clear/present operation are not evidence of a complete production renderer.

## 2. What exists in the inspected module

The current module contains:

- `README.md`
- `include/GPlatform/Renderer/D3D11RenderCore.hpp`
- `src/Renderer/D3D11RenderCore.cpp`
- `include/GPlatform/Renderer/D3D11VideoFramePresenter.hpp`
- `src/Renderer/D3D11VideoFramePresenter.cpp`

### 2.1 D3D11RenderCore

The public class currently exposes:

- `Initialize(HWND, width, height)`
- `Resize(width, height)`
- `BeginFrame(clearColor)`
- `Present(vsync)`
- `Shutdown()`
- Creation helpers for buffers, 2D textures and shader-resource views
- Accessors for the device, immediate context, current render target, depth target and depth state
- `IsReady()` as a basic object-presence check

The implementation currently:

1. Creates a D3D11 device, immediate context and DXGI swap chain.
2. Tries hardware device creation, then retries with WARP if that fails.
3. Requests feature levels 11_0, 10_1 and 10_0.
4. Uses a two-buffer, windowed swap chain with `DXGI_FORMAT_R8G8B8A8_UNORM` and `DXGI_SWAP_EFFECT_DISCARD`.
5. Creates a back-buffer render-target view.
6. Creates a D24_UNORM_S8_UINT depth texture/view and a LESS depth state.
7. Binds and clears the back buffer and depth/stencil at frame start.
8. Resizes the swap chain and recreates the back-buffer/depth resources.
9. Uses WRL `ComPtr` for COM object ownership.

### 2.2 D3D11VideoFramePresenter

The current video presenter:

- Compiles a small embedded vertex/pixel shader at initialization.
- Creates a full-screen triangle-list vertex buffer, input layout and linear clamp sampler.
- Creates a BGRA8 texture and shader-resource view for a decoded video frame.
- Validates basic frame dimensions, stride and input byte count before upload.
- Uploads decoded pixels with `UpdateSubresource`.
- Draws the video texture into the active render-core target.

This is a useful narrow presentation adapter, but it is not yet a general video color-management, HDR, YUV conversion, asynchronous upload or media scheduling system.

## 3. Current assessment: strengths and gaps

### 3.1 Strengths already visible in source

- COM resources use RAII through WRL `ComPtr`.
- Initialization rejects a null window, zero dimensions and duplicate device initialization.
- Device creation has a WARP fallback.
- Frame begin checks readiness and the clear-color pointer.
- Resize releases references to back-buffer/depth resources before calling `ResizeBuffers`.
- Texture creation uses temporary candidate objects before replacing the current video texture.
- Video upload checks dimensions, stride and the required source byte count.
- The module has a clear ownership statement in its README and follows Level 5's dependency direction.

### 3.2 High-priority correctness and robustness gaps

These are observations from the inspected source, not assumptions about other systems:

1. **Device-loss handling is incomplete.** The return value from `Present` is discarded. `DXGI_ERROR_DEVICE_REMOVED` and `DXGI_ERROR_DEVICE_RESET` are not surfaced with removal diagnostics or a recovery state machine.
2. **Swap-chain lifecycle is legacy/basic.** The current swap effect is DISCARD. A modernized DXGI path should evaluate flip-model presentation, frame-latency controls and tearing only when supported and explicitly configured.
3. **Feature-level result is discarded.** The selected feature level is local and is not exposed as a capability report. The fallback path should record whether hardware or WARP was selected and why.
4. **No structured diagnostics contract exists in this class.** Failures collapse to `bool`; callers cannot distinguish invalid input, unsupported capability, allocation failure, device loss or API failure.
5. **No explicit GPU capability profile exists.** Format support, multisampling, maximum dimensions, feature level, adapter identity and optional DXGI features are not published.
6. **No render-target abstraction beyond the back buffer exists.** There is no owned family of off-screen targets, HDR targets, MSAA targets, resolve targets or ping-pong post-process targets in this module.
7. **No frame/pass orchestration contract exists here.** The class clears and binds a target, but does not own a pass graph, resource transitions/hazards policy, pass validation or frame graph.
8. **No explicit thread-affinity contract is enforced.** Immediate-context operations should be render-thread-owned. Resource creation may use the device from controlled worker paths, but immediate-context calls must not be scattered across threads.
9. **Resize failure can leave a partially dismantled core.** The old views are released before `ResizeBuffers`; if resize or recreation fails, there is no explicit suspended/recovery state or transactional target replacement.
10. **Initialization and shutdown are not represented as a state machine.** A richer lifecycle is needed for window suspension, zero-size minimization, device loss, recovery and orderly shutdown.
11. **Public raw COM accessors weaken ownership boundaries.** They are useful for backend consumers but allow uncontrolled state mutation and resource lifetime coupling. Prefer narrow backend interfaces and scoped access where practical.
12. **No module-local tests or build definition were present in the inspected module directory listing.** Root build integration exists elsewhere, but the module should own a focused target/test contract where the repository's CMake architecture permits it.
13. **Video upload semantics need stronger contracts.** The current API accepts a decoded sample but needs explicit pixel format, row pitch, orientation, color primaries, transfer function, range, timestamp and lifetime semantics. Negative stride is rejected; that limitation should be explicit or supported deliberately.
14. **Video presenter does not restore all prior pipeline state.** It changes IA, VS, PS, sampler, SRV, blend and depth state. It restores only depth state and unbinds its SRV. It should use a render-state cache/command contract or restore every state it changes.
15. **Embedded shader source is not a maintainable shader pipeline.** Shader compilation, diagnostics, cache keys, reflection, include handling, versioning and hot reload should move to the renderer's shader-management system.
16. **No explicit color-space contract exists.** The swap-chain format is UNORM; there is no declared linear/sRGB policy, transfer conversion, HDR output mode or output color-space negotiation.
17. **No MSAA policy exists.** Sample count is fixed at one. Capability queries and explicit resolve behavior are required before multisampling is introduced.
18. **No debug-layer policy is visible.** Debug builds should request the D3D11 debug layer when installed, collect InfoQueue messages and fail tests on severe validation errors where feasible.
19. **No telemetry or profiling hooks are visible.** CPU submission duration, GPU timings, present timing, memory estimates, draw/dispatch counts and device events need a stable diagnostics interface.
20. **No resource naming/labels are visible.** D3D object names should be assigned for PIX/Visual Studio/RenderDoc-oriented diagnostics where supported.

### 3.3 Scope distinction

The module README describes ownership of device/render-core lifecycle, swap chain and frame presentation. It does not prove that all of those capabilities are production complete. Likewise, features such as PBR, clustered lighting, shadow systems, HDR post-processing, GPU-driven rendering and editor viewport integration must not be claimed as part of this module unless their owning implementations and end-to-end integration are verified.

---

## 4. Target architecture

The target is a modular D3D11 backend with strict separation of policy and mechanism. Keep Direct3D types inside the Windows backend boundary wherever possible.

### 4.1 Recommended internal layout

The following is a proposed layout, not a statement that these files currently exist:

```text
Direct3D11RenderCore/
├── README.md
├── ARCHITECTURE_AND_ROADMAP.md
├── CMakeLists.txt                         # proposed module-owned build target
├── include/GPlatform/Renderer/D3D11/
│   ├── D3D11RenderCore.hpp
│   ├── D3D11Device.hpp
│   ├── D3D11DeviceCapabilities.hpp
│   ├── D3D11Diagnostics.hpp
│   ├── D3D11SwapChain.hpp
│   ├── D3D11FrameContext.hpp
│   ├── D3D11RenderTarget.hpp
│   ├── D3D11DepthTarget.hpp
│   ├── D3D11ResourceFactory.hpp
│   ├── D3D11StateCache.hpp
│   ├── D3D11DebugLayer.hpp
│   ├── D3D11DeviceRecovery.hpp
│   └── D3D11BackendTypes.hpp
├── src/
│   ├── Device/
│   │   ├── D3D11Device.cpp
│   │   ├── D3D11DeviceCapabilities.cpp
│   │   ├── D3D11Diagnostics.cpp
│   │   ├── D3D11DebugLayer.cpp
│   │   └── D3D11DeviceRecovery.cpp
│   ├── Presentation/
│   │   ├── D3D11SwapChain.cpp
│   │   └── D3D11FrameContext.cpp
│   ├── Targets/
│   │   ├── D3D11RenderTarget.cpp
│   │   └── D3D11DepthTarget.cpp
│   ├── Resources/
│   │   ├── D3D11ResourceFactory.cpp
│   │   └── D3D11StateCache.cpp
│   └── Renderer/
│       ├── D3D11RenderCore.cpp
│       └── D3D11VideoFramePresenter.cpp
├── tests/
│   ├── D3D11DeviceLifecycleTests.cpp
│   ├── D3D11ResizeAndRecoveryTests.cpp
│   ├── D3D11RenderTargetTests.cpp
│   ├── D3D11CapabilityTests.cpp
│   ├── D3D11VideoPresenterTests.cpp
│   ├── D3D11StateIsolationTests.cpp
│   └── D3D11WARPIntegrationTests.cpp
└── docs/
    ├── DEVICE_LIFECYCLE.md
    ├── RESOURCE_OWNERSHIP.md
    ├── COLOR_AND_HDR_CONTRACT.md
    └── PERFORMANCE_BUDGETS.md
```

Do not create every proposed file as an empty placeholder. Introduce each unit only with a concrete implementation, public contract, build integration and tests. Preserve existing public include paths or provide a deliberate compatibility migration.

### 4.2 Core components and ownership

| Component | Sole responsibility |
|---|---|
| Device manager | Create and own ID3D11Device, immediate context, adapter identity and selected feature level |
| Capability profile | Query and publish supported formats, sample counts, limits and optional features |
| Swap-chain manager | Own DXGI factory/swap-chain configuration, resize, present policy and output color space |
| Frame context | Define BeginFrame/EndFrame, frame index, dimensions, timing and frame-scoped diagnostics |
| Render-target manager | Create/validate off-screen color/depth targets and resolve resources |
| Resource factory | Create buffers, textures, views and samplers with validated descriptors |
| State cache | Avoid redundant pipeline state calls and define state ownership between passes |
| Diagnostics | Return structured errors, D3D debug messages, device-removal reason and capability report |
| Recovery manager | Coordinate device-loss teardown/recreation and notify dependent GPU-resource owners |
| Video presenter | Consume decoded frames under a documented pixel/color contract and draw through an explicit pass |

### 4.3 Public API direction

Prefer a stable backend-neutral contract above the D3D11 implementation, with D3D11-specific interfaces confined to the backend module. The API should express intent rather than expose arbitrary raw state:

- `Initialize(RenderSurfaceDesc, DeviceOptions) -> Result<DeviceInfo, RenderError>`
- `BeginFrame(FrameOptions) -> Result<FrameContext, RenderError>`
- `CreateRenderTarget(RenderTargetDesc) -> Result<RenderTargetHandle, RenderError>`
- `EndFrame(PresentOptions) -> Result<PresentResult, RenderError>`
- `Resize(RenderSurfaceSize) -> Result<void, RenderError>`
- `GetCapabilities() -> DeviceCapabilities`
- `GetDiagnostics() -> RenderDiagnosticsSnapshot`
- `RecoverDevice() -> Result<RecoveryReport, RenderError>`

These are conceptual signatures. Align actual types with GPlatform's established Result/error/logging/resource conventions instead of introducing competing foundational abstractions.

### 4.4 Lifecycle state machine

Use explicit states:

`Uninitialized → CreatingDevice → Ready → FrameActive → Ready`

Exceptional paths:

- `Ready → Suspended` when the window is minimized or dimensions are zero.
- `Ready/FrameActive → DeviceLost` on removal/reset.
- `DeviceLost → Recovering → Ready` after device and dependent resources are recreated.
- Any state → `ShuttingDown → Uninitialized`.

Reject invalid transitions deterministically. A minimized window must not create zero-sized textures or spin in a failed resize loop.

---

## 5. Rendering and presentation requirements

### 5.1 Device and adapter selection

- Enumerate/select adapters through DXGI when adapter preference matters.
- Record vendor/device IDs, adapter description, dedicated/shared memory estimates, driver version where available, selected feature level and whether WARP is active.
- Keep hardware-first and WARP fallback policy configurable. WARP is a compatibility/testing fallback, not a silent performance-equivalent replacement.
- Consider D3D11 device creation flags for debug, BGRA support and optional threading only after validating intended usage.
- Query optional interfaces (for example ID3D11Device1) rather than assuming they exist.
- Keep feature-level support distinct from API revision and optional DXGI capabilities.

### 5.2 Swap chain

- Prefer a flip-model swap effect (`FLIP_DISCARD` or `FLIP_SEQUENTIAL`) when the target OS/runtime and window integration support it.
- Use a deliberate buffer count and frame-latency policy; do not blindly copy a single configuration to every display path.
- Support window resize, DPI changes, fullscreen/windowed transitions and monitor changes without leaking old back-buffer references.
- Handle occlusion and minimized-window behavior.
- Check every `Present` HRESULT and classify occlusion, device removal/reset and fatal presentation failures.
- Enable tearing only when DXGI capability checks and swap-chain flags allow it, and only when the chosen presentation mode requests it.
- Keep vsync policy configurable per viewport/output.

### 5.3 Render targets and depth

- Provide typed descriptors for dimensions, format, mip count, array size, sample count, usage and bind flags.
- Validate format support with `CheckFormatSupport` and multisample quality with `CheckMultisampleQualityLevels`.
- Validate resource/view compatibility before publishing a target.
- Create color, depth/stencil, shader-resource and unordered-access views only when the format supports the requested usage.
- Prevent read/write hazards (a texture must not remain bound as an SRV while simultaneously bound as an output).
- Support MSAA with explicit resolve to a compatible single-sample target.
- Recreate all size-dependent targets transactionally on resize.
- Expose completeness/creation diagnostics with the failing descriptor and HRESULT.

### 5.4 Color management and HDR

The back buffer currently uses `R8G8B8A8_UNORM`. That is a basic SDR presentation format, not an HDR pipeline.

Target behavior:

- Keep lighting and intermediate scene composition in linear-light space.
- Use a floating-point scene target such as `R16G16B16A16_FLOAT` when supported and appropriate; evaluate `R32G32B32A32_FLOAT` only for justified precision requirements because of bandwidth/memory cost.
- Do not clamp HDR radiance to [0,1] before tone mapping.
- Define the swap-chain output transfer function and color space explicitly.
- Support SDR output first with correct sRGB encoding; add HDR10/scRGB only after output capability negotiation and display validation.
- Add exposure (manual and automatic), temporal adaptation and configurable tone mapping (for example ACES, Reinhard and Neutral) in the post-processing owner, not as hidden behavior in the low-level device class.
- Distinguish scene-linear values, display-linear values and encoded output values in API and shader naming.
- Add test patterns for gray ramps, saturated colors, highlights, clipping and exposure transitions.

### 5.5 Threading and synchronization

- Treat the immediate context as render-thread-owned.
- Keep GPU resource creation on controlled paths; use deferred contexts only for measured, justified command recording workloads.
- Do not assume deferred contexts improve performance on every driver.
- Define ownership and synchronization for uploads, command submission and destruction.
- Avoid holding application locks across long driver calls.
- Use event queries/fences appropriate to D3D11 when GPU completion must be known.
- Prevent CPU writes to resources still in use by the GPU; use ring buffers/dynamic mapping strategies with measured policies.

### 5.6 Resource lifetime

- Every GPU object must have an explicit owner and destruction path.
- Avoid hidden global COM singletons.
- Use RAII wrappers and stable handles for cross-system references.
- On device recovery, invalidate old device-bound handles and rebuild resources from authoritative CPU/asset data owned by their source systems.
- Track approximate GPU memory by category and support orderly shutdown.
- Give resources debug names and retain descriptor metadata for diagnostics.

---

## 6. Integration boundaries inside GPlatform

- **Level 1 — Foundation:** consume logging, jobs, memory, events, configuration and diagnostics services through their public contracts. Do not create a competing logging or job framework.
- **Level 2 — Asset/content management:** consume resolved asset data. The render core owns GPU representations, not asset identity, import or persistent asset storage.
- **Level 3 — World/scenes:** consume scene snapshots/renderable submissions. Do not make the render core the authoritative owner of scene entities or transforms.
- **Level 4 — Content creation:** accept renderable outputs and viewport requests. Do not absorb sculpting, mesh authoring or edit history.
- **Level 5 peer systems:** coordinate through documented render interfaces. Model rendering, materials, shader management, lighting, HDR/post-process and video presentation should have clear ownership and no duplicate implementations.
- **Higher levels:** expose stable viewport/frame submission contracts without introducing reverse dependencies.

The module should not own PBR material policy, scene culling policy, editor UI, asset registry, timeline scheduling or global renderer configuration. It should provide the device, targets, resource and presentation primitives those systems consume.

---

## 7. Professional implementation roadmap

Implement in dependency order. Each phase must end with code review, build integration and executable verification before the next phase is declared complete.

### Phase 0 — Baseline and contract audit

- Inventory all current D3D11 consumers and include paths.
- Map the actual call chain from window creation to Initialize, BeginFrame, draw submission, Present and Shutdown.
- Identify all root CMake source/link integration and platform guards.
- Record current compiler, Windows SDK, minimum OS and feature-level policy.
- Establish baseline tests and diagnostics before refactoring.

**Exit criteria:** documented dependency map, no duplicate authoritative D3D11 core, reproducible baseline build.

### Phase 1 — Lifecycle and error model

- Introduce structured error/result types consistent with GPlatform.
- Persist selected feature level, adapter and driver mode.
- Check and classify HRESULTs, especially Present and ResizeBuffers.
- Add explicit lifecycle states and safe zero-size suspension.
- Make resize resource recreation transactional.
- Add debug-layer/InfoQueue support for development builds.

**Exit criteria:** lifecycle tests cover invalid init, repeated shutdown, resize, minimized windows, WARP selection and device-loss classification.

### Phase 2 — Device capabilities and resource validation

- Implement capability discovery and a serializable diagnostics snapshot.
- Add format, bind-flag, multisample and dimension validation.
- Centralize resource descriptor validation and creation diagnostics.
- Add debug names and memory accounting hooks.

**Exit criteria:** unsupported formats and sample configurations fail with actionable errors; supported profiles are reported truthfully.

### Phase 3 — Swap-chain and presentation modernization

- Implement supported flip-model path with explicit fallback.
- Add present result handling, frame-latency policy and optional tearing.
- Handle resize, monitor/output change, occlusion and fullscreen transitions.
- Define SDR/sRGB output behavior.

**Exit criteria:** repeated resize and present tests remain stable; no stale back-buffer references; output color policy is documented and tested.

### Phase 4 — Render-target foundation

- Add color/depth target descriptors and typed handles.
- Add target creation, validation, resize and resolve lifecycle.
- Add SRV/RTV/DSV/UAV hazard tracking.
- Support MSAA only through capability-checked paths.

**Exit criteria:** render-target tests verify descriptor validation, view compatibility, clear/bind, resolve and release behavior.

### Phase 5 — Frame context and state ownership

- Introduce BeginFrame/EndFrame semantics and frame index/timing.
- Add state cache or a disciplined pass binding contract.
- Define render-thread assertions and upload synchronization.
- Prevent presenter and render passes from leaking pipeline state.

**Exit criteria:** state-isolation tests prove each pass leaves the documented state; debug layer reports no severe hazards.

### Phase 6 — HDR-ready composition boundary

- Add floating-point off-screen target support.
- Define linear scene color and output encoding contracts.
- Provide capability-aware SDR fallback and explicit HDR output negotiation.
- Integrate exposure/tone mapping through the owning post-processing system.

**Exit criteria:** HDR values remain unclamped until tone mapping; SDR fallback is explicitly identified; test images validate color and highlight behavior.

### Phase 7 — Video presenter productionization

- Define frame pixel format, plane layout, row pitch, orientation and color metadata.
- Support deliberate RGB/BGRA and YUV conversion paths as required by the decoder contract.
- Avoid per-frame allocation; reuse upload resources and introduce staging/ring strategies only after profiling.
- Use shared shader management rather than private embedded shader compilation.
- Restore or explicitly own all changed pipeline state.
- Handle timestamps, dropped frames and resolution changes.

**Exit criteria:** tests cover padded stride, invalid buffers, format conversion, resize, color metadata, repeated upload and state isolation.

### Phase 8 — Performance and tooling

- Add CPU/GPU timing scopes, present timing and resource statistics.
- Integrate PIX/Visual Studio Graphics Diagnostics-friendly names and markers.
- Profile draw submission, resource upload, synchronization and frame pacing.
- Optimize only from captured measurements; avoid premature custom allocators or complex batching inside the core.

**Exit criteria:** repeatable benchmark scenes, documented hardware/configuration and before/after measurements.

### Phase 9 — Production hardening

- Run WARP integration tests and hardware validation on multiple GPU vendors.
- Test device removal/reset, rapid resize, alt-tab, display changes and long-running resource churn.
- Add stress tests and leak checks.
- Document supported OS/feature-level matrix and known limitations.
- Review API compatibility for all higher-level consumers.

**Exit criteria:** no known critical lifecycle/resource correctness defects; supported configurations are explicit and reproducible.

---

## 8. Required file and test backlog

These are recommended additions, not claims of existing files:

| Priority | Proposed file/test | Purpose |
|---|---|---|
| P0 | `D3D11Diagnostics.hpp/.cpp` | Structured errors, HRESULT context, debug messages |
| P0 | `D3D11DeviceCapabilities.hpp/.cpp` | Feature level, adapter, format/sample support |
| P0 | `D3D11DeviceRecovery.hpp/.cpp` | Device-loss detection and dependent-resource rebuild contract |
| P0 | `D3D11DeviceLifecycleTests.cpp` | Initialization, shutdown and WARP behavior |
| P0 | `D3D11ResizeAndRecoveryTests.cpp` | Resize, zero-size, removal/reset and recovery |
| P1 | `D3D11SwapChain.hpp/.cpp` | DXGI presentation lifecycle and policy |
| P1 | `D3D11RenderTarget.hpp/.cpp` | Typed off-screen targets and validation |
| P1 | `D3D11ResourceFactory.hpp/.cpp` | Descriptor validation and resource creation |
| P1 | `D3D11StateCache.hpp/.cpp` | Pipeline state ownership and redundant-bind reduction |
| P1 | `D3D11RenderTargetTests.cpp` | Target/view/resolve/hazard validation |
| P1 | `D3D11StateIsolationTests.cpp` | Pass state leakage prevention |
| P2 | `D3D11FrameContext.hpp/.cpp` | Frame lifecycle and timing |
| P2 | `D3D11DebugLayer.hpp/.cpp` | InfoQueue filtering and validation |
| P2 | `D3D11VideoPresenterTests.cpp` | Video upload/color/stride/state correctness |
| P2 | `COLOR_AND_HDR_CONTRACT.md` | Linear/HDR/SDR output contract |
| P2 | `PERFORMANCE_BUDGETS.md` | Profiling methodology and budgets |

A module-owned CMake target should compile only the module's actual source files, publish its public include directory, link required Windows graphics libraries explicitly (including the D3D11/DXGI/compiler libraries actually used), and expose tests only when the repository test option is enabled. Avoid duplicating root-level global build policy.

---

## 9. Test and quality strategy

### 9.1 Unit/contract tests

- Validate descriptors and reject invalid dimensions, formats, sample counts and bind combinations.
- Verify state transitions and idempotent shutdown.
- Verify structured error mapping from HRESULT values.
- Verify capability reports never advertise unsupported features.
- Verify frame dimensions and frame index behavior.

### 9.2 WARP integration tests

Use WARP for deterministic CI-compatible device creation and basic rendering checks where available. WARP validates API behavior; it does **not** replace real-GPU performance or multi-vendor validation.

### 9.3 Hardware matrix

Validate at least:
- Multiple vendors (Intel, AMD and NVIDIA where available).
- Integrated and discrete GPUs.
- Feature-level fallback configurations.
- Debug and release builds.
- SDR displays and HDR-capable displays for any claimed HDR path.
- Window resize, monitor move, DPI change, fullscreen/windowed transitions and occlusion.

### 9.4 Runtime stress

- Repeated create/resize/destroy cycles.
- Long-running frame presentation.
- Resource allocation/release churn.
- Device removal/reset simulation where practical.
- Video stream resolution changes and malformed frame input.
- Rapid minimize/restore and alt-tab cycles.

### 9.5 Release gates

A feature is not complete until all are true:

1. Real implementation exists; no fake success path or placeholder.
2. It is integrated into the actual GPlatform call path.
3. Public contracts and ownership are documented.
4. Build target and dependency wiring are correct.
5. Relevant automated tests pass.
6. Runtime validation is performed on the stated platform/hardware.
7. Diagnostics expose unsupported/fallback states honestly.
8. No higher-level dependency inversion or duplicate ownership is introduced.

Reports must distinguish **implemented**, **integrated**, **unit-tested**, **WARP-tested**, **hardware-tested**, and **not yet verified**.

---

## 10. Performance and quality goals

Do not promise universal frame rates or "best in the world" outcomes independent of hardware and scene complexity. Set measurable budgets per reference machine and workload.

Track at minimum:

- CPU frame submission time and render-thread stalls.
- GPU frame time and pass timings.
- Present wait time, missed frame deadlines and frame pacing.
- Resource upload bytes/time and allocation counts.
- GPU memory by target, texture, buffer and transient category.
- Draw/dispatch counts and state-change counts where available.
- Device recovery duration and recovery success rate.
- Video upload latency and dropped-frame rate.

Optimization priorities:

1. Correctness and observability.
2. Avoid unnecessary synchronization and GPU/CPU stalls.
3. Reuse resources and avoid per-frame allocation.
4. Minimize redundant state changes through explicit state ownership.
5. Use asynchronous upload and deferred contexts only when profiling proves a benefit.
6. Keep fallback paths simple, deterministic and measurable.

---

## 11. Risks and anti-patterns to forbid

- Treating a successful device creation as proof that the full renderer works.
- Silently switching to WARP and presenting it as hardware rendering.
- Ignoring HRESULT values from Present, resize or resource creation.
- Assuming every GPU supports a format, sample count or optional DXGI feature.
- Clamping HDR scene values before tone mapping.
- Mixing sRGB-encoded texture/output values with linear-light math without explicit conversion.
- Exposing raw immediate-context access to unrelated systems.
- Calling immediate-context methods from arbitrary worker threads.
- Destroying/recreating GPU resources without coordinating dependent handles.
- Adding empty headers/classes to make an architecture diagram look complete.
- Adding a second asset registry, logging system, renderer-wide settings store or scene owner inside this module.
- Claiming support based only on compilation or WARP; hardware and output validation are separate gates.
- Triggering build/workflow automation as a substitute for source-level validation.

---

## 12. Immediate next actions

The recommended next implementation sequence is:

1. Trace and document all current consumers of `D3D11RenderCore` and `D3D11VideoFramePresenter`.
2. Add a structured error/diagnostics contract and preserve the selected feature level/adapter/driver mode.
3. Fix Present HRESULT handling and define device-loss/suspension states.
4. Make resize transactional and cover it with WARP lifecycle tests.
5. Add capability discovery and descriptor validation.
6. Extract swap-chain and render-target ownership behind stable interfaces.
7. Add frame context and state isolation.
8. Introduce HDR-capable off-screen targets only after the linear color/output contract is agreed with the post-processing owner.

This order reduces risk: the device/lifecycle foundation must be reliable before advanced render passes, HDR and performance optimization are layered on top.

---

## 13. Official technical references

- Microsoft Learn — [Direct3D 11 Graphics Pipeline](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-graphics-pipeline)
- Microsoft Learn — [Direct3D Feature Levels](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-devices-downlevel-intro)
- Microsoft Learn — [Direct3D 11 Reference](https://learn.microsoft.com/en-us/windows/win32/direct3d11/d3d11-graphics-reference)
- Microsoft DirectX Specifications — [Direct3D 11.3 Functional Specification](https://microsoft.github.io/DirectX-Specs/d3d/archive/D3D11_3_FunctionalSpec.htm)
- Microsoft DirectXTK — [The Basic Game Loop](https://github.com/microsoft/DirectXTK/wiki/The-basic-game-loop)

The official pipeline reference describes the Input Assembler, programmable shader stages, rasterizer and Output Merger. Feature-level documentation is essential because device creation success and a feature-level value describe supported functionality, not guaranteed performance.

---

## 14. Final assessment

**Current maturity:** foundational D3D11 device/presentation core with a basic video-frame presenter.

**Not yet demonstrated by the inspected module:** production device recovery, comprehensive capability reporting, modern presentation policy, typed off-screen render targets, MSAA/resolve management, HDR/color-space output, frame graph/pass orchestration, robust thread/state ownership, full diagnostics/profiling and module-local test coverage.

**Professional target:** a small, dependable D3D11 backend with explicit lifecycle, capability-aware resource management, validated presentation, recoverable device loss, stable frame/target contracts and measurable performance. Higher-level rendering systems should build on this foundation rather than being folded into it.

The standard of success is not the number of files or features listed. It is correctness, integration, reproducibility, observability, maintainability and verified behavior on the supported hardware matrix.
