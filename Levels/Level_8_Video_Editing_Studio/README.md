# Level 8 — Video Editing Studio

## Purpose

Level 8 defines GPlatform's dedicated video-editing and post-production
subsystem. It is a substantial media application domain with its own timeline
engine, media processing pipeline, preview/playback system, compositing
workflow, and export/render pipeline.

The Video Editing Studio is independent of the 3D scene editor. Its timeline is
a media-editing timeline, not a scene hierarchy or a game simulation timeline.
It must be able to create, edit, preview, and export video projects without
requiring the scene editor to be open or treating a 3D scene as the project
container.

This directory establishes architectural ownership and boundaries. It does not
claim that every capability described here is already implemented.

## Ownership and scope

Level 8 is responsible for:

- **Video project and session model:** project settings, sequence profiles,
  frame dimensions, frame rates, pixel aspect ratio, timebase, color metadata,
  track organization, project versions, and recovery/autosave semantics.
- **Media ingest and source management:** video, audio, still-image,
  image-sequence, subtitle, and supported interchange import; metadata probing;
  codec/container validation; relinking and offline-media handling; proxy and
  optimized-media generation through Level 2 asset contracts.
- **Independent timeline engine:** sequences, tracks, clips, trims, splits,
  ripple/roll/slip edits, transitions, nested sequences, markers, snapping,
  track locking/visibility, grouping, and precise time/frame mapping.
- **Timeline editing model:** non-destructive edit operations, selection,
  command history, undo/redo, edit validation, deterministic ordering, and
  persistence of timeline state independently of editor UI widgets.
- **Playback and preview engine:** timeline evaluation, playhead/transport,
  frame-accurate seeking, preview scheduling, audio/video synchronization,
  playback quality modes, caching, dropped-frame reporting, and preview output.
- **Video decode and processing:** demuxing, decoding, color conversion,
  scaling, deinterlacing where supported, frame-rate conversion, image
  transforms, crop, stabilization interfaces, and media-processing graphs.
- **Compositing and effects:** layer compositing, alpha/blend modes, masks,
  transforms, keying, transitions, effect stacks, adjustment layers, and
  parameter animation, with explicit CPU/GPU capability and fallback policies.
- **Color pipeline:** source/display color interpretation, transfer functions,
  working color spaces, color correction and grading, scopes, LUT application,
  HDR/SDR handling, and output color metadata.
- **Titles, graphics, and subtitles:** text/title layers, vector or raster
  overlays, captions, subtitle tracks, timing, styling, and supported export
  formats.
- **Audio timeline integration:** audio clips, waveforms, synchronization,
  track routing, automation, preview monitoring, and handoff to Level 7 audio
  processing through stable interfaces. Level 8 owns audiovisual timeline
  placement and synchronization; Level 7 owns its audio engine and DSP runtime.
- **Export and render pipeline:** export profiles, format/codec selection,
  resolution and frame-rate configuration, quality/bitrate controls, render
  queues, progress/cancellation, resumable job policy where supported,
  audio/video muxing, metadata writing, and output validation.
- **Background media jobs:** proxy generation, waveform/thumbnail extraction,
  conforming, cache management, render scheduling, and cancellation without
  blocking interactive timeline operations.
- **Workstation UI integration:** dedicated project workspace, timeline,
  source/program monitors, media bins, effect controls, scopes, export controls,
  and accessible editing interactions. UI remains a client of the timeline and
  media-engine contracts rather than the owner of editing state.
- **Diagnostics and performance:** decode/encode throughput, frame timing,
  cache hit rates, memory and storage pressure, synchronization drift,
  render progress, codec/device errors, and actionable media diagnostics.

## Boundaries with other levels

- **Level 1 — Foundation** owns general-purpose jobs, events, memory/resource
  primitives, configuration, logging, tracing, and dependency services.
  Level 8 consumes these facilities and defines media-specific scheduling and
  resource policies without duplicating generic infrastructure.
- **Level 2 — Project, Asset, and Content Management** owns project asset
  identity, storage, registry, references, import lifecycle, and source-content
  ownership. Level 8 manages video-editing metadata, derived proxies, caches,
  and project references through those contracts; it does not create a second
  global asset registry.
- **Level 3 — 3D World and Scenes** owns world and scene structure. A video
  project may optionally reference rendered footage or scene-derived outputs,
  but its sequence, tracks, clips, and edit state are not represented as a 3D
  scene or owned by the world model.
- **Level 4 — 3D Content Creation and Editing** owns 3D authoring and editable
  geometry. Level 8 may consume exported renders or other approved 3D outputs;
  it does not embed the scene editor as its timeline or take ownership of mesh
  authoring.
- **Level 5 — Rendering and 3D Engine** owns real-time 3D scene rendering and
  game-frame presentation. Level 8 owns video-frame evaluation, compositing,
  preview, and final media export. It may consume rendered 3D outputs or
  explicitly reusable rendering services, but its media timeline and export
  lifecycle remain independent of the game renderer.
- **Level 6 — Game Runtime and Execution** owns game sessions and simulation.
  Level 8 may import captured gameplay footage, but video playback/export must
  not require a running game session or depend on gameplay execution.
- **Level 7 — Audio Engine and Audio Workstation** owns audio device handling,
  real-time audio processing, DSP, mixing, and audio workstation processing.
  Level 8 owns audiovisual clip placement, synchronization, and video-project
  export orchestration; it calls audio capabilities through explicit contracts
  rather than implementing a competing audio engine.
  
## Dependency direction

- Level 8 may depend on Levels 1 through 7 through explicit public contracts.
- Levels 1 through 7 must not depend on Level 8.
- The Video Editing Studio must not require the 3D scene editor, game runtime,
  or a live scene to create, edit, preview, or export a conventional video
  project.
- The timeline model and media engine must be usable independently of the
  workstation UI.
- Audio integration must preserve Level 7 ownership of audio processing and
  must not introduce a reverse dependency from Level 7 to Level 8.
- Circular dependencies are forbidden.

## Architectural invariants

1. Timeline time is represented with an explicit rational timebase or another
   documented frame-accurate representation. Floating-point seconds alone
   must not be the authoritative identity for edit positions.
2. Sequence frame rate, source frame rate, timestamps, variable-frame-rate
   media, audio sample positions, and timecode conversions have explicit
   semantics. Synchronization must not rely on accumulating rounded frame
   durations.
3. Editing operations are non-destructive by default. Source media remains
   immutable unless a separately requested destructive operation is explicit.
4. The timeline document is authoritative for edit decisions; UI selection,
   playhead widgets, and monitor state are presentation/controller state.
5. Decode, effect, preview, and export work must be scheduled so expensive
   background processing does not block interactive editing or cause
   uncontrolled memory growth.
6. Audio/video synchronization is maintained across seek, playback, pause,
   speed changes, export, and variable-frame-rate source handling, with drift
   observable and bounded by documented policy.
7. Codec, container, pixel format, bit depth, color space, HDR mode, and hardware
   acceleration support are queried and validated. Unsupported capabilities
   must be reported or use an explicit fallback.
8. Preview quality reductions and proxy usage must not silently change final
   export quality or source interpretation.
9. Export jobs use explicit immutable settings snapshots and report progress,
   cancellation, failures, and output validation results. A completed export
   must not be reported before the output is finalized and validated.
10. Cache and proxy data are derived and reproducible; cache invalidation is
    based on source identity, processing parameters, and relevant tool versions.
11. Project/session formats are versioned and support safe recovery from
    interrupted editing or export operations.
12. Desktop and Android support may differ according to device, codec, storage,
    and performance capabilities; differences and unavailable features must
    be explicit rather than simulated as successful operations.

## Suggested internal areas

These are architectural areas, not claims that corresponding modules already
exist:

- Video Project, Sequence, and Session Model
- Media Ingest, Probing, and Asset Relinking
- Timeline Core, Timebase, and Edit Operations
- Track, Clip, Transition, and Nested Sequence Model
- Playback Scheduler and Preview Monitor
- Demuxing, Decoding, and Frame Processing
- Compositing, Effects, Masks, and Keying
- Color Management, Grading, and HDR/SDR Output
- Titles, Graphics, and Subtitle Systems
- Audio Timeline and Level 7 Integration
- Proxy, Thumbnail, Waveform, and Media Cache Services
- Export Profiles, Encoding, Muxing, and Render Queue
- Workstation UI and Editing Interaction
- Media Diagnostics, Performance, and Recovery

## Dedicated color modules

- System 73 — `ColorCorrection/`: technical per-clip correction and color-science helpers.
- System 74 — `ColorGrading/`: creative grading curves, color wheels, hue-selective bands, `.cube` LUT processing and the grading processor. This directory is its sole authoritative home.

## Implementation status

This level is introduced as an architectural directory and scope document.
Concrete modules, build targets, public APIs, codecs, timeline engine,
playback/preview backends, workstation UI, export pipeline, and tests must be
added only when their implementations are established and verified.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
