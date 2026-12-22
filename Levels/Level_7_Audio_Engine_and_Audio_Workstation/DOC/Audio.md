# Audio System: Full-Project Architecture, Gap Analysis, and Implementation Roadmap

> **Document status:** Architecture audit and requirements baseline  
> **Repository:** `melissaslimane2020/GPlatform`  
> **Audited branch:** `main`  
> **Canonical owner:** Level 7 — `Levels/Level_7_Audio_Engine_and_Audio_Workstation/`  
> **Scope:** Runtime audio engine, audio workstation, recording, editing, mixing, DSP, project/assets, scene/game integration, video synchronization, Studio UX, export, testing, diagnostics, and platform support.

---

## 1. Purpose and audit rules

This document defines the complete target scope for GPlatform Audio. It is not a claim that every listed capability already exists. Each item is classified as:

- **Present:** directly visible in the inspected source or build files.
- **Partial:** a foundation exists, but it does not yet constitute the complete production workflow.
- **Missing / not evidenced:** the inspected implementation does not establish the capability. It must be verified against the full tree before being treated as an implementation defect.
- **Required:** target behavior that the product must provide, regardless of current status.

The audit distinguishes the **Audio Engine** (real-time playback and signal processing), the **Audio Workstation** (authoring, editing, recording, mixing and mastering), and the **Studio presentation layer**. These are related but must not be collapsed into one ownership boundary.

No duplicate public API tree should be introduced at repository root. Public C++ interfaces remain in the owning Level 7 system's `include/` directory. Level 7 owns audio-domain contracts and runtime behavior; other levels own their own project, scene, video, runtime and UI domains.

## 2. Executive assessment

The current Level 7 foundation is substantial in playback/runtime engineering. The inspected source demonstrates:

- A standalone, platform-neutral C++20 audio target using miniaudio as the device/playback backend.
- A C ABI intended for scripting and FFI clients.
- Voice lifecycle/state management, bounded command queues, voice pooling, allocation admission and memory budgets.
- Priority scheduling, voice stealing, virtualization, concurrency rules and named voice groups.
- Hierarchical mixer buses, routing, mute/solo, per-bus DSP, ducking and acoustic environment configuration.
- Frame-domain scheduling, seeking, loop regions, gapless preloading, playback queues and playback-state/history persistence.
- Multi-listener spatial playback, distance management, Doppler, acoustic zones, geometry occlusion and smoothed transmission.
- DSP chain publication/retirement, callback profiling and a quality-diagnostics stage.
- Audio automation lanes and playback automation for buses, voices, sources and DSP parameters.
- Waveform peak/RMS pyramids and a destructive PCM waveform editor with selection, clipboard-like operations and local undo/redo.
- Device interruption/recovery components and offline/no-device PCM testing.
- Scene audio-source serialization and Level 6 runtime audio-source integration tests.

This is a strong **engine core**, not yet proof of a complete professional DAW/workstation. The most important product gaps to close are:

1. A durable, non-destructive, project-backed multitrack editing model.
2. A real recording/capture pipeline with input-device selection, monitoring, latency compensation and take management.
3. A complete workstation session model, track/clip/lane graph, editing tools and persistence/recovery.
4. A coherent project asset pipeline for audio import, metadata, analysis, proxies, cache, relinking and export.
5. A production mixer workflow with sends/returns, sidechains, metering, automation modes, routing validation and mastering/export.
6. Explicit ownership and integration contracts between Level 7 and Levels 2, 6, 8, 9, 10 and 11.
7. Evidence-based cross-platform backend, format, plugin, accessibility and performance qualification.

These are product-level requirements. They should be delivered incrementally, with real code and tests, not as empty folders or UI-only controls.

## 3. Current repository structure and ownership observed

The Level 7 root CMake file currently configures these subdirectories, in this order:

| System | Current build role | Responsibility evidenced |
|---|---|---|
| `AudioAutomation/` | INTERFACE target | Frame-keyed automation lanes and bindings |
| `AudioDSP/` | INTERFACE target | Header-based PCM DSP chain |
| `VoiceManagement/` | Source/header owner | AudioEngine implementation and public engine header |
| `AudioDeviceRecovery/` | STATIC target | Device interruption and recovery monitor |
| `AudioQualityDiagnostics/` | STATIC target | PCM click/clipping/non-finite/silence diagnostics |
| `Engine/` | STATIC + SHARED targets | Public engine integration, miniaudio, C ABI, platform linkage and tests |
| `Workstation/` | INTERFACE target | Reusable workstation-facing playback-control contract |

The Level 7 root CMake explicitly describes Level 7 as the sole audio source/build ownership boundary. The `Workstation` presentation adapter is explicitly left to Level 10. The `Engine` CMake builds `GPlatformAudio`, `GPlatformAudioScripting`, and an Android shared-library target when applicable.

### 3.1 Immediate build/ownership checks

- [ ] Add a Level 7 README documenting all seven configured systems, their ownership, public targets, dependencies, build modes and test commands.
- [ ] Document the actual location of the public engine header: `VoiceManagement/include/GPlatform/Audio/AudioEngine.hpp`.
- [ ] Document the implementation source ownership: `VoiceManagement/src/Audio/AudioEngine.cpp` (referenced through the Level 7 CMake variable).
- [ ] Remove the repeated `AudioDeviceRecovery/include` entry in `Engine/CMakeLists.txt`.
- [ ] Review the relationship between `GPlatformAudio` and `GPlatformAudioScripting`: the C ABI translation unit is listed in both targets. Confirm symbol/link behavior and ensure there is one authoritative implementation with intentional static/shared linkage.
- [ ] Give `Workstation` a documented contract and real consumer. An INTERFACE target alone is not a workstation implementation.
- [ ] Ensure install/export rules include all public Level 7 headers and their transitive dependencies, with no source-tree-only include path leaking into installed consumers.
- [ ] Add CMake configure/build/install consumer tests for desktop, Android and each supported toolchain.
- [ ] Ensure the standalone audio-only configuration does not accidentally require Windows editor, renderer or Level 6 runtime targets.
- [ ] Define a dependency policy for miniaudio: pinned version, license notice, update procedure, supported backend matrix and reproducible acquisition. Do not rely on an undocumented machine-local header installation.

## 4. Audio Engine: required runtime architecture

### 4.1 Device and backend layer

**Present:** miniaudio is used as the native device/backend abstraction. CMake contains Windows, Android, Apple and Unix linkage paths; Android currently links OpenSLES.

**Required additions and verification:**

- [ ] Define a backend-neutral `IAudioDeviceBackend`-style contract owned by Level 7, without leaking platform-native types into public engine APIs.
- [ ] Separate device enumeration, device opening, stream configuration, callback delivery, clock reporting and recovery.
- [ ] Enumerate input and output devices, stable IDs, friendly names, default-device changes and channel capabilities.
- [ ] Support explicit input/output device selection and safe fallback when a selected device disappears.
- [ ] Handle sample-rate, channel-count and buffer-size negotiation; expose the actual negotiated format.
- [ ] Support configurable callback period/buffer size with documented latency and stability trade-offs.
- [ ] Distinguish device clock, engine mix clock, source clock and workstation timeline clock.
- [ ] Handle hot-plug, device invalidation, driver reset, sleep/resume, focus loss, permission denial and device-format changes.
- [ ] Make recovery state observable and deterministic. Retry with bounded exponential backoff and cancellation; never spin or block the real-time callback.
- [ ] Add explicit backend conformance tests and hardware tests that are opt-in and report the exact device/driver configuration.
- [ ] Evaluate modern platform paths (WASAPI shared/exclusive and event-driven operation on Windows; CoreAudio on Apple; AAudio as the preferred Android low-latency path with a justified fallback; ALSA/PipeWire on Linux). Do not claim a backend is supported until it passes the same conformance suite.
- [ ] Define permission and privacy behavior for microphone capture on every platform.

### 4.2 Real-time callback and thread model

The callback is a hard real-time boundary. All work must be designed around that constraint.

- [ ] Document thread ownership for device callback, engine control, decode workers, asset workers, UI, timeline renderer and scripting.
- [ ] Prohibit heap allocation/deallocation, filesystem access, blocking locks, waits, logging, exception propagation and unbounded loops in the callback.
- [ ] Use bounded lock-free or wait-free data exchange where justified; document memory ordering and producer/consumer cardinality.
- [ ] Keep callback work bounded by configured maximum frames, channels, voices and effects.
- [ ] Make queue overflow behavior explicit: reject, coalesce or defer commands, with counters and diagnostics. Never silently lose critical stop/mute/shutdown commands.
- [ ] Make DSP graph replacement safe: publish immutable prepared graphs, crossfade when required, retire old graphs off the callback and apply bounded backpressure.
- [ ] Ensure every callback-visible object has a lifetime guarantee through shutdown, device restart and concurrent control operations.
- [ ] Test shutdown racing with callback, command producers, voice release, graph publication, device recovery and callback registration.
- [ ] Test callback behavior under CPU saturation, disk stalls, decoder stalls and UI load.
- [ ] Establish glitch budgets (underruns, overruns, missed deadlines) per target profile and collect percentile data, not only averages.

### 4.3 Clock, format and sample conversion

- [ ] Define canonical internal PCM: floating-point format, channel layout, sample-rate policy and maximum channel count.
- [ ] Implement and test resampling quality, anti-aliasing, channel rematrixing and format conversion at source/device boundaries.
- [ ] Preserve source-native metadata while exposing the engine's negotiated mix format.
- [ ] Define frame-to-time conversion with integer/rational arithmetic to avoid cumulative drift.
- [ ] Use a monotonic 64-bit engine frame clock and specify wrap/overflow behavior.
- [ ] Add drift correction for independent input/output devices and external clock sources.
- [ ] Define deterministic rounding rules for frame conversion, clip boundaries, loop points and automation keys.
- [ ] Validate all sample rates, channel maps, frame counts and buffer sizes before allocation.

### 4.4 Voice lifecycle, allocation and scheduling

**Present:** voice handles/states, bounded priority requests, stealing, virtualization, pooling, concurrency rules, scheduling, looping, envelopes, ownership checks and statistics are represented in the inspected API/tests.

**Required:**

- [ ] Publish the full state machine and allowed transitions, including invalidation and decoder/device failure.
- [ ] Guarantee stable IDs with generation protection against stale-handle/ABA reuse.
- [ ] Specify ownership and thread-safety for voice handles and engine lifetime.
- [ ] Define priority policy, audibility calculation, protected voices and deterministic tie-break rules.
- [ ] Make voice stealing perceptually safe through fade-out/fade-in and click prevention.
- [ ] Preserve cursor, loop, envelope, routing and automation state through virtualization/reactivation.
- [ ] Distinguish paused, scheduled, virtualized, starved, suspended and finished states.
- [ ] Define concurrency scope semantics for source/category/group and behavior for policy changes while voices are active.
- [ ] Add category-based budgets, reserved voice pools and per-platform caps.
- [ ] Ensure admission control accounts for decoder buffers, streaming buffers, DSP state, reverb memory, spatial state and timeline buffers, not only estimated voice reservations.
- [ ] Add deterministic voice stress tests at and beyond every configured capacity.
- [ ] Define behavior for missing, corrupt, unsupported, truncated and changing source files.

### 4.5 Mixer graph and routing

**Present:** named buses, parent relationships, volume, mute/solo, routing rules, DSP per bus, ducking and master control are visible in the API.

**Required mixer capabilities:**

- [ ] Formalize a directed acyclic routing graph with cycle detection and transactional graph updates.
- [ ] Support unlimited-by-policy (bounded in practice) bus hierarchy, groups, folders and named channel strips.
- [ ] Support stereo, mono, surround and immersive channel layouts with explicit channel maps.
- [ ] Add pre-fader and post-fader sends, auxiliary returns, bus-to-bus sends and configurable send taps.
- [ ] Add sidechain inputs and sidechain routing for compressors, gates, duckers and dynamics processors.
- [ ] Define insert order, pre/post fader processing, bypass, wet/dry, latency and channel adaptation for every insert.
- [ ] Add track input monitoring, record-enable, input routing and output routing.
- [ ] Add solo-in-place, AFL/PFL solo modes, solo-safe, mute groups and exclusive groups.
- [ ] Add VCA/control groups that alter linked faders without changing underlying track automation.
- [ ] Add trim, polarity inversion, pan/balance and stereo-width controls.
- [ ] Add equal-power pan laws and configurable pan law per session.
- [ ] Add gain staging conventions and headroom warnings at track, bus and master stages.
- [ ] Make routing edits atomic and undoable; reject cycles and dangling references before publication.
- [ ] Add routing graph visualization data and machine-readable diagnostics.
- [ ] Persist bus identity independently of display names.

### 4.6 Metering and loudness

**Present:** peak/RMS and some click/clipping/non-finite/silence counters are available.

**Required professional metering:**

- [ ] Sample peak and true peak with oversampling/inter-sample peak detection.
- [ ] RMS, momentary/short-term/integrated loudness (ITU-R BS.1770 family), loudness range and loudness history.
- [ ] K-weighting and channel weighting appropriate to the selected channel layout.
- [ ] Per-channel and stereo correlation/phase meters.
- [ ] Peak hold, clip hold, reset and configurable meter ballistics.
- [ ] Crest factor, DC offset, silence detection and noise-floor estimates.
- [ ] LUFS targets and delivery presets for common distribution classes.
- [ ] Loudness normalization as an explicit render/export operation, never an invisible playback mutation.
- [ ] Meter data snapshots that do not allocate or block the callback.
- [ ] Calibration and test vectors with known expected readings.

### 4.7 DSP and effects

**Present:** fixed-capacity allocation-free DSP chain with EQ, filters, shelves, compressor, limiter, reverb, room reverb, delay, saturation, gain ramp, pan, tremolo and bit crusher. Effects can be enabled, moved and removed; tests exercise real PCM changes and graph replacement.

**Required expansion and quality work:**

- [ ] Parametric EQ with multiple bands, filter slope options, dynamic EQ and analyzer overlay data.
- [ ] High/low/band-pass and notch filters with documented topology and stability at all supported sample rates.
- [ ] Compressor with RMS/peak detection, knee, attack/release, lookahead, sidechain, auto makeup and gain-reduction metering.
- [ ] Limiter with true-peak mode, oversampling, lookahead and transparent release behavior.
- [ ] Gate/expander, de-esser, transient shaper, multiband dynamics and upward/downward compression.
- [ ] Convolution reverb, algorithmic room/hall/plate, early reflections and impulse-response asset management.
- [ ] Delay variants (tempo-synced, ping-pong, multi-tap), chorus, flanger, phaser, pitch shift and time stretch.
- [ ] Saturation, tape/tube models, distortion, bit-depth reduction and noise generators.
- [ ] Stereo tools: width, mid/side, balance, mono compatibility and phase correction.
- [ ] Loudness, spectrum, spectrogram and phase analysis as non-destructive analysis tools.
- [ ] Oversampling modes and quality/performance presets.
- [ ] Effect parameter ranges, units, default values, automation support and serialization schema.
- [ ] Per-effect latency reporting and compensation.
- [ ] Denormal handling, NaN/Inf containment, state reset and deterministic bypass.
- [ ] Preset format, version migration, factory/user preset separation and safe import.
- [ ] DSP reference tests using impulse, sine, sweep, noise, silence, multichannel and pathological inputs.
- [ ] Frequency response, phase response, THD+N, noise, latency and CPU benchmarks per effect.
- [ ] A documented plugin ABI for third-party effects (see section 10); do not load arbitrary binaries into the real-time process without isolation and validation.

## 5. Audio Workstation: production authoring and editing

The current waveform editor and automation lane are useful primitives. They do not, by themselves, provide a full multitrack workstation. The workstation must become a first-class project editor with a persistent document model.

### 5.1 Session and project model

- [ ] Create a versioned `AudioSession` document with stable session, track, clip, take, bus, send, effect, marker and automation IDs.
- [ ] Separate source media from clip instances. A clip references an asset plus source in/out frames; it does not own a duplicate PCM copy.
- [ ] Support multiple sessions per project and session templates.
- [ ] Persist sample rate, channel layout, tempo map, meter map, time display mode, routing graph, plugin state, color/labels and editor layout.
- [ ] Store relative asset references and content identity/hash, never machine-specific absolute paths as the only identity.
- [ ] Add schema versioning, migration, validation and forward-compatibility policy.
- [ ] Save atomically with backup/recovery and clear dirty-state semantics.
- [ ] Add autosave, crash recovery, session snapshots and restore preview.
- [ ] Keep audio-session history distinct from runtime playback history.
- [ ] Make session loading robust against missing media, missing plugins, corrupt state and changed sample rates.

### 5.2 Tracks and lanes

- [ ] Audio tracks, instrument/MIDI tracks, bus/aux tracks, folder tracks, VCA tracks, master track and marker/tempo tracks.
- [ ] Mono, stereo and multichannel track formats.
- [ ] Track name, color, icon, height, grouping, visibility, lock, freeze and archive.
- [ ] Record-arm, input monitoring, input selection, output routing, mute, solo, phase, pan and fader.
- [ ] Multiple takes and playlists per track.
- [ ] Comping lanes and take selection.
- [ ] Track groups with linked editing, linked selection and grouped mute/solo/record behavior.
- [ ] Track-level inserts, sends, automation and meter state.
- [ ] Track freeze/bounce with invalidation when upstream content changes.
- [ ] Track templates and reusable channel-strip presets.

### 5.3 Clips, regions and timeline editing

- [ ] Non-destructive clip placement with source offset, duration, gain, fades and time-stretch state.
- [ ] Split, trim, slip, slide, nudge, duplicate, move, ripple edit, overwrite, insert and range selection.
- [ ] Snap to grid, transient, zero crossing, markers, beats, bars, frames and sample boundaries.
- [ ] Configurable snap strength and magnetic behavior.
- [ ] Crossfades with equal-power, linear and custom curves.
- [ ] Clip gain envelopes, fades, reverse playback and time/pitch processing.
- [ ] Loop regions, cycle recording and punch-in/punch-out ranges.
- [ ] Consolidate/bounce selected regions with source provenance.
- [ ] Comping, playlists and take lanes with non-destructive source preservation.
- [ ] Group editing across multiple selected clips/tracks.
- [ ] Ripple modes scoped to track, group or whole session.
- [ ] Silence insertion/removal and gap detection.
- [ ] Transient detection and transient-aware editing.
- [ ] Zero-crossing and click-safe boundary handling.
- [ ] Time-stretch and pitch-shift quality modes with algorithm metadata.
- [ ] Clip relinking and missing-media resolution without losing edits.

### 5.4 Waveform, spectral and destructive editing

**Present:** multiresolution peak/RMS waveform data and a PCM editor with trim/delete/copy/cut/paste/reverse/fade/normalize/split and WAV16 output.

**Required:**

- [ ] Keep the current destructive editor as a source-editing tool, separate from non-destructive timeline editing.
- [ ] Add undoable destructive operations with explicit source backup and transaction boundaries.
- [ ] Add spectral selection and spectral repair workflows.
- [ ] Add noise reduction, de-click, de-crackle, de-hum, denoise and restoration tools with preview.
- [ ] Add silence detection, strip silence, normalize peak/RMS/LUFS, DC offset removal and channel swap.
- [ ] Add gain, invert polarity, channel extraction, mono/stereo conversion and channel remapping.
- [ ] Add fades with editable curves and preview.
- [ ] Add batch processing with deterministic presets and per-file reports.
- [ ] Add waveform cache invalidation based on source content hash and edit version.
- [ ] Add spectrogram generation at multiple FFT sizes/window functions and channel modes.
- [ ] Add transient/beat markers and editable region metadata.
- [ ] Support undo-safe processing of large files without loading the entire source into RAM.

### 5.5 Recording and input monitoring

This is a critical workstation capability and must be treated as a separate production pipeline, not inferred from playback support.

- [ ] Capture microphone, line input, loopback/system audio and supported multi-channel hardware inputs.
- [ ] Device and channel selection, input naming, channel mapping and input trim.
- [ ] Record-arm, input monitoring, direct/software monitoring and monitor mute.
- [ ] Recording formats, bit depth, sample rate, channel count and file-splitting policy.
- [ ] Pre-roll, post-roll, count-in, punch recording and loop recording.
- [ ] Multiple takes, take lanes, comping and safe overwrite protection.
- [ ] Input latency measurement and manual/automatic recording offset compensation.
- [ ] Round-trip latency calibration and monitoring latency display.
- [ ] Clock drift correction for long recordings and independent devices.
- [ ] Dropout detection with exact frame/time ranges and recovery markers.
- [ ] Pre-record buffer where supported.
- [ ] Record to temporary files, flush safely, finalize atomically and recover interrupted recordings.
- [ ] Never discard an unfinished recording after a crash or device disconnect.
- [ ] Permission prompts and clear microphone-active indicators.
- [ ] Input peak meters, clipping warnings, channel health and monitoring path diagnostics.
- [ ] Automated loopback recording tests and hardware qualification tests.

### 5.6 MIDI, instruments and composition

- [ ] MIDI clip/event model with note-on/off, velocity, channel, controller, pitch bend, pressure and program changes.
- [ ] Piano roll, drum editor, step sequencer and event list.
- [ ] MIDI quantize, humanize, transpose, velocity editing, note length and groove templates.
- [ ] MIDI input/output device routing and clock synchronization.
- [ ] Virtual instruments and sampler instruments with sample mapping, zones, envelopes and modulation.
- [ ] Instrument presets, state serialization and deterministic restoration.
- [ ] Tempo-synced arpeggiator, metronome and count-in.
- [ ] MIDI learn and controller mapping.
- [ ] If MIDI/instrument production is outside the first release, define it as a named roadmap boundary rather than leaving the workstation architecture unable to add it.

### 5.7 Tempo, meter and musical time

- [ ] Tempo map with tempo changes, ramps and supported time signatures.
- [ ] Musical bars/beats/ticks and sample-frame timeline display.
- [ ] Conversion between musical time, seconds, source frames, engine frames and video frames.
- [ ] Tempo-aware loops, delay, quantization and time-stretch.
- [ ] Metronome with accent patterns and count-in.
- [ ] Beat/transient analysis with user-editable results.
- [ ] Define behavior for tempo changes over already placed audio clips.

### 5.8 Editing interaction and workflow

- [ ] Tool modes: pointer, range, split, trim, slip, draw, automation, fade and spectral selection.
- [ ] Keyboard shortcuts, configurable key maps and command search.
- [ ] Multi-selection, linked selection, groups, clipboard and drag/drop.
- [ ] Context menus and precise numeric editing.
- [ ] Zoom, scroll, track height, ruler modes and follow-playhead.
- [ ] Loop playback, audition, pre-listen and solo audition.
- [ ] Non-modal background rendering with progress, cancel and retry.
- [ ] Full undo/redo for session edits, with clear transaction grouping.
- [ ] Accessible controls, keyboard navigation, screen-reader names and scalable UI.
- [ ] Workspace layouts for recording, editing, mixing, mastering and sound design.

## 6. Mixing, automation and mastering

### 6.1 Professional channel strip

- [ ] Input trim, polarity, high-pass/low-pass filters, inserts, sends, gate, EQ, dynamics, fader, pan, meter and output.
- [ ] Pre/post-fader sends and independent send pan/level.
- [ ] Sidechain source selection and sidechain filtering.
- [ ] Plugin delay compensation across inserts, buses and parallel paths.
- [ ] Latency-aware routing with feedback loop prevention.
- [ ] Channel-strip presets and track templates.
- [ ] Gain-reduction, spectrum and loudness overlays.
- [ ] VCA and control groups.
- [ ] Snapshot/scenes for alternate mix states.
- [ ] Mix recall and A/B comparison.

### 6.2 Automation

**Present:** frame-keyed linear lanes and playback evaluation for bus volume, DSP effect parameters, audio sources and voices.

**Required:**

- [ ] Automation modes: Read, Touch, Latch, Write, Trim and Off.
- [ ] Curves: linear, stepped, bezier, exponential/logarithmic and custom.
- [ ] Editable breakpoints, tangent handles, range selection, copy/paste and scaling.
- [ ] Parameter discovery and stable binding IDs that survive rename/reorder.
- [ ] Automation for fader, pan, sends, mute, bypass, plugin parameters, clip gain, tempo and spatial properties.
- [ ] Sample-accurate or block-interpolated execution with documented precision.
- [ ] Conflict arbitration between automation, UI gestures, MIDI control, scripts and runtime/gameplay commands.
- [ ] Read-only automation playback snapshots and deterministic offline evaluation.
- [ ] Lane versioning, validation and migration.
- [ ] Automation write capture must not allocate or serialize on the real-time callback.
- [ ] Test interpolation, discontinuities, parameter bounds, deleted targets, reordered effects and session reload.

### 6.3 Mastering and delivery

- [ ] Dedicated mastering chain and reference-track workflow.
- [ ] Loudness, true-peak, phase, stereo and spectrum analysis.
- [ ] Limiting, EQ, compression, saturation, stereo control and dither.
- [ ] Dither only when reducing bit depth, with selectable noise-shaping profiles.
- [ ] Export presets with codec, container, sample rate, bit depth, channel layout and metadata.
- [ ] Loudness target and true-peak ceiling validation.
- [ ] Real-time and offline export with identical graph semantics where required.
- [ ] Offline rendering must be deterministic for a fixed session, source set, plugin versions and render profile.
- [ ] Render stems, selected tracks, buses, master, regions and multichannel outputs.
- [ ] Export cue sheets/markers and metadata.
- [ ] Export reports containing source revision, session revision, render settings, warnings and output hashes.
- [ ] Verify output by reopening/decoding it and checking duration, channels, sample rate, peak, loudness and corruption.
- [ ] Safe overwrite policy, temporary output and atomic finalization.

## 7. Spatial and interactive audio for games

**Present:** source/listener transforms, multiple listeners, Doppler, distance suspension, acoustic zones, geometry occlusion, bus acoustic environments and scene AudioSource serialization/runtime tests.

**Required game-audio features:**

- [ ] Explicit 2D, 2.5D and 3D source modes.
- [ ] Attenuation curves (linear, inverse, exponential and custom) with validated min/max distance.
- [ ] Cone direction, inner/outer cone gain and cone filtering.
- [ ] Per-source rolloff, spread, directivity and stereo/ambisonic source handling.
- [ ] Listener selection policy for split-screen/multi-listener scenarios.
- [ ] Occlusion and obstruction separated; frequency-dependent transmission and smoothing.
- [ ] Reverb sends derived from acoustic zones and room transitions.
- [ ] Geometry acceleration structure supplied by Level 5/3 through a stable snapshot contract; Level 7 must not own scene geometry.
- [ ] Acoustic material properties supplied by scene/content data, with absorption/transmission validation.
- [ ] Portal/room connectivity for large indoor environments.
- [ ] Dynamic obstruction updates with bounded query budget and stale-result handling.
- [ ] Voice prioritization by audibility, gameplay importance and user-defined priority.
- [ ] Distance-based virtualization preserving playback cursor and DSP/envelope state.
- [ ] Randomized sound variation, pitch/volume ranges, cooldowns and deterministic seeds.
- [ ] Sound event definitions and parameter/state-driven music transitions.
- [ ] Adaptive music layers/stems, transition quantization and beat/bar synchronization.
- [ ] Dialogue priority, ducking, subtitle/event synchronization and localization hooks.
- [ ] Accessibility mix controls: dialogue boost, reduced bass, reduced dynamic range and independent music/SFX/ambience/dialogue controls.
- [ ] Runtime controls must be data-driven and not require direct engine calls from gameplay scripts for every sound.

## 8. Project, asset and content pipeline (Level 2 integration)

Level 2 owns project files, asset identity, import, metadata, dependency resolution, cooking and export. Level 7 owns audio runtime semantics and audio-specific decoding/processing contracts. Neither level should duplicate the other's registry or persistence engine.

### 8.1 Import and asset identity

- [ ] Register audio assets with stable GUIDs and content hashes.
- [ ] Preserve original source file and provenance; generated files are derived artifacts.
- [ ] Extract metadata: duration, sample rate, bit depth, channels, codec, bitrate, tags, artwork and embedded cues where applicable.
- [ ] Validate headers, truncated files, malformed chunks, oversized metadata and decompression limits.
- [ ] Detect duplicates by content hash, not filename.
- [ ] Support missing-file relink, rename/move tracking and case-sensitive path behavior.
- [ ] Add import profiles for game audio, music production, dialogue, ambience and reference media.
- [ ] Generate waveform peaks, loudness analysis, thumbnails/artwork and preview proxies asynchronously.
- [ ] Store analysis version and source hash so stale results are invalidated.
- [ ] Add safe format transcoding and batch import with cancellation and per-file diagnostics.
- [ ] Preserve metadata and cue/loop markers across supported conversions.
- [ ] Track rights/license/source attribution metadata where the project workflow requires it.

### 8.2 Asset formats

Create a documented compatibility matrix, not an unbounded promise. Evaluate and test at minimum:

- PCM WAV/BWF, AIFF, FLAC and raw PCM.
- MP3, AAC/M4A, Ogg Vorbis and Opus.
- Broadcast metadata, embedded artwork, cue points and loop metadata.
- Multichannel PCM and supported surround channel layouts.
- MIDI files and supported instrument/sample formats if composition is in scope.
- Compressed game-runtime formats selected for each target platform.

For each format record: decode support, encode support, streaming support, metadata support, multichannel support, licensing/patent considerations, platform availability and test fixtures. The engine's miniaudio capability must not be confused with a complete professional import/export format matrix.

### 8.3 Cooking, caching and packaging

- [ ] Add audio-specific cook profiles per target platform.
- [ ] Choose decoded vs streamed assets based on duration, memory, latency and concurrency.
- [ ] Support sample-rate conversion, channel downmix/upmix, loudness normalization and codec encoding as explicit reproducible cook steps.
- [ ] Generate loop-aware streaming chunks and seek tables where the codec supports them.
- [ ] Build a content-addressed derived cache with quotas, eviction and invalidation.
- [ ] Store dependencies for sound events, playlists, impulse responses, plugins, presets and session media.
- [ ] Build dependency closure for game packages and video/audio deliverables.
- [ ] Verify all referenced assets before package/export.
- [ ] Never package editor-only waveforms, caches or temporary recordings unless explicitly requested.
- [ ] Preserve original files and avoid destructive transcoding of source assets.

## 9. Cross-level integration contracts

| Level | Owner responsibility | Audio integration required |
|---|---|---|
| **1 — Foundation** | Memory, jobs, events, diagnostics, tracing, configuration | Bounded worker scheduling, allocator contracts, event delivery, telemetry and shutdown ordering. Real-time callback must not depend on general-purpose blocking services. |
| **2 — Project & Asset Content Management** | Asset registry, import, metadata, references, cooking, project persistence | Audio asset type, importers, metadata extraction, derived waveform/analysis cache, dependency closure, relink and target-specific cooking. |
| **3 — World & Scenes** | Scene/entity/component ownership and transforms | Serialize AudioSource components and provide immutable transform/listener snapshots. Level 7 consumes snapshots; it does not own ECS or scene persistence. |
| **4 — 3D Content Creation** | Content authoring and acoustic material authoring if introduced | Author acoustic material/zone metadata through Level 4/3 data contracts; no duplicate runtime audio material registry. |
| **5 — Rendering & 3D Engine** | Render backend, scene visibility and geometry | Publish stable geometry/acoustic query data or a bounded occlusion adapter; audio must not reach into renderer-private objects. |
| **6 — Game Runtime & Execution** | Runtime lifecycle, game session, frame/update orchestration | Own audio engine lifecycle integration, pause/resume policy, frame snapshots, game events, runtime audio components and deterministic shutdown. Level 7 remains the audio implementation owner. |
| **7 — Audio** | Audio engine, DSP, workstation domain contracts | Own all audio runtime and audio-domain public interfaces, audio session model contracts, recording/mixing/render semantics and audio diagnostics. |
| **8 — Video Editing Studio** | Video timeline, clip model, video render/export | Share timeline clock and synchronization contracts; video owns video clips/rendering, Level 7 owns audio processing and audio clips' audio-domain data. |
| **9 — Screen Recording & Content Creation** | Capture session and screen/video sources | Route captured system/microphone audio through explicit capture sources into a recording session; timestamp and preserve sync metadata. |
| **10 — Studio UI/UX** | Editor windows, panels, interaction, layouts | Own waveform/timeline/mixer presentation, transport UI, device-selection UI and workstation interaction adapters. It consumes Level 7 contracts and must not reimplement the audio engine. |
| **11 — Commands & Automation** | Command execution, permissions, workflow history | Expose validated commands for import, edit, mix, render and export; permission checks and audit records remain in Level 11. Audio callback never executes commands. |

### 9.1 Level 6 runtime lifecycle contract

- [ ] Initialize audio only after required Foundation services and project/runtime configuration are available.
- [ ] Define dedicated policies for editor preview, game preview, standalone runtime, headless tests and offline rendering.
- [ ] Pause/duck/continue behavior must be explicit for focus loss, application suspend, scene transition, game pause and background execution.
- [ ] On shutdown, stop accepting commands, detach callbacks, stop device/recovery workers, drain or cancel queues, release voices/decoders, retire DSP graphs and close the device in a documented order.
- [ ] Avoid tying audio processing to variable frame rate. Audio rendering follows device callback/clock; game state is transferred through bounded snapshots/commands.
- [ ] Add lifecycle tests for repeated start/stop, failed initialization, partial startup and device loss during shutdown.

### 9.2 Level 8/9 synchronization contract

- [ ] Define one shared rational timeline timebase and explicit conversion to audio sample frames and video frame timestamps.
- [ ] Preserve source timestamps, presentation timestamps, capture timestamps and discontinuity markers.
- [ ] Support audio sample-accurate trim while video edits remain frame-accurate.
- [ ] Define sync policy for variable-frame-rate video, dropped frames, resampling, speed changes and time-stretch.
- [ ] Support linked A/V clips, unlink/relink, grouped move/trim and sync-lock.
- [ ] Add drift tests over long durations and after seek, pause/resume, speed changes and device restart.
- [ ] Capture system audio and microphone as separate sources so post-recording mixing remains possible.
- [ ] Make Level 8 timeline offline rendering consume Level 7 audio render interfaces instead of maintaining a second audio DSP implementation.

## 10. Plugin and extensibility architecture

A professional workstation requires a deliberate extension strategy. This must be a separate, versioned contract.

- [ ] Decide supported plugin standards and platforms (for example VST3; evaluate CLAP; evaluate AU on Apple and AAX only if licensing/business requirements justify it).
- [ ] Document that plugin standards have separate SDK/license/distribution requirements.
- [ ] Define plugin discovery, scan isolation, architecture matching, signing/trust and quarantine behavior.
- [ ] Run plugin scanning out of process so a crashing or hanging plugin cannot hang Studio startup.
- [ ] Define an ABI with versioning, capability negotiation, parameter metadata, bus layouts, latency, state serialization and error reporting.
- [ ] Define real-time safe process contract and prohibit UI/filesystem/network work in the audio callback.
- [ ] Support plugin sandboxing or process isolation for unstable/untrusted plugins.
- [ ] Add plugin delay compensation and sidechain/multibus support.
- [ ] Preserve missing-plugin placeholders and bypass state without destroying session data.
- [ ] Store plugin identity/version/vendor/format and state blob with bounded size and migration rules.
- [ ] Add plugin crash recovery and session reopen tests.
- [ ] Define a native GPlatform effect plugin API separately from external commercial plugin formats.

## 11. Persistence, undo/redo and data safety

**Present:** playback history/state snapshots and a session-scoped audio undo manager are visible. The undo manager explicitly does not persist executable lambdas across process restarts; the editor is expected to serialize project data.

**Required:**

- [ ] Distinguish playback resume history, editor command history, session document state and recording recovery data.
- [ ] Persist session edits as versioned data/operations, not serialized executable lambdas.
- [ ] Integrate with the project's transaction/journal system where appropriate, without creating a competing project-wide journal.
- [ ] Ensure every edit either commits fully or leaves the prior state intact.
- [ ] Make undo/redo transactional for multi-object operations (split/move/group, routing edits, plugin replacement, destructive processing).
- [ ] Store large PCM edits as bounded chunks/deltas or immutable derived assets, not unbounded full-buffer copies.
- [ ] Define memory and disk quotas for undo, autosave, waveform cache, temporary renders and recordings.
- [ ] Provide crash recovery for active recording, session save, offline render and import.
- [ ] Add checksum and schema validation for persisted PCM/session metadata.
- [ ] Never silently discard unsaved work when history limits are reached; clearly report when an operation cannot be undone.
- [ ] Add fault-injection tests for disk-full, permission errors, process termination, corrupted session, interrupted rename and partial write.

## 12. Performance, scalability and resource budgets

- [ ] Define reference project sizes: tracks, clips, simultaneous voices, buses, effects, plugin count, source duration, sample rate and channel layout.
- [ ] Benchmark callback cost at 64/128/256/512 frame periods and target sample rates.
- [ ] Measure p50/p95/p99/max callback time, underruns, queue depth, CPU, memory and disk throughput.
- [ ] Measure decode worker saturation and streaming buffer starvation.
- [ ] Implement bounded priority scheduling for decode, waveform generation, analysis, freeze/bounce and export.
- [ ] Keep UI waveform rendering on precomputed multiresolution peaks, not by scanning full PCM on every repaint.
- [ ] Cache spectrograms and analysis results with source-hash invalidation.
- [ ] Stream large files and avoid requiring full decoded PCM in memory for ordinary editing/playback.
- [ ] Add per-session, per-track and global budgets for voices, effects, plugin instances, memory, disk cache and render jobs.
- [ ] Add graceful degradation policies (lower analysis quality, defer noncritical jobs, virtualize inaudible voices) without compromising recording integrity.
- [ ] Test long-running sessions and memory/resource stability over hours, not only short unit tests.
- [ ] Establish thermal and battery budgets for mobile game runtime and Android capture/playback.

## 13. Security, privacy and robustness

- [ ] Treat imported media and metadata as untrusted input.
- [ ] Bound file sizes, duration, channel count, sample rate, chunk counts, metadata lengths and decompressed output.
- [ ] Fuzz parsers/decoders and malformed WAV/AIFF/FLAC/MP3/Ogg/Opus/container inputs.
- [ ] Prevent path traversal, symlink escapes and unsafe temporary-file names during import/export.
- [ ] Never load untrusted plugins in-process without an explicit trust policy and isolation strategy.
- [ ] Do not transmit microphone/audio content or telemetry without explicit user consent.
- [ ] Show a visible recording/microphone-active state and clear permissions.
- [ ] Sanitize logs so private paths and audio metadata are not leaked unnecessarily.
- [ ] Validate C ABI pointers, lengths, nullability, enum values, string encoding and buffer capacities.
- [ ] Define error categories and stable machine-readable error codes; do not rely solely on free-form strings.
- [ ] Add fuzzing, sanitizers, race tests and malformed-state tests.
- [ ] Define licensing compliance for codecs, plugin SDKs, impulse responses and bundled presets.

## 14. Diagnostics and observability

- [ ] Unified audio diagnostics panel: device, backend, sample rate, channels, buffer period, latency, callback load, underruns and recovery state.
- [ ] Per-voice diagnostics: source, state, priority, audibility, cursor, decoder status and memory reservation.
- [ ] Mixer graph diagnostics: routing, cycles, sends, sidechains, bus latency and active DSP.
- [ ] Per-effect CPU and latency metrics.
- [ ] Per-track/bus/master peak, true peak, RMS and loudness meters.
- [ ] Recording diagnostics: input level, clipping, dropouts, drift, disk throughput and recovery file status.
- [ ] Streaming diagnostics: buffer occupancy, decode latency, starvation and cache hit/miss.
- [ ] Structured event codes with timestamps in engine frames and wall-clock time.
- [ ] Export/import reports with reproducible settings and source hashes.
- [ ] Diagnostic snapshots that can be attached to bug reports without including raw user audio by default.
- [ ] Counters must be thread-safe, bounded and cheap; aggregation/formatting belongs off the callback.

## 15. Testing and acceptance strategy

Existing tests are a useful base: standalone/no-device playback, PCM output, voice state/ownership, queues, scheduling, gapless transitions, concurrency, memory admission, spatial behavior, automation, playback snapshots/history, waveform editing, DSP processing, device interruption and quality diagnostics are represented in the inspected test sources.

The test suite must be expanded into layers:

### 15.1 Unit tests

- [ ] Every DSP effect: impulse response, frequency response, stability, clipping, denormals, NaN/Inf and reset.
- [ ] Mixer graph: hierarchy, sends, sidechains, mute/solo, cycle rejection and transactional replacement.
- [ ] Automation: every curve, parameter type, mode and invalid target.
- [ ] Session model: serialization, migration, identity, references and validation.
- [ ] Timeline: frame conversion, clip edits, crossfades, snap, tempo map and edge boundaries.
- [ ] Recording: file finalization, interrupted writes, channel mapping and dropout markers.
- [ ] Import/export: format fixtures, malformed files, metadata, multichannel and round-trip checks.
- [ ] Metering: known calibrated test vectors and loudness conformance.
- [ ] Plugin host: scan failure, missing plugin, crash isolation, state corruption and latency reporting.

### 15.2 Integration tests

- [ ] Project creation → import audio → edit session → save → close → reopen → render.
- [ ] Asset rename/move → relink → session remains intact.
- [ ] Record → take selection → comp → mix → export.
- [ ] Scene AudioSource → Level 6 runtime → Level 7 playback → device loss/recovery.
- [ ] Spatial audio consumes scene/listener snapshots without accessing ECS internals.
- [ ] Level 8 linked A/V timeline → seek/edit/render with sync verification.
- [ ] Level 9 system/microphone capture → Level 8 edit → Level 7 mix/export.
- [ ] Level 10 editor UI invokes domain commands and displays real engine state.
- [ ] Level 11 command/permission/history integration for destructive and export operations.

### 15.3 Real-time and stress tests

- [ ] Prove zero allocations and zero deallocations in callback under every supported graph configuration.
- [ ] Run concurrent command producers while rendering and while devices restart.
- [ ] Stress maximum voices, buses, effects, automation lanes, tracks and streaming decoders.
- [ ] Stress queue saturation and verify explicit rejection/deferral behavior.
- [ ] Run long-duration playback/recording and verify no drift, leaks or unbounded memory growth.
- [ ] Inject disk stalls, decoder errors, device loss, CPU contention and shutdown races.
- [ ] Measure p99 callback budget and glitch counts on reference hardware.

### 15.4 Platform and compatibility matrix

- [ ] Windows x64: device enumeration, shared/exclusive modes where supported, hot-plug, loopback and recording.
- [ ] Android arm64: low-latency output/input, lifecycle suspension, permission handling, 16 KB page compatibility and battery/thermal behavior.
- [ ] Apple platforms: CoreAudio device changes, input permissions and native channel layouts if officially supported.
- [ ] Linux: supported ALSA/PipeWire configuration and device lifecycle if officially supported.
- [ ] Headless/offline mode: deterministic render with no physical device.
- [ ] Every platform uses the same behavioral conformance tests; platform-specific tests supplement rather than replace them.

## 16. Prioritized implementation roadmap

This order addresses architecture and data safety before adding large numbers of effects or UI panels.

### P0 — Correctness and architecture contracts

- [ ] Publish Level 7 README and system ownership/dependency map.
- [ ] Resolve build-target duplication and install/export correctness.
- [ ] Formalize callback/thread/lifecycle/clock contracts.
- [ ] Define the versioned AudioSession and asset-reference contracts.
- [ ] Define Level 6 lifecycle and Level 8 timeline synchronization contracts.
- [ ] Define recording architecture and device input backend requirements.
- [ ] Add build/install/ABI conformance tests.

### P1 — Workstation data foundation

- [ ] Implement persistent AudioSession, tracks, clips, buses, sends, markers and automation.
- [ ] Implement non-destructive clip editing and transactional undo/redo.
- [ ] Integrate Level 2 asset IDs, metadata, relinking and waveform cache.
- [ ] Add autosave, crash recovery and recording recovery.
- [ ] Add timeline clock and tempo/meter map.

### P2 — Recording and editing workflow

- [ ] Implement input device enumeration/capture and monitoring.
- [ ] Implement latency measurement/compensation and dropout detection.
- [ ] Implement take lanes, punch/loop recording and comping.
- [ ] Complete core clip edit operations, crossfades, fades and slip/slide/ripple modes.
- [ ] Add spectral analysis and safe destructive processing.

### P3 — Professional mixer and automation

- [ ] Complete sends/returns, sidechains, channel strips, VCA and solo modes.
- [ ] Add automation modes and curve types.
- [ ] Add true-peak/loudness/phase metering.
- [ ] Add latency reporting and plugin delay compensation.
- [ ] Add mix snapshots and reference workflow.

### P4 — Mastering, extensibility and production delivery

- [ ] Complete mastering chain, dither and loudness validation.
- [ ] Implement offline stem/region/master rendering and export verification.
- [ ] Decide and implement plugin ABI/host strategy.
- [ ] Add presets, batch processing and reusable templates.
- [ ] Complete codec/format compatibility and licensing matrix.

### P5 — Platform qualification and advanced audio

- [ ] Qualify Android low-latency backend and input capture.
- [ ] Qualify Apple/Linux backends if in product scope.
- [ ] Add advanced spatial/room/portal acoustics and adaptive music.
- [ ] Add advanced restoration, time-stretch, pitch and spectral tools.
- [ ] Run long-duration, hardware, performance and recovery qualification.

## 17. Definition of done

A capability is not complete because a class, header, UI panel or CMake target exists. Each feature is complete only when all applicable criteria are met:

1. A clear owning system and documented public contract exist.
2. The implementation performs the real operation on real audio/session data.
3. Invalid input, capacity exhaustion, device loss and failure paths are handled.
4. Threading and real-time constraints are respected.
5. Persistence, undo/redo and recovery are implemented where the operation changes project data.
6. Diagnostics expose meaningful state and actionable errors.
7. Unit and integration tests verify both success and failure paths.
8. Performance is measured against a stated budget.
9. Build, install and supported-platform behavior are verified.
10. Cross-level consumers use the owning public API rather than copied or private implementation details.

## 18. Source files inspected for this baseline

The following repository files were directly inspected on `main` and informed the present/partial findings:

- `CMakeLists.txt`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/CMakeLists.txt`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioAutomation/CMakeLists.txt`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioAutomation/include/GPlatform/Audio/AudioAutomation.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioDSP/CMakeLists.txt`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioDSP/include/GPlatform/AudioDSP/AudioDspChain.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/CMakeLists.txt`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include/GPlatform/Audio/AudioEngine.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioDeviceRecovery/CMakeLists.txt`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioDeviceRecovery/include/GPlatform/Audio/AudioDeviceRecovery.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioDeviceRecovery/src/AudioDeviceRecovery.cpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioQualityDiagnostics/CMakeLists.txt`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioQualityDiagnostics/include/GPlatform/Audio/AudioQualityDiagnostics.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/CMakeLists.txt`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/AudioPlaybackC.h`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/AudioWaveform.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/AudioWaveformEditor.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/AudioUndoRedo.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/AudioPlaybackQueue.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Audio/AudioStandaloneTests.cpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Integration/AudioTests.cpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Integration/AudioSceneTests.cpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/tests/Integration/RuntimeAudioSourceTests.cpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/CMakeTests/CMakeLists.txt`
- `Levels/Level_8_Video_Editing_Studio/AudioVideoSynchronization/CMakeLists.txt`
- `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/CMakeLists.txt`

**Audit boundary:** this baseline is grounded in the files above and the repository root README/build graph. A follow-up implementation audit should enumerate every file under Level 7 and the relevant Level 2/3/5/6/8/9/10/11 consumers, then map each checklist item to exact source path, defect/evidence, implementation change and test. Items marked missing/not evidenced must not be declared absent until that exhaustive tree-level pass is complete.
