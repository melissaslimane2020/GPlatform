# Level 5 — Rendering Systems and 3D Engine

## Purpose

Level 5 turns the scene and 3D content supplied by the lower levels into images
presented on a display. It owns the rendering pipeline from renderer-side asset
representations and GPU resources through frame submission, composition, and
presentation.

**Level 5 is not a single renderer module.** The current implementation is
distributed across six separately owned modules: **Direct3D11RenderCore**, **Direct3D12Backend**, **ModelRendering**,
**RuntimeRenderer**, **Viewport3D**, and the Android **VulkanBackend**. They have distinct
responsibilities and integration contracts. ModelRendering is the model/mesh
submission subsystem, not the sole implementation or owner of all Level 5
rendering.

This document describes the modules and contracts that exist in the repository.
It does not imply that every capability in the broader rendering roadmap is
implemented or production-complete.

## Ownership and scope

Level 5 is responsible for:

- Rendering orchestration and frame lifecycle, including render submission,
  visibility collection, render queues, sorting, batching, and presentation.
- GPU-facing geometry, vertex/index data, material bindings, texture and
  sampler bindings, and synchronization of renderer-side resources, without
  replacing lower-level asset ownership.
- Graphics device integration and capability-aware rendering paths for the
  graphics APIs actually implemented by a module.
- Shader programs, shader interfaces, pipeline/state configuration, and
  validation of shader/resource compatibility.
- Render passes and frame targets: depth/stencil, shadow maps, off-screen
  targets, HDR-capable targets, and framebuffer completeness handling.
- Lighting and shading execution, including physically based shading,
  environment/image-based lighting, shadows, and supported material models.
- Camera and view/projection consumption, visibility and culling, depth handling,
  and scene-to-render submission.
- Frame composition and post-processing, such as exposure, tone mapping,
  color-space conversion, and final display presentation.
- Render diagnostics, GPU capability reporting, resource lifetime coordination,
  and rendering-specific performance instrumentation.

The list above defines the level's architectural scope. It is not a claim that
every listed capability is already implemented.

## Current implementation modules

The following modules are present under this level's canonical directory.
Each is the sole authoritative home for the responsibility described.

| System | Module | Responsibility and ownership | Current integration |
|---|---|---|---|
| **System 43 — Direct3D 11 Render Core** | [Direct3D11RenderCore/](./Direct3D11RenderCore/README.md) | Owns the shared D3D11 device and immediate context, DXGI swap chain, back-buffer/depth targets, frame begin/present/resize, low-level buffer/texture/view creation, device-loss recovery callbacks, and GPU submission/resource-retirement lifetime queue. | Consumed by ModelRendering, RuntimeRenderer, and Viewport3D. Its public contracts are in `Direct3D11RenderCore/include/GPlatform/Renderer/`. |
| **Direct3D 12 Backend** | [Direct3D12Backend/](./Direct3D12Backend/README.md) | Owns an independent D3D12 device, direct command queue, fence/event synchronization, upload-buffer resources, generation-checked handles, and fence-deferred resource retirement. Publishes the shared `IRenderBackend` contract and a D3D11 adapter. | Built as `GPlatformRenderingBackend` after the existing D3D11 core target; not yet wired into the editor/player presentation or model-rendering consumers. |
| **System 45 — Model Rendering** | [ModelRendering/](./ModelRendering/README.md) | Owns scene/model draw preparation and submission, preview mesh upload, GPU vertex/index resources, model/material/texture GPU representations, and renderer-side model resource maps. | Exposes `D3D11SceneRenderer`, which is constructed with a reference to the shared D3D11RenderCore and used by RuntimeRenderer and Viewport3D. |
| **System 49 — Runtime Renderer** | [RuntimeRenderer/](./RuntimeRenderer/README.md) | Owns standalone game/player rendering orchestration, runtime asset synchronization, runtime frame rendering/resize/shutdown, and the `GPlatformPlayer` host targets. | `D3D11RuntimeRenderer` composes D3D11RenderCore, D3D11SceneRenderer, and RuntimeAssetResolver. The player host owns the window/message loop and invokes the renderer. |
| **System 48 — 3D Viewport** | [Viewport3D/](./Viewport3D/README.md) | Owns the editor's native 3D viewport window, camera interaction, scene/model picking and selection, transform gizmos, editor overlays, preview integration, and viewport-specific rendering lifecycle. | `D3D11Viewport` composes D3D11RenderCore, D3D11SceneRenderer, and D3D11VideoFramePresenter. The editor host owns and invokes the viewport; it is not a second viewport implementation. |
| **Android Vulkan Backend** | [VulkanBackend/](./VulkanBackend/README.md) | Owns Android Vulkan instance/device/surface/swapchain setup, clear/present, GLES fallback, and Vulkan validation-layer activation/diagnostics. | Built by the Android NDK native build graph as `GPlatformAndroidGraphicsBackend`; current rendering remains a surface clear/present foundation, not the full scene renderer. |

### Module-level source of truth

- **Direct3D11RenderCore**
  - Public interfaces: `Direct3D11RenderCore/include/GPlatform/Renderer/D3D11RenderCore.hpp`,
    `D3D11GpuLifetime.hpp`, and `D3D11VideoFramePresenter.hpp`.
  - Implementations: `Direct3D11RenderCore/src/Renderer/`.
  - Build target: `GPlatformD3D11RenderCore`.
  - The render core provides a D3D11 backend foundation. It is not the scene
    renderer, editor viewport, runtime host, or a complete render graph.

- **Direct3D12Backend**
  - Public backend-neutral API: `Direct3D12Backend/include/GPlatform/Renderer/IRenderBackend.hpp`.
  - Native D3D12 API: `D3D12Backend.hpp` and `D3D12Backend.cpp`; D3D11 compatibility adapter: `D3D11BackendAdapter.hpp` and `.cpp`.
  - Build target: `GPlatformRenderingBackend` (depends on `GPlatformD3D11RenderCore`).
  - Implements device/queue/fence lifecycle, upload buffers, command-list submission, generation-checked handles, and fence-based resource retirement. Swap-chain presentation, descriptor heaps, textures, default-heap staging, and higher-level consumer migration remain out of scope and are documented as unavailable.

- **ModelRendering**
  - Public scene/model API: `ModelRendering/include/GPlatform/Renderer/D3D11SceneRenderer.hpp`.
  - Implementation: `ModelRendering/src/Renderer/D3D11SceneRenderer.cpp`.
  - Build target: `GPlatformModelRendering`.
  - This module owns GPU representations and draw submission for models. It
    does not own the D3D11 device/swap chain, runtime project snapshot loading,
    editor interaction, or authoritative source assets.

- **RuntimeRenderer**
  - Public APIs: `RuntimeRenderer/include/GPlatform/Renderer/D3D11RuntimeRenderer.hpp`
    and `RuntimeAssetResolver.hpp`.
  - Implementations: `RuntimeRenderer/src/Renderer/`, plus the player host
    sources under `RuntimeRenderer/src/`.
  - Build targets: `GPlatformD3D11RuntimeRenderer`,
    `GPlatformPlayerHost`, and `GPlatformPlayer`.
  - RuntimeAssetResolver bridges immutable runtime project snapshots to
    asynchronous CPU resource residency and publishes completed asset payloads
    to D3D11SceneRenderer. It is not a second asset registry or GPU backend.

- **Viewport3D**
  - Public API: `Viewport3D/include/GPlatform/Renderer/D3D11Viewport.hpp`.
  - Implementation: `Viewport3D/src/D3D11Viewport.cpp`.
  - The editor host remains outside this module and owns the viewport instance.
    Viewport3D owns the viewport implementation and its interaction state; it
    does not own project/scene authority or a second D3D11 core.

- **Android VulkanBackend**
  - Public APIs: `VulkanBackend/include/GPlatform/Renderer/Android/AndroidGraphicsBackend.hpp`
    and `AndroidGraphicsBackendC.h`.
  - Implementations: `VulkanBackend/AndroidGraphicsBackend.cpp` and
    `AndroidGraphicsBackendC.cpp`.
  - Build target: `GPlatformAndroidGraphicsBackend` in the Level 2 Android NDK
    native build graph. It owns Android Vulkan surface/swapchain clear/present,
    capability-checked GLES fallback, optional Khronos validation-layer
    activation, debug-utils diagnostics, and renderer-side teardown. It does
    not yet provide scene/model submission, graphics pipelines/descriptors,
    swapchain recreation, or device-loss recovery.

The module READMEs and architecture/roadmap documents are the detailed
module-level references. When a source file, build target, or public contract
changes, update the owning module documentation as well as this level map.

## Rendering composition and integration contracts

### Shared low-level backend contract

`D3D11RenderCore` is the shared low-level D3D11 mechanism layer:

- Its owner creates, initializes, resizes, presents, recovers, and shuts down
  the device/swap-chain/frame-target lifecycle.
- It exposes the device/context and active frame targets to its renderer
  consumers, along with validated low-level resource creation helpers.
- Immediate-context work and GPU lifetime processing are render-thread
  operations. Producers may enqueue work and retire resources through
  `D3D11GpuLifetime`; retained resources are released only after the completion
  fence reports completion, or are abandoned on device loss.
- Device-resource owners register loss/restoration callbacks. Each consumer
  must release old-generation device objects on loss and rebuild them from its
  own authoritative CPU/asset source after recovery.
- Consumers must not create a competing device, swap chain, or frame-target
  owner for the same rendering surface.

The D3D11 core API remains D3D11/Win32-specific. The new `IRenderBackend`
contract in `Direct3D12Backend` provides a shared minimum lifecycle, buffer,
resource-handle, submission, and wait interface. `D3D11BackendAdapter` maps that
contract to the existing core; `D3D12Backend` implements it with an independent
D3D12 device and direct queue. This shared low-level contract does not imply
that scene, viewport, runtime, or presentation consumers have migrated.

### Direct3D 12 backend contract

`D3D12Backend` owns its D3D12 device, direct queue, fence/event, upload buffers,
and generation-tagged resource registry. Command lists are submitted through
`Execute`, which places a fence signal after the submitted lists. Retired
resources are released only after the corresponding fence value completes;
`WaitIdle` adds a final fence and supports a bounded wait. The implementation
is render-thread-affine. The current contract intentionally exposes upload
buffers only. Swap-chain presentation, descriptor heaps, textures, default-heap
staging, pipeline construction, and higher-level consumer migration remain
unimplemented and must not be inferred from the existence of this backend.

### Model submission contract

`D3D11SceneRenderer` is the shared model/scene draw adapter:

- It is constructed with a reference to an initialized `D3D11RenderCore`;
  it does not create or own that core.
- Callers initialize it after the core is ready, supply scene and preview/model
  asset data through its public methods, invoke scene rendering within the
  caller's active frame, and shut it down before the core is destroyed.
- It owns renderer-side GPU buffers, shader/pipeline objects, texture views,
  and model/material resource maps. Source mesh/material/texture definitions
  remain owned by their source asset systems.
- Model/material/texture set/remove/clear operations synchronize the
  renderer-side representation; callers must not bypass the module by creating
  parallel model GPU caches.
- Its current public interface is D3D11-specific. The presence of this adapter
  does not establish support for another graphics backend.

### Runtime application contract

`D3D11RuntimeRenderer` is the standalone game-rendering orchestrator:

- The player host owns the HWND, message pump, input, project/package loading,
  and application lifecycle.
- The runtime renderer owns its D3D11RenderCore, D3D11SceneRenderer, and
  RuntimeAssetResolver instances.
- The host initializes the renderer for its window, forwards resize events,
  supplies the current scene/runtime during rendering, and calls shutdown
  before destroying the host window.
- RuntimeAssetResolver reads the runtime's current immutable project snapshot
  and scene references, requests CPU asset residency asynchronously, and
  publishes completed model/material/texture payloads to D3D11SceneRenderer.
  Asset identity, source data, project registry, and project lifecycle remain
  with the owning lower-level systems.
- The standalone player links the runtime renderer and engine runtime, not the
  editor executable or editor panels.

### Editor viewport contract

`D3D11Viewport` is the editor-facing viewport and interaction adapter:

- The editor host creates the viewport, forwards scene/render and resize
  operations, installs selection/context/transform callbacks, and destroys it
  before its parent host is torn down.
- The viewport owns camera interaction state, selection/picking state,
  transform gizmo interaction, editor overlays, and viewport-local GPU objects.
- It composes the shared D3D11RenderCore and D3D11SceneRenderer, and uses
  D3D11VideoFramePresenter for decoded-frame preview on the viewport/render
  thread. Decoder workers publish pending CPU frames; they do not issue D3D11
  immediate-context operations.
- Scene entities and transforms remain authoritative in Level 3. Editable
  mesh data and modeling operations remain authoritative in Level 4. The
  viewport reports user interaction through callbacks and does not become a
  replacement scene or modeling system.
- The editor host is the owner of the viewport instance, not a second
  implementation of viewport rendering.

### End-to-end paths

Standalone runtime:

```text
Player Host (HWND, messages, input, project/runtime lifecycle)
        |
        v
D3D11RuntimeRenderer
        |                         RuntimeAssetResolver
        |                                  |
        |                         Runtime snapshot + scene refs
        |                                  |
        |                         asynchronous CPU asset residency
        |                                  |
        +---------------------- D3D11SceneRenderer <--- model/material/texture payloads
                                   |
                                   v
                             D3D11RenderCore
                       (device, context, frame targets,
                        GPU lifetime, present/recovery)
                                   |
                                   v
                                Display
```

Editor viewport:

```text
Editor Host
    |
    v
D3D11Viewport (camera, picking, selection, gizmos, overlays)
    |                         |
    |                         +--> D3D11VideoFramePresenter (decoded preview)
    |
    +--> D3D11SceneRenderer
              |
              v
        D3D11RenderCore
              |
              v
           Viewport
```

These diagrams describe ownership and the current composition, not a promise
that every planned rendering feature is present.

## Boundaries with lower levels

- **Level 1 — Foundation** owns general-purpose runtime infrastructure such as
  jobs, events, memory/resource primitives, configuration, logging, tracing,
  and dependency services. Level 5 consumes these facilities; it does not
  establish competing general-purpose versions of them.
- **Level 2 — Project and Asset Content Management** owns project asset identity,
  registry, storage, import, processing, references, and content lifecycle.
  Level 5 consumes resolved asset data and manages its renderer-side/GPU
  representations; it does not become a second asset registry or content store.
- **Level 3 — 3D World and Scenes** owns world/scene structure, entities,
  hierarchy, transforms, spatial organization, and scene lifecycle. Level 5
  reads scene state and submits visible content; it does not own scene
  composition or authoritative world state.
- **Level 4 — 3D Content Creation and Editing** owns authoring workflows and
  editable source geometry/content. Level 5 consumes renderable outputs and
  does not replace modeling, sculpting, topology editing, or authoring history.

## Dependency direction

- Level 5 may depend on Levels 1, 2, 3, and 4 through explicit public contracts.
- Levels 1–4 must not depend on Level 5.
- Rendering-specific interfaces exposed to higher-level applications must not
  create reverse dependencies into the lower levels.
- Same-level dependencies must use documented public contracts and remain
  acyclic. In particular, ModelRendering consumes Direct3D11RenderCore;
  RuntimeRenderer consumes the render core and ModelRendering; Viewport3D
  consumes the render core and ModelRendering.
- Circular dependencies are forbidden.

## Architectural invariants

1. Scene and asset data remain authoritative in their owning levels; renderer
   data is a derived runtime representation.
2. GPU resources have explicit ownership, creation, synchronization, and
   destruction rules, including device-loss and shutdown paths where supported.
3. API capabilities are queried and validated. Unsupported features must use
   an explicitly identified fallback, never a falsely advertised capability.
4. Render targets, formats, shader versions, and pipeline states are validated
   before use; framebuffer or pipeline creation failures are reported.
5. Linear-light calculations and display color-space conversion are kept
   explicit. HDR data must not be silently clamped before the intended
   tone-mapping stage.
6. Desktop and Android implementations may differ by backend, but must preserve
   the same documented rendering contracts and clearly state platform limits.
   The Windows modules establish the desktop Direct3D path. The separate Android
   VulkanBackend establishes a native surface clear/present path; it does not
   establish a complete or physically qualified Android 3D renderer.
7. Rendering diagnostics must distinguish implemented, partially supported,
   fallback, and unavailable features.
8. Each module is the sole authoritative owner of its stated responsibility.
   Composition by reference/dependency is preferred over duplicate device,
   asset-cache, runtime-host, or viewport implementations.

## Current implementation status and limitations

The repository contains real source files and build targets for all five modules.
The following status distinctions prevent the architecture map from overstating
what those implementations deliver:

| Area | Evidence in current module | Status boundary |
|---|---|---|
| D3D11 device/context, swap chain, back-buffer/depth targets, resize and present | Direct3D11RenderCore public API and implementation | Implemented D3D11 foundation; not a complete render graph or production graphics abstraction. |
| D3D12 device, direct queue, fence/event synchronization, upload buffers and deferred retirement | Direct3D12Backend implementation and WARP lifecycle test source | Implemented low-level D3D12 backend foundation and common backend contract; Windows build/test execution and integration into scene/viewport/runtime consumers remain to be verified. No D3D12 swap chain, descriptor heaps, texture/pipeline system, or model renderer is claimed. |
| GPU submission/retirement and device recovery callbacks | D3D11GpuLifetime and D3D11RenderCore | Implemented lifecycle mechanism. The module README records its tests as added but not built or run in that change. |
| Model vertex/index upload, model/material/texture GPU representations and scene draw submission | D3D11SceneRenderer | Implemented baseline model-rendering path; advanced PBR, LOD, instancing, streaming and other roadmap items must not be inferred. |
| Runtime snapshot-to-asset residency and player renderer orchestration | RuntimeAssetResolver and D3D11RuntimeRenderer | Implemented runtime integration path; verify each asset type, failure mode and device-recovery path independently. |
| Editor viewport window, camera, picking/selection, transform interaction and overlays | D3D11Viewport | Implemented editor viewport path; roadmap items such as full multi-viewport support and complete advanced tooling are not implied. |
| Video-frame presentation | D3D11VideoFramePresenter consumed by RuntimeRenderer/Viewport3D | Implemented narrow decoded-frame presentation path; not a complete video color-management or media scheduling system. |
| PBR, HDR pipeline, shadow system, post-processing graph, GPU-driven rendering, cross-platform backends | Not established as complete by the four module READMEs/build targets | Planned, partial, or not verified until an owning implementation, integration and relevant tests demonstrate support. |

A successful library build or a clear/present operation alone does not establish
visual correctness, production performance, full device-loss resilience, or
support for every asset/format/device. Module-level architecture documents
contain the detailed gap analysis and staged roadmaps.

## Build and integration map

The root CMake project integrates these modules as distinct targets:

- `GPlatformD3D11RenderCore` — shared D3D11 device/render core and GPU lifetime services.
- `GPlatformRenderingBackend` — shared `IRenderBackend` contract, D3D11 adapter, and independent D3D12 device/queue/fence/resource backend.
- `GPlatformModelRendering` — scene/model GPU representation and submission.
- `GPlatformD3D11RuntimeRenderer` — standalone runtime renderer and asset resolver.
- `GPlatformPlayerHost` and `GPlatformPlayer` — standalone player host and executable.
- Viewport3D is included as the editor viewport implementation through the
  repository's editor/root build integration.

Keep each source file in its owning module. A consumer should link the owning
target and include its public headers rather than compile a second copy of an
implementation file. Build dependency order must follow the public contracts
and remain acyclic.

## Suggested future areas

These remain architectural areas for future implementation, not claims that
corresponding modules already exist:

- Render Core and Frame Orchestration
- Graphics Device and Backend Abstraction
- GPU Resource and Binding Management
- Geometry Submission and Visibility
- Shader and Pipeline Management
- Materials, Lighting, and Shading
- Render Targets, Framebuffers, and HDR
- Shadows and Environment Rendering
- Post-Processing and Display Output
- Render Diagnostics and Profiling

## Implementation and change policy

- Make changes in the module that owns the affected responsibility. Update this
  level README when module ownership, public integration, build targets, or
  system status changes.
- Before adding a module or source file, search for an existing owner and reuse
  its public contract. Do not create a parallel authoritative implementation.
- Preserve dependency direction and avoid same-level cycles.
- Keep public contracts explicit about initialization order, thread affinity,
  frame ownership, resource lifetime, resize, device loss/recovery, shutdown,
  error reporting, and source-data authority.
- Do not advertise a feature as supported until implementation, consumer
  integration, and relevant verification exist.
- Record platform and hardware limits. The current modules describe a Windows
  D3D11 path; do not infer Android or other backend support from the general
  Level 5 scope.
- Document compatibility and migration impact when a public contract changes.

## GPlatform repository operating rules

- Official repository: https://github.com/melissaslimane2020/GPlatform
- All changes are made directly on the `main` branch only.
- Do not create or switch to another branch, and do not merge changes from
  another branch.
- After a commit/push, do not run, rerun, dispatch, or otherwise trigger GitHub
  Actions or any workflow. The user is solely responsible for starting
  workflows manually.
- Do not claim that a build, test, runtime, hardware, or visual verification
  succeeded unless it was actually executed and its result was observed.

## Canonical references

- [System 43 — Direct3D11RenderCore](./Direct3D11RenderCore/README.md)
- [Direct3D12Backend and shared backend contract](./Direct3D12Backend/README.md)
- [System 45 — ModelRendering](./ModelRendering/README.md)
- [System 49 — RuntimeRenderer](./RuntimeRenderer/README.md)
- [System 48 — Viewport3D](./Viewport3D/README.md)
- [Direct3D11RenderCore architecture and roadmap](./Direct3D11RenderCore/ARCHITECTURE_AND_ROADMAP.md)
- [Runtime Renderer architecture and roadmap](./RuntimeRenderer/RUNTIME_RENDERER_ARCHITECTURE_AND_ROADMAP.md)
- [Viewport3D architecture and roadmap](./Viewport3D/ARCHITECTURE_AND_ROADMAP.md)
- [Model Rendering architecture and roadmap](./ModelRendering/MODEL_RENDERING_ARCHITECTURE_AND_ROADMAP.md)

## External technical references

- [Direct3D 11 Graphics Pipeline — Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-graphics-pipeline)
- [Direct3D 11 Devices and Feature Levels — Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-devices-downlevel-intro)
- [DXGI presentation — Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/dxgi-1-2-presentation-improvements)


## Render-quality reference subsystem

The sibling [RenderQuality module](./RenderQuality/README.md) supplies deterministic CPU reference calculations for linear HDR lighting, PCF shadow visibility, exposure, bloom, tone mapping, display encoding, and image-quality metrics. It is a numerical regression oracle, not a GPU render-pass implementation. The current D3D11 swap chain remains SDR; HDR output negotiation and GPU integration of lighting, shadows, and post-processing are not claimed until independently implemented and verified.

## Cross-platform backend expansion

The Android rendering ownership boundaries are documented in [VulkanBackend](VulkanBackend/README.md), [OpenGLESBackend](OpenGLESBackend/README.md), and [ShaderPipeline/Android](ShaderPipeline/Android/README.md). Vulkan is the preferred Android backend where device capabilities permit; OpenGL ES is a capability-checked fallback. The VulkanBackend directory now contains an Android NDK surface bring-up target with Vulkan swapchain transfer-clear/present and a capability-checked GLES 3 fallback. This is a native presentation smoke-test backend exported as `libgplatform_renderer.so` with a versioned C ABI for Level 2's generated host. It is connected to GameActivity at the native-window/vsync clear-present boundary, but is not yet connected to ModelRendering, RuntimeRenderer, Level 6's session coordinator, scene assets, or shader pipelines, and it does not claim a playable 3D renderer.
