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

## Implementation inventory and execution status

### Verified repository inventory

The repository currently contains **nine concrete Level 8 modules**. Their directories and the available public headers, implementation files, build definitions, and test sources were inspected on `main`. This is a source/build-registration inventory, not a claim that every advertised Video Editing Studio capability is complete or that the tests have been executed on this inspection.

| Module | System | Concrete implementation evidence | Build integration | Focused tests and CTest registration | Current evidence-based status |
|---|---:|---|---|---|---|
| `TimelineClips/` | 68 | `TimelineEngine.hpp`, `TimelineSerializer.cpp`, `TimelineVisualEffectsEngine.cpp` | Sources are compiled into `GPlatformRuntime` by `src/CMakeLists.txt`; no separate module CMake target is declared here. | `TimelineEngineTests.cpp` → `GPlatform.TimelineEngine`; `TimelineExportIntegrationTests.cpp` → `GPlatform.TimelineExportIntegration` | Implemented timeline model, serialization, evaluation and shared effects path; root-build owned. |
| `KeyframesAndTemporalAutomation/` | 72 | Header-only `Keyframes.hpp` | `GPlatformKeyframes` interface target; registered from the root CMake build. | `KeyframesAndTemporalAutomationTests.cpp` → `GPlatform.KeyframesAndTemporalAutomation` | Implemented header-only automation API with focused test target. |
| `ColorCorrection/` | 73 | `ColorCorrection.hpp` | `GPlatformColorCorrection` interface target; linked publicly by `GPlatformRuntime`. | `TimelineColorCorrectionTests.cpp` → `GPlatform.TimelineColorCorrection` | Implemented correction model/helpers; processing integration is consumed by timeline/runtime code. |
| `ColorGrading/` | 74 | `ColorGrading.hpp`, `ColorGrading.cpp` | `GPlatformColorGrading` static library; publicly depends on `GPlatformColorCorrection` and is linked by `GPlatformRuntime`. | `TimelineColorGradingTests.cpp` → `GPlatform.TimelineColorGrading` | Implemented CPU grading and LUT module with dedicated tests. |
| `VideoComposition/` | 76 | `TimelineVideoCompositionRuntime.hpp/.cpp` | `GPlatformVideoComposition` static library; added and linked by `src/CMakeLists.txt`. | `TimelineVideoCompositionTests.cpp` → `GPlatform.TimelineVideoComposition` | Implemented CPU layer compositor and transition rasterizer. |
| `MediaFoundationDecoder/` | 77 | `MediaFoundationDecoder.hpp/.cpp` | Module exports `GPlatformMediaFoundationDecoder`; implementation is compiled into `GPlatformRuntime`, and the module target supplies Media Foundation link dependencies. | `MediaFoundationDecoderTests.cpp` → `GPlatform.MediaFoundationDecoder` | Implemented Windows Media Foundation decoder; platform-specific. |
| `TimelinePlaybackRuntime/` | 78 | `PlaybackController.hpp`, `TimelinePlaybackRuntime.cpp`, `TimelinePlaybackScheduler.cpp` | Module exports public include/dependency boundary; runtime and scheduler sources are compiled by the root runtime target. | `PlaybackControllerTests.cpp` → `GPlatform.PlaybackController`; `TimelinePlaybackIntegrationTests.cpp` → `GPlatform.TimelinePlaybackIntegration` | Implemented transport/scheduling path with a dedicated integration test; platform integration may be skipped when its runtime prerequisites are unavailable. |
| `AudioVideoSynchronization/` | 79 | `TimelineAudioMixer.hpp` | `GPlatformAudioVideoSynchronization` interface target; links to Level 7 audio and is linked publicly by `GPlatformRuntime`. | `AudioVideoSynchronizationTests.cpp` → `GPlatform.AudioVideoSynchronization` | Implemented synchronization/audio bridge contract and tests; Level 7 retains device/DSP ownership. |
| `TimelineOfflineRenderer/` | 80 | `TimelineOfflineRenderer.hpp/.cpp` | Implementation is compiled into `GPlatformRuntime`; no separate module CMake target is declared here. | `TimelineOfflineRendererTests.cpp` → `GPlatform.TimelineOfflineRenderer` | Implemented deterministic snapshot-based frame-rendering path with injected frame provider/sink. |

The system numbers above follow the owning module READMEs and must not be confused with directory order. The root CMake build currently registers **eleven Level 8 CTest cases across these nine modules**: one each for Keyframes, ColorCorrection, ColorGrading, VideoComposition, MediaFoundationDecoder, AudioVideoSynchronization and TimelineOfflineRenderer, plus the TimelineEngine and TimelineExportIntegration cases for TimelineClips, and the PlaybackController and TimelinePlaybackIntegration cases for TimelinePlaybackRuntime.

### Build and ownership integration map

The integration graph observed in the repository is:

```text
Level 2 asset identity / asset references
                 |
                 v
System 68 TimelineClips ----> System 72 Keyframes
       |       |   \--------> System 73 ColorCorrection
       |       |              System 74 ColorGrading
       |       v
       |    System 78 TimelinePlaybackRuntime <---- System 77 MediaFoundationDecoder
       |       |                  |
       |       |                  +----> System 79 AudioVideoSynchronization
       |       |                                  |
       |       |                                  v
       |       |                               Level 7 Audio
       |       v
       +----> System 80 TimelineOfflineRenderer
       |                  |
       +--------------> System 76 VideoComposition
                          |
                          v
                 shared final-frame composition

Level 5 owns the D3D11 viewport/rendering backend; Level 8 playback consumes it.
```

This is a responsibility/dependency view, not a claim that every arrow is represented by a separate CMake target. The concrete build ownership is:

- The root `CMakeLists.txt` adds the AudioVideoSynchronization, KeyframesAndTemporalAutomation, ColorCorrection and ColorGrading module directories. It links ColorCorrection, ColorGrading and AudioVideoSynchronization publicly to `GPlatformRuntime`.
- `src/CMakeLists.txt` compiles the MediaFoundationDecoder, TimelinePlaybackScheduler, TimelineVisualEffectsEngine, TimelineOfflineRenderer and TimelineSerializer implementation files into `GPlatformRuntime`. It adds the TimelinePlaybackRuntime, MediaFoundationDecoder and VideoComposition module directories and links their exported targets to the runtime.
- `VideoComposition` and `ColorGrading` own standalone static-library implementation targets. The Keyframes, ColorCorrection, AudioVideoSynchronization, MediaFoundationDecoder and TimelinePlaybackRuntime directories export interface targets for header/dependency boundaries.
- TimelineClips and TimelineOfflineRenderer currently rely on root/runtime source and test registration rather than separate module CMake targets. Do not infer that a directory is unbuilt merely because it lacks its own `CMakeLists.txt`.
- Root CMake registers the eleven focused Level 8 tests listed above. Playback and export integration tests use return code `77` as an explicit skip condition for unavailable runtime/Media Foundation encoder prerequisites; a skipped test is not a passing execution.

### Per-module execution, integration and test plan

The following matrix is the required repeatable verification plan. A test is considered **passed** only when its executable actually runs and returns success. CMake registration or the presence of a test source is not evidence of an executed pass.

| Module | Unit-level verification | Integration verification | Required failure/edge coverage |
|---|---|---|---|
| TimelineClips (System 68) | Build TimelineEngine and serializer tests; validate rational frame-rate conversion, state validation, clip boundaries, ordering, transitions, markers, automation attachment, serialization round-trip and malformed/truncated input rejection. | Run TimelineExportIntegration against real timeline snapshots, asset references, decoder, composition, audio bridge and mux/readback path. | Invalid/overflowing time ranges, invalid references, duplicate IDs, corrupt serialization, interrupted/failed export, deterministic snapshots and edits during render. |
| KeyframesAndTemporalAutomation (System 72) | Build and run lane tests for insertion/replacement/removal, sorting, validation, all interpolation modes and endpoint clamping. | Evaluate animated opacity, transforms and audio automation through TimelineClips and playback; verify audio values are handed to Level 7 rather than processed here. | Negative/duplicate timestamps, non-finite values, invalid interpolation, empty lanes, extreme tick values and deterministic evaluation. |
| ColorCorrection (System 73) | Build and run parameter validation, neutral-state, transfer-function and tone-map tests. | Verify per-clip correction survives timeline editing/serialization and is applied in the shared preview/offline evaluation path before composition. | Invalid/non-finite parameters, channel boundaries, neutral identity, clipping/tone-map behavior and consistent CPU output. |
| ColorGrading (System 74) | Build static library and run curve, wheel, hue-band, LUT parser/cache/interpolation and processor tests. | Verify clip grading state survives undo/redo and serialization and that preview and offline render call the same grading implementation. | Malformed .cube files, invalid domains, cache bounds/invalidation, neutral LUT identity, interpolation boundaries and deterministic frame output. |
| VideoComposition (System 76) | Build compositor and test layer ordering, alpha blending, transition types, dimensions, timestamps and invalid frame rejection. | Feed the same evaluated layers to interactive preview and TimelineOfflineRenderer; compare CPU reference pixels and transition progress. | Null/empty layers, malformed stride/storage, mismatched dimensions, non-finite opacity/progress, extreme sizes and deterministic output. |
| MediaFoundationDecoder (System 77) | Build on supported Windows toolchains; test open/close, stream selection, PTS/duration, queue bounds, dequeue modes, seek, EOS and failure state. | Exercise decoder scheduling through TimelinePlaybackRuntime and decoder/provider use in offline export; validate audio/video stream timing. | Missing/corrupt media, unsupported streams, queue saturation, seek discontinuities, timeout, shutdown races and decoder failure propagation. |
| TimelinePlaybackRuntime (System 78) | Run PlaybackController tests for play/pause/stop, seek/frame seek, scrub, loop, rate and monotonic-clock behavior; separately test scheduler queue/lifecycle behavior. | Run TimelinePlaybackIntegration with TimelineClips, MediaFoundationDecoder, VideoComposition, Level 7 audio bridge and Level 5 viewport. | Stale frames/PCM after seek, clip enter/exit, decoder failure, rate changes, dropped frames, shutdown, wrong-thread calls and bounded A/V drift. |
| AudioVideoSynchronization (System 79) | Run clock mapping, drift estimation/smoothing, bounded correction, discontinuity re-anchor, PCM flush and callback-safety tests. | Verify Level 8 playback snapshots and the Level 7 audio-device/mixer contract remain synchronized through seek, pause/resume, loop and rate changes. | Counter wrap/reset, sample-rate changes, large drift, repeated discontinuities, stale queued PCM and no callback-side allocation/locking/blocking. |
| TimelineOfflineRenderer (System 80) | Run deterministic frame-range, frame-count, snapshot isolation, provider/sink failure, cancellation and statistics tests. | Render a timeline using the same effect/composition evaluation as preview and validate output frames through the export integration test. | Empty/invalid ranges, extreme duration, cancellation between frames, failed provider/sink, concurrent timeline edits and incomplete output not marked complete. |

### Cross-module integration gates

The module tests above are necessary but not sufficient. The following gates must be maintained as the studio grows:

1. **Configure/build gate:** configure the supported Windows 10/11 x64 toolchain with `GPLATFORM_BUILD_TESTS=ON`; build `GPlatformRuntime` and every Level 8 test target. Verify that every source is compiled once and every module's public include/link requirements are explicit.
2. **Timeline-to-preview gate:** load a timeline snapshot, evaluate active clips/transitions and automation, decode source samples, apply correction/grading/effects, compose the final frame and deliver it to the preview viewport.
3. **Timeline-to-audio gate:** map timeline ticks to the Level 7 audio clock, submit timeline audio, and verify bounded drift and stale-PCM flushing across all discontinuities.
4. **Timeline-to-export gate:** freeze a timeline snapshot, render the exact frame range through the shared effect/composition path, encode/mux audio and video, read back the output and validate timestamps, dimensions, frame count and completion.
5. **Persistence/recovery gate:** round-trip timeline state and asset references; test corrupted/truncated documents and interrupted export/recovery behavior.
6. **Resource/performance gate:** measure decode/encode throughput, queue/cache bounds, memory pressure, dropped frames and cancellation responsiveness under long timelines and multiple active clips.
7. **Dependency/ownership gate:** ensure Level 8 depends only downward or on acyclic same-level public contracts; Level 7 owns audio DSP/device processing, Level 2 owns global asset identity, Level 5 owns the viewport backend, and no lower level gains a dependency on Level 8.

### Implementation gaps and roadmap

Nine concrete modules do **not** mean the entire Video Editing Studio described in the Purpose and Scope sections is complete. The repository inventory above does not establish complete implementations for the following broad capabilities:

- A dedicated video-project/session model with sequence profiles, project versioning, autosave and recovery lifecycle.
- Complete media ingest/probing, relinking/offline-media UX, interchange import and proxy/optimized-media lifecycle through Level 2.
- A complete workstation UI with media bins, source/program monitors, timeline interaction, effect panels, scopes and export controls.
- Full title/graphics/subtitle authoring and interchange/export workflows.
- Production-grade codec/container coverage, export profiles, resumable render queues and broad hardware-accelerated processing.
- Complete color-management/HDR/SDR output policy and device/display validation.
- End-to-end performance, stress, recovery and cross-device verification beyond the focused tests currently registered.

Recommended implementation order:

1. **Stabilize contracts and build ownership:** keep the nine modules' public APIs, dependency direction, CMake ownership and CTest registration aligned with this inventory.
2. **Complete project and media lifecycle:** integrate Level 2 asset identity/import/relinking with a versioned video project/session and deterministic recovery.
3. **Close preview correctness:** validate decode → timeline evaluation → automation/color/effects → composition → viewport as one reproducible path.
4. **Close audiovisual playback:** validate scheduler, Level 7 audio bridge and drift handling through discontinuities and long-running playback.
5. **Close export correctness:** make offline render, encoding/muxing, cancellation, readback and output validation a single verified job lifecycle.
6. **Complete workstation workflows:** connect UI controls to public timeline/media/runtime contracts without moving authoritative edit state into widgets.
7. **Expand quality gates:** add stress, malformed-media, recovery, performance, HDR/color and supported-platform coverage as each capability is implemented.

### Truthful status rules

- **Implemented** means the implementation exists and its owning source/API can be identified.
- **Build-integrated** means the root/runtime CMake graph actually compiles or links it.
- **Test-registered** means a concrete executable and CTest entry are declared.
- **Test-passed** means the test was executed in a recorded supported environment and returned success.
- **Integrated-and-verified** means the relevant cross-module workflow was executed end to end and its output/behavior was checked.
- **Planned / partial / platform-limited** must remain explicit when implementation or supported execution evidence is missing.

At this revision, this document records source and build/test registration evidence from the repository. It does not mark the eleven CTest cases as executed, and it does not promote the remaining planned studio capabilities to implemented status.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
