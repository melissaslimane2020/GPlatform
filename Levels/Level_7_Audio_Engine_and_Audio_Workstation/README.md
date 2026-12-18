# Level 7 — Audio Engine and Audio Workstation

## Purpose

Level 7 establishes GPlatform's dedicated audio production and runtime-audio
subsystem. It is not merely a file player: it covers audio asset preparation,
real-time playback, signal processing, mixing, spatial presentation, authoring,
and the tools required to build and manage complete audio experiences.

The level provides a coherent architecture for both interactive game audio and
audio-production workflows, while keeping audio processing independent from
gameplay rules and graphics rendering.

This directory defines architectural ownership and boundaries. It does not
claim that every capability described here is already implemented.

## Ownership and scope

Level 7 is responsible for:

- **Audio engine core:** device abstraction, output-device discovery, audio
  context lifecycle, backend selection, capability reporting, and a stable
  platform-independent audio API.
- **Real-time audio processing:** callback or render-thread scheduling,
  buffer management, sample-rate handling, channel layouts, format conversion,
  resampling, latency control, underrun/overrun handling, and safe shutdown.
- **Playback and voice management:** clips, streams, voices, looping, seeking,
  scheduling, prioritization, concurrency limits, and lifecycle management.
- **Mixing architecture:** buses, channel strips, routing graphs, submixes,
  master output, gain staging, pan/balance, mute/solo, metering, and controlled
  summing without unintended clipping.
- **Digital signal processing (DSP):** filter chains, equalization, dynamics
  processing, compression, limiting, gating, distortion, modulation, delay,
  reverb, and extensible effect nodes with explicit processing contracts.
- **Spatial and interactive audio:** listener and emitter interfaces, 2D/3D
  attenuation, distance curves, panning, occlusion/obstruction inputs,
  environmental sends, and capability-aware spatialization.
- **Audio content pipeline:** import and validation, metadata inspection,
  waveform/peak analysis, loudness analysis, conversion, normalization where
  explicitly requested, streaming preparation, and derived audio artifacts.
- **Audio workstation and authoring:** multitrack sessions, timeline editing,
  clip placement and trimming, non-destructive edits, automation lanes,
  track grouping, routing, effect racks, markers, and session organization.
- **Recording and capture:** input-device integration, monitoring, recording
  sessions, take management, and capture permissions where supported by the
  host platform.
- **Automation and control:** parameter automation, envelopes, snapshots,
  transport controls, MIDI or other controller integration when supported,
  and deterministic command/event boundaries.
- **Project interchange and persistence:** versioned session documents,
  references to managed source assets, editable processing metadata, and
  export/render settings. Source assets remain owned by Level 2.
- **Diagnostics and performance:** CPU and buffer-budget monitoring, latency
  measurements, clipping/overload detection, device errors, voice statistics,
  and actionable failure reporting.

## Boundaries with other levels

- **Level 1 — Foundation** owns general-purpose jobs, events, memory/resource
  primitives, configuration, logging, tracing, and dependency services.
  Level 7 consumes these facilities but owns audio-specific real-time
  scheduling and DSP behavior. The audio callback must not perform blocking
  logging, allocation, file I/O, or other unbounded work.
- **Level 2 — Project, Asset, and Content Management** owns asset identity,
  storage, registry, references, import lifecycle, and source-content ownership.
  Level 7 requests and produces audio-related assets through its contracts; it
  does not create a competing project asset database.
- **Level 3 — 3D World and Scenes** owns world entities, transforms, hierarchy,
  and spatial scene state. Level 7 consumes listener/emitter state through
  explicit interfaces or snapshots; it does not own world or scene structure.
- **Level 4 — 3D Content Creation and Editing** owns general 3D authoring and
  editable geometry. Level 7 owns audio-specific authoring and workstation
  workflows, not 3D modeling or mesh editing.
- **Level 5 — Rendering and 3D Engine** owns visual rendering, GPU pipelines,
  shaders, lighting, and frame presentation. Level 7 owns audio output and
  signal processing; it must not route audio through the graphics renderer.
- **Level 6 — Game Runtime and Execution** owns game-session lifecycle,
  simulation, gameplay rules, and input/gameplay execution. Level 7 exposes
  audio capabilities and consumes audio commands/events or runtime snapshots
  through stable lower-level contracts. The game runtime must not depend on
  Level 7 implementation details. Application composition binds the runtime's
  audio-facing ports to the selected audio backend.

## Dependency direction

- Level 7 may depend on Levels 1 through 6 through explicit public contracts.
- Levels 1 through 6 must not depend on Level 7.
- Runtime integration must use dependency inversion: lower-level runtime
  contracts or shared event/command channels describe requests, while the
  application/host composition layer connects those contracts to Level 7.
- The audio workstation may be hosted by an editor application, but its core
  processing and session model must not depend on editor UI implementation.
- Circular dependencies are forbidden.

## Architectural invariants

1. Real-time processing has a bounded execution budget. Audio callbacks must
   avoid blocking operations, unbounded locks, file/network I/O, and avoidable
   dynamic allocation.
2. Device loss, device switching, underruns, invalid formats, and backend
   failures have explicit observable states and recovery policies.
3. Audio assets distinguish source media from imported/converted derivatives;
   edits and workstation sessions preserve source references and non-destructive
   intent unless destructive processing is explicitly requested.
4. Sample rate, channel layout, sample format, buffer size, and latency are
   explicit at every relevant boundary. Implicit incompatible conversions are
   not allowed.
5. Mixing uses documented gain, routing, and headroom rules. Clipping,
   overload, and limiter activity must be measurable rather than silently
   hidden.
6. DSP nodes declare their input/output format, channel behavior, latency,
   state lifecycle, and real-time safety requirements.
7. Spatial audio consumes authoritative world/listener data without taking
   ownership of scene transforms or gameplay policy.
8. Workstation edits, automation, and session files are versioned and
   recoverable; undo/redo and non-destructive editing must have defined state
   semantics.
9. Platform capabilities are queried. Unsupported recording, spatialization,
   device, codec, or controller features must be reported as unavailable or
   use an explicitly identified fallback, never represented as successful.
10. Desktop and Android may use different audio backends and device policies,
    but share documented engine and content contracts where applicable.

## Suggested internal areas

These are architectural areas, not claims that corresponding modules already
exist:

- Audio Core, Devices, and Backend Abstraction
- Real-Time Mixer and Voice Management
- Audio Buffering, Streaming, and Resampling
- DSP Graph and Effect Processing
- Buses, Routing, Metering, and Mastering
- 2D/3D Spatial Audio and Listener Integration
- Audio Asset Import, Analysis, and Conversion
- Workstation Session and Timeline Model
- Tracks, Clips, Automation, and Non-Destructive Editing
- Recording, Monitoring, and Take Management
- Audio Export, Rendering, and Interchange
- Audio Diagnostics, Latency, and Performance

## Implementation status

## Canonical implementation layout

All audio-engine implementation, public audio APIs, workstation playback-control
contracts, integration adapters, documentation, and audio-specific tests are
maintained inside this Level 7 directory. This directory is the single source
of truth for audio-domain behavior. The application-facing desktop editor window
and its visual presentation remain in Level 10, which consumes Level 7 contracts.

- `AudioDeviceRecovery/` — System 66 canonical owner of device-loss monitoring, retry policy, interruption state, public API, tests, and documentation.
- `AudioQualityDiagnostics/` — System 67 canonical owner of DSP quality metrics, clipping/non-finite sample detection, click candidates, boundary discontinuities, peak/RMS analysis, and audio quality tests.
- `Engine/` — audio engine, device/playback implementation, public audio API,
  DSP/mixing/voice systems, build target, and engine tests.
- `Workstation/` — audio workstation playback-control API and its build target.
  It owns preview-voice lifetime and per-source transport/control operations.
  The desktop Audio Editor window and its Win32/theme presentation adapter
  remain in Level 10; they consume the public Workstation contract without
  moving UI dependencies into the audio domain.
- `Integrations/` — audio-facing adapters consumed by Foundation and Runtime.
- `Documentation/` — audio engine and standalone build documentation.

The audio-domain implementation files were relocated here from their former
top-level, Foundation, Runtime, `include/`, `src/`, `tests/`, and `docs/`
locations. The workstation playback-control contract is also owned here.
Level 10 retains only the application-facing editor presentation. The root
build delegates audio target ownership to this level.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 7 may depend on systems in Level 7 and all lower levels (Levels 1 through 6). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.

## Android device backend

[Engine/AndroidAudioBackend](Engine/AndroidAudioBackend/README.md) is the intended Android-specific device/output adapter for this level's existing audio engine contracts. It must not duplicate the mixer, DSP, or audio content pipeline. `Engine/include/GPlatform/Audio/AndroidAudioDevice.hpp` adapts Activity pause/focus interruptions to the existing AudioEngine and its miniaudio-owned Android native output device. The `GPlatformAndroidAudio` CMake target exports `libgplatform_audio.so` with a versioned C ABI, and the generated GameActivity host loads it and forwards resume/pause/focus transitions. It deliberately does not add a second mixer or an Oboe output graph. The device lifecycle is wired to the generated GameActivity host. It is not yet connected to Level 6's session coordinator or Level 2's cooked audio asset loading. Physical-device latency, sample-rate, underrun and recovery behavior still require Android NDK/device verification.
