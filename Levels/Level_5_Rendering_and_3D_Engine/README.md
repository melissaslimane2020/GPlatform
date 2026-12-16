# Level 5 — Rendering Systems and 3D Engine

## Purpose

Level 5 transforms the scene and 3D content supplied by the lower levels into
images presented on the display. It owns the runtime rendering pipeline: from
renderable scene data and GPU-facing resources through drawing, frame composition,
and final presentation.

This directory defines the architectural boundary for rendering and the 3D
graphics engine. Its documentation does not claim that every capability below
has already been implemented.

## Ownership and scope

Level 5 is responsible for:

- Rendering orchestration and frame lifecycle, including visibility collection,
  render queues, sorting, batching, and submission.
- GPU-facing geometry, vertex/index data, material bindings, texture and
  sampler bindings, and synchronization of render resources, while using the
  lower-level memory and device facilities rather than replacing them.
- Graphics device integration and capability-aware rendering paths for desktop
  graphics APIs and Android graphics APIs.
- Shader programs, shader interfaces, pipeline/state configuration, and
  validation of shader/resource compatibility.
- Render passes and frame targets: depth/stencil, shadow maps, off-screen
  targets, HDR-capable targets, and framebuffer completeness handling.
- Lighting and shading execution, including physically based shading,
  environment/ image-based lighting, shadows, and supported material models.
- Camera and view/projection consumption, visibility and culling, depth handling,
  and scene-to-render submission.
- Frame composition and post-processing, such as exposure, tone mapping,
  color-space conversion, and final display presentation.
- Render diagnostics, GPU capability reporting, resource lifetime coordination,
  and performance instrumentation specific to rendering.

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
7. Rendering diagnostics must distinguish implemented, partially supported,
   fallback, and unavailable features.

## Suggested internal areas

These are architectural areas, not claims that corresponding modules already
exist:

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

## Implementation status

This level is introduced as an architectural directory and scope document.
Concrete modules, build targets, APIs, platform backends, and tests must be
added only when their implementations are established and verified.


## Current implementation modules

- **System 45 — Model Rendering** is maintained exclusively in
  `ModelRendering/`. It owns the current Direct3D 11 model GPU upload/draw
  implementation and runtime synchronization of model, material, and texture
  asset references. Its public headers, sources, module build definition, and
  module documentation are kept together there.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 5 may depend on systems in Level 5 and all lower levels (Levels 1 through 4). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
