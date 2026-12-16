# Level 9 — Screen Recording and Content Creation

## Purpose

Level 9 defines GPlatform's screen-capture and creator-recording subsystem. It
provides a controlled workflow for capturing desktop displays, application
windows, selected regions, and supported device or application sources, then
producing media files and creator-ready recording outputs.

This level owns the capture session and recording pipeline. It is distinct from
Level 8: Level 9 acquires live screen/audio sources and records them, while
Level 8 edits, composites, previews, and exports existing media on a timeline.
A recording may be handed to Level 8 as source media through explicit asset and
media contracts, but neither level owns the other's lifecycle.

This directory establishes architectural ownership and boundaries. It does not
claim that a recorder, capture backend, encoder, or creator UI is already
implemented.

## Ownership and scope

Level 9 is responsible for:

- **Recording project and session model:** capture profiles, source selections,
  session metadata, output destinations, recording state, timestamps, and
  recoverable session manifests.
- **Screen and window capture:** display enumeration, monitor selection,
  application/window capture, region selection, multi-display policy, capture
  bounds, scaling, orientation, and platform-specific capture permissions.
- **Capture source abstraction:** a consistent source contract for supported
  screens, windows, application surfaces, cameras, and other approved inputs.
  Unsupported or unavailable sources must be reported explicitly.
- **Frame acquisition and timing:** frame delivery, timestamps, frame pacing,
  variable capture rates, dropped-frame accounting, synchronization, and
  bounded buffering between capture and encoding.
- **Audio capture:** microphone and system/application audio source selection,
  device lifecycle, sample timestamps, channel configuration, and
  audio/video synchronization. Audio processing and DSP remain owned by
  Level 7 and are consumed through explicit interfaces.
- **Recording controls and lifecycle:** start, pause, resume, stop, segment
  finalization, cancellation, error recovery, and clear state transitions.
  A recording is complete only after its container and metadata are finalized.
- **Encoding and container output:** codec/container capability discovery,
  quality and bitrate profiles, resolution and frame-rate settings, hardware
  acceleration where supported, muxing, output validation, and explicit
  fallback behavior.
- **Creator capture overlays:** optional cursor visibility, click indicators,
  keystroke visualization, camera overlay composition, and recording status
  indicators. Capture overlays must be configurable and must not silently
  alter the captured source.
- **Capture annotation and markers:** user-created markers, chapter cues,
  take notes, and timestamped events that can be exported as metadata for
  downstream editing.
- **Content output and handoff:** organized recording outputs, thumbnails and
  metadata, asset registration through Level 2 contracts, and handoff to
  Level 8 for editing without coupling the recorder to the video timeline.
- **Hotkeys and interaction:** configurable global or application-scoped
  shortcuts, permission-aware activation, conflict reporting, and accessible
  recording controls.
- **Diagnostics and performance:** capture latency, frame drops, encoder load,
  audio drift, buffer pressure, storage throughput, device/permission failures,
  and actionable session diagnostics.
- **Platform backends:** desktop and Android capture adapters based on each
  platform's supported APIs, permission model, and hardware capabilities.
  Capability differences must be visible; unsupported behavior must not be
  simulated as a successful recording.

## Boundaries with other levels

- **Level 1 — Foundation** owns general-purpose jobs, events, memory/resource
  primitives, configuration, logging, tracing, and dependency services.
  Level 9 consumes these facilities and defines capture-specific scheduling
  and resource policies.
- **Level 2 — Project, Asset, and Content Management** owns asset identity,
  storage, registry, references, and import lifecycle. Level 9 owns recording
  sessions and capture metadata; finalized media and derived artifacts are
  registered through Level 2 contracts rather than a second global registry.
- **Level 3 — 3D World and Scenes** owns world and scene structure. Level 9 may
  capture a display showing a scene, but it does not own or modify scene data.
- **Level 4 — 3D Content Creation and Editing** owns 3D authoring and editable
  geometry. Level 9 captures the visible output of authoring tools without
  taking ownership of their documents or editing operations.
- **Level 5 — Rendering and 3D Engine** owns real-time 3D rendering and frame
  presentation. Level 9 may capture presented output through supported
  operating-system or application capture interfaces; it must not become a
  replacement render pipeline or require changes to scene rendering merely to
  record the screen.
- **Level 6 — Game Runtime and Execution** owns game sessions and simulation.
  Level 9 may record gameplay as one supported capture scenario, but recording
  must not own gameplay state or require the game runtime for ordinary desktop
  and application capture.
- **Level 7 — Audio Engine and Audio Workstation** owns audio devices,
  real-time audio processing, DSP, mixing, and spatial audio. Level 9 owns
  selection and synchronized acquisition of recording audio sources, then
  delegates processing through stable Level 7 contracts.
- **Level 8 — Video Editing Studio** owns media timelines, non-destructive
  editing, compositing, grading, preview, and final video post-production.
  Level 9 owns live capture and recording finalization. It may send completed
  recordings and metadata to Level 8, but must not embed or duplicate the
  Level 8 timeline or export editor.

## Dependency direction

- Level 9 may depend on Levels 1 through 8 through explicit public contracts.
- Levels 1 through 8 must not depend on Level 9.
- Level 9 must remain usable for screen recording without requiring the 3D
  scene editor, a running game session, or the Level 8 editing workspace.
- Handoff to Level 8 and registration through Level 2 must use explicit
  interfaces and preserve ownership boundaries.
- Circular dependencies are forbidden.

## Architectural invariants

1. Capture source selection, operating-system permissions, and platform
   capabilities are validated before recording begins.
2. Capture timestamps are authoritative and monotonic within a session;
   audio/video synchronization must not rely on accumulating rounded frame
   durations.
3. Capture, buffering, encoding, and file writing use bounded queues and
   explicit backpressure/drop policies so slow storage or encoders cannot
   cause uncontrolled memory growth.
4. Dropped frames, capture gaps, audio discontinuities, and synchronization
   drift are measured and reported rather than silently hidden.
5. Pause, resume, stop, cancellation, and failure have defined state
   transitions. Output containers and session metadata are finalized or
   marked incomplete accurately after interruption.
6. Codec, container, pixel format, resolution, frame rate, color space, and
   hardware-encoder support are queried and validated. Fallbacks are explicit.
7. Audio source selection and capture do not bypass Level 7 ownership of audio
   processing and DSP.
8. Recording files are not reported as successfully completed until writing,
   muxing, finalization, and applicable output validation have succeeded.
9. Capture overlays and annotations are opt-in and independently configurable;
   they must not modify source content unexpectedly.
10. Desktop and Android capabilities, permission prompts, protected-content
    restrictions, and device limitations are documented and surfaced honestly.
11. Recording sessions and output metadata are versioned and recoverable where
    the platform and container format permit.
12. Captured media is handed to the asset system and optional editing workflow
    through explicit contracts; source recordings remain intact by default.

## Suggested internal areas

These are architectural areas, not claims that corresponding modules already
exist:

- Recording Project, Profile, and Session Model
- Display, Window, and Region Enumeration
- Platform Screen-Capture Backends
- Capture Source and Frame Acquisition
- Frame Clock, Timestamping, and Synchronization
- Microphone and System-Audio Capture Adapters
- Capture Buffering and Backpressure
- Encoder Capability Discovery and Configuration
- Video Encoding, Audio Encoding, and Container Muxing
- Cursor, Click, Camera, and Keystroke Overlays
- Markers, Chapters, and Session Annotations
- Recording Controls, Hotkeys, and Session Recovery
- Output Validation, Metadata, and Asset Handoff
- Level 7 Audio and Level 8 Video Editing Integration
- Desktop and Android Capability/Permission Adapters
- Capture Diagnostics and Performance Monitoring

## Implemented module

The Windows desktop recorder implementation is owned by this directory:

- `include/GPlatform/Creator/ScreenRecorder.hpp` — public recording API,
  display/audio device descriptors, capture configuration, recording state,
  statistics, and region validation.
- `FrameTiming/` — System 84's sole monotonic clock and frame timestamp
  implementation, consumed by the recorder through `GPlatformFrameTiming`.
- `src/ScreenRecorder.cpp` — DXGI Desktop Duplication with D3D11 staging
  readback, selected-output enumeration, region cropping, Media Foundation
  H.264 encoding, WASAPI loopback/microphone acquisition, and synchronized
  audio/video sample submission.
- `MP4Validation/` — System 85's sole MP4 validation implementation,
  public validation contract, Media Foundation stream/sample inspection,
  and module-owned validation tests. The recorder consumes this module only
  through its public `GPlatform/Recording/Mp4Validator.hpp` API.
- `tests/ScreenRecorderConfigTests.cpp` — capture-region contract tests.
- `CMakeLists.txt` — composes the standalone recorder, frame-timing, and
  MP4-validation modules without duplicating their implementation sources.

The existing Creator Studio window remains an application integration point:
it consumes the public Level 9 API and receives the module include path and
library through `GPlatformScreenRecorder`. It does not own recorder
implementation files. The root project composes the module through
`add_subdirectory`; no second recorder implementation is compiled into the
application.

System 84 is independently owned by `FrameTiming/`; the recorder only consumes
its public timing API. System 85 is independently owned by `MP4Validation/`;
the recorder only consumes its public validation API. The implementation currently provides Windows desktop display selection,
DXGI capture, optional region capture, H.264 MP4 output, optional system audio
and microphone capture, encoder preference selection, frame timing/drop
statistics, and finalized-file validation. Window-specific capture, Android
capture, camera overlays, annotation tracks, hotkey management, and session
recovery are not claimed as implemented by this migration.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 9 may depend on systems in Level 9 and all lower levels (Levels 1 through 8). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
