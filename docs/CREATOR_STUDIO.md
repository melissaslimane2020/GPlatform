# GPlatform Creator Studio

## Current implementation boundary

The first integrated milestone provides a native Windows desktop screen recorder:

- A separate Creator Studio tool window, opened from Window > Creator Studio.
- Primary-display capture using Win32 GDI capture APIs.
- H.264 MP4 encoding through Windows Media Foundation Sink Writer.
- 30 FPS and 60 FPS capture presets.
- Output dimensions based on the primary display, rounded down to even dimensions for H.264 compatibility.
- A dedicated worker thread so capture and encoding do not execute on the editor message loop.
- Start/stop lifecycle, frame counter, output path and visible initialization/encoding errors.
- Explicit finalization of the MP4 sink writer when recording stops.

## Current limitations — not yet implemented

This milestone is not the complete video-production suite. It does not yet provide:

- System-audio or microphone capture.
- Window/region selection or multi-monitor selection.
- Desktop Duplication / Windows Graphics Capture GPU capture.
- Timeline editing, multi-track composition, effects, transitions or color grading.
- Project media-bin integration, proxy media or autosave/recovery for editing projects.
- Scene-event/replay capture or camera re-authoring.
- AI-assisted editing.
- Social-platform templates or multi-profile export.
- Android support.

The recorder currently captures the primary display as a video-only MP4. The selected dimensions and frame rate are requested encoder settings; actual sustained capture performance depends on the machine and must be measured on Windows hardware.

## Build integration

The editor target links Windows Media Foundation libraries (mfplat, mfreadwrite, mfuuid). The rest of the engine and the standalone audio-only build remain independent of the Creator Studio recorder.

## Next milestones

1. Add capture-source selection and WASAPI audio capture with timestamp synchronization.
2. Add a media library and versioned non-destructive editing project format.
3. Add a real multi-track timeline and preview/render pipeline.
4. Add export profiles, audio processing and compositing.
5. Add the GPlatform event/scene capture bridge.
6. Evaluate Android-specific capture and editing architecture separately.


## Multi-track timeline foundation (initial engine milestone)

The repository now contains a control-thread timeline editing model in
`include/GPlatform/Timeline/TimelineEngine.hpp`. It uses 100-nanosecond
timeline ticks and rational frame-rate numerators/denominators, including
fractional rates such as 30000/1001. The model currently provides:

- Stable GUID identities for timelines, tracks and clips.
- Multiple typed tracks with ordering, visibility/enabled state, lock, audio
  mute/solo, volume and pan properties.
- Asset-referenced clips with source in/out, timeline start and playback rate.
- Add/remove/rename/reorder track operations; add/remove/move/trim/split clips.
- Clip-local automation lanes with constant, linear and eased interpolation.
- Time-position evaluation of active clips with visual layer ordering and audio
  mute/solo filtering.
- Snapshot-based undo/redo for control-thread edits and validation before publish.
- A dedicated CTest target covering rational frame rates, multi-track evaluation,
  clip splitting, automation, lock behavior and undo/redo.

This is a foundational editing model only. It is **not yet an integrated
production timeline editor**. It does not currently provide media decoder
instances, synchronized audio/video output, a compositing preview, waveform/thumbnail
rendering in timeline lanes, a native timeline UI, project serialization/migration,
drag-and-drop integration with Content Browser, or timeline-driven export. Existing audio preview APIs are
single-source preview controls and are not represented as multi-track timeline
playback. These capabilities must not be reported as implemented until their
runtime consumers and end-to-end tests exist.

The new test target is registered in CMake but has not been built or executed
as part of this change.


## Master playback clock foundation

`include/GPlatform/Timeline/PlaybackController.hpp` adds a monotonic
`std::chrono::steady_clock` transport controller above `TimelineEngine`.
It supports Play, Pause, Stop, Seek, playback-rate changes (0.05x–8x), loop
playback, deterministic clock advancement for tests, frame-index calculation
from the timeline's rational frame rate, and per-update active-clip evaluation.
The transient playhead update path deliberately bypasses edit undo history.

This is the shared timeline clock/scheduling foundation, not yet a complete
media playback pipeline. It does not decode video or audio, drive the audio
device clock, submit PCM to `AudioEngine`, schedule decoded video frames,
compose D3D11 preview layers, or export media. Existing `AudioEngine`
`ReadPcmFrames` is restricted to its no-device/offline mode and takes an
internal mutex; it is not a real-time multi-track mixer interface. The current
`D3D11Viewport` renders scene/model assets and exposes no decoded-frame
submission API. Those interfaces must be implemented before claiming synchronized
playback output. A new `GPlatform.PlaybackController` CTest target has been
registered but has not yet been built or executed.


## Media Foundation decoder pipeline (initial runtime milestone)

`include/GPlatform/Media/MediaFoundationDecoder.hpp` and
`src/Media/MediaFoundationDecoder.cpp` add an asynchronous source-reader
pipeline. Each decoder instance owns a dedicated worker thread and source reader;
separate instances can decode audio and video concurrently, including multiple
instances of the same media file. The worker initializes COM in MTA mode,
starts Media Foundation, selects and validates the requested stream, negotiates
RGB32 output for video or interleaved float32 PCM for audio, and publishes
bounded decoded-sample queues.

Each `DecodedSample` carries its original Media Foundation presentation
timestamp and duration in 100-nanosecond units. Video samples expose dimensions
and row stride; audio samples expose sample rate, channel count and float sample
width. `Seek` clears stale queued samples and schedules a source-reader seek.
`TryGetSampleForTime` is deliberately restricted to video streams: it selects
the newest decoded frame whose PTS is not later than a supplied source timestamp,
retaining a future frame for a later clock update. This is the frame-selection
seam for `ActiveClip::sourcePosition` from `PlaybackController`. Audio samples
remain in timestamp order through `TryPopSample`; an audio mixer must consume all
PCM blocks and align/resample them against the device clock rather than dropping
older blocks as a video renderer does. A complete per-clip decoder scheduler and
device clock correction are still outstanding. `TryGetVideoFrameForClip` accepts
an evaluated video `ActiveClip` and uses its `sourcePosition` as the clock target;
`TryPopAudioBlockForClip` accepts an evaluated audio clip while preserving ordered
PCM blocks and their PTS for the downstream mixer.

`GPlatform.MediaFoundationDecoder` is registered as an integration test.
It creates a real PCM WAV fixture, opens two independent decoder workers, verifies
float PCM output and timestamps, requests a seek, and checks clock-based sample
selection. The test target is registered but has **not** been built or run in
this environment. A real compressed-video fixture/codec test is not yet present.

Remaining work: per-active-clip decoder ownership and lifecycle, buffering policy
and underrun recovery, video frame scheduling/drop policy tied to the master clock,
resampling/channel mapping and a real-time PCM mixer feeding the audio device,
D3D11 decoded-frame texture upload/compositing, and end-to-end tests with two video
clips and two audio tracks. The decoder milestone alone does not constitute a
complete synchronized playback engine.


## Timeline playback scheduler, audio mixer and video preview

The timeline playback path now has a control-thread `TimelinePlaybackScheduler` that
resolves each active audio/video clip to its asset path, opens a dedicated Media
Foundation decoder, seeks on source discontinuities, and closes decoder instances
when clips leave the active snapshot. Audio PCM is mapped from source PTS back to
timeline PTS and linearly resampled for clip playback-rate changes before being
published to the mixer.

`TimelineAudioMixer` owns fixed-capacity per-source SPSC queues and fixed PCM
blocks. Its render path performs no heap allocation and takes no mutex; it applies
per-block equal-power pan and gain, sums concurrent sources, sanitizes non-finite
samples, and reports uncovered/underrun frames, invalid blocks, and queue-full backpressure events.
The mixer exposes a device-frame-to-timeline clock mapper with explicit re-anchoring
and bounded drift correction. Connect it to the audio engine with
`AudioEngine::SetTimelinePcmCallback(&TimelineAudioMixer::AudioEngineCallback, &mixer)`;
the callback receives the monotonically increasing device-frame position.

The miniaudio graph now contains a dedicated external PCM source node routed into
the Master bus. Callback replacement/clearing is performed on a control thread and
waits for in-flight readers before the caller may release its context. Device-frame
position is available through `GetTimelineDeviceFramePosition()`.

`D3D11VideoFramePresenter` uploads decoded RGB32 frames into a D3D11 shader
resource and draws a full-screen preview pass. `D3D11Viewport::SetVideoPreviewFrame`
accepts a shared decoded frame; the upload is deferred to the viewport render thread,
then composited before editor overlays. The preview presenter currently expects
positive RGB32 row stride and a two-channel 48 kHz audio mixer is the default
scheduler configuration; callers must configure the scheduler to match the actual
AudioEngine device format.

The registered `GPlatform.TimelineAudioMixer` test exercises simultaneous sources,
pan separation, device-clock mapping and underrun accounting. The
`GPlatform.TimelinePlaybackIntegration` test generates two audio fixtures and an
H.264 MP4 fixture, opens two video clip decoders plus two audio track decoders,
checks video frame delivery, pumps both audio tracks into the mixer, and verifies
audible mixed output. It returns CTest skip code 77 only when the host cannot
provide an H.264 Media Foundation sink-writer encoder.

A Windows/MSVC build and CTest run are still required to verify the new graph node,
Media Foundation fixture generation, D3D11 shader creation, and runtime rendering
on the target machine. No workflow is run by this change.

`TimelineAudioOutputBridge` installs the mixer callback into `AudioEngine`, tracks
`PlaybackSnapshot` transport state and playback rate, pauses callback consumption,
and flushes stale PCM on seek/loop discontinuities before re-anchoring the device
clock. Call `Synchronize(snapshot)` from the playback update loop before pumping
newly decoded audio; detach the bridge before destroying the mixer or audio engine.
The control thread must serialize bridge synchronization/flush with scheduler PCM
submission so the SPSC producer is never concurrent with a queue reset.


## Unified timeline playback runtime

`TimelinePlaybackRuntime` is the editor-side orchestration entry point for playback. It resolves audio/video `assetId` values through the project's `AssetRegistry`, validates that resolved paths remain inside the project root, owns the decoder scheduler, synchronizes the audio device clock, pumps decoded PCM, and hands decoded video frames to `D3D11Viewport`.

The audio engine must already be initialized with the same sample rate and stereo channel layout supplied to `TimelinePlaybackRuntimeConfig`. The mixer, asset registry, project root, audio engine, and viewport are externally owned and must outlive the runtime.

Typical control-thread integration:

```cpp
GPlatform::Audio::AudioEngine audioEngine;
GPlatform::Audio::AudioEngineConfig audioConfig;
audioConfig.sampleRate = 48000;
audioConfig.channels = 2;
if (!audioEngine.Initialize(audioConfig))
    return;

// The registry must already have been scanned for this project.
GPlatform::Audio::TimelineAudioMixer mixer;
GPlatform::Timeline::TimelinePlaybackRuntime playback(
    timeline, assetRegistry, projectRoot, audioEngine, mixer, viewport);

if (playback.Initialize() && playback.Play())
{
    // Call once per editor/application update tick on the construction thread.
    const auto status = playback.Update();
    // Inspect status.error, status.schedulerReady, and decoder/submit counters.
}

// Before destroying the viewport, call DetachViewport().
// Before shutting down the audio engine or destroying the mixer, call Shutdown().
playback.DetachViewport();
playback.Shutdown();
audioEngine.Shutdown();
```

`Update()` performs the ordered scheduler update, audio-bridge synchronization, audio pumping, and video-frame handoff. On terminal playback states it first quiesces the audio callback before the scheduler retires mixer source handles; this extra teardown barrier prevents a callback from observing a released source. All runtime control/update calls are confined to the construction thread. The real-time audio callback remains owned by `AudioEngine` and consumes only the mixer's preallocated callback path.

`GPlatform.TimelinePlaybackIntegration` additionally exercises the runtime against indexed WAV/MP4 fixtures and verifies that it submits both PCM blocks and decoded video frames to the viewport handoff. It requires a Windows Media Foundation H.264 encoder; CTest reports a skip (return code 77) when that encoder is unavailable.


## Editor Timeline workflow

The Windows editor exposes a top-level **Timeline** menu and a modeless **Show Timeline Panel** window. The panel contains a visual multitrack canvas with a time ruler, audio/video clip blocks, and a playhead; click or drag in the canvas to seek. A clip-selection list supports Split at Playhead, Ripple Trim Start/End, Delete, Undo, and Redo from the Timeline menu (Ctrl+Z/Ctrl+Y work when the clip list has focus). The panel also provides Play, Pause, Stop, Add Video Track, Add Audio Track, Add Media, and Save controls.

When a project is created or opened, the editor loads `Timelines/Main.gtimeline`; if it does not exist, a new 60-second timeline with one video track and one audio track is created and saved. New Timeline creates a separate `Main 2.gtimeline`, `Main 3.gtimeline`, etc. rather than overwriting the existing default timeline. Open Timeline accepts only files inside the active project directory. Add Media accepts registered audio/video files already imported into the project Assets folder and uses the Asset Registry's verified duration metadata to place the clip at the end of the matching track.

Timeline files use a versioned binary format with bounded strings, track/clip/keyframe counts, enum validation, strict boolean decoding, and atomic replacement on save. The serializer preserves timeline identity, rational frame rate, duration/range/playhead, track state, clip source/timeline positions, playback rates, enabled state, and automation lanes/keyframes. Loading validates the candidate state before replacing the live timeline and clears undo/redo history at the load boundary. The editor saves the active timeline on Save Project, project switching, and editor shutdown.

The editor's existing 35 ms `WM_TIMER` update loop drives `TimelinePlaybackRuntime::Update()` before rendering the editor viewport. The runtime is detached and destroyed before the viewport, mixer, or `GameRuntime` audio engine is destroyed. Timeline playback is blocked while Game Play mode is active; entering Game Play pauses Timeline playback.

Project manifests now store the active `start_timeline` project-relative path (manifest version 2). Version 1 project manifests remain readable and migrate to `Timelines/Main.gtimeline` by default; the next project save writes version 2. Opening or creating another Timeline updates the active path, so reopening the project restores the same Timeline rather than always returning to the default file. Paths are rejected if rooted or if they traverse outside the project directory.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
