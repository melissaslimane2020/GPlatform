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
