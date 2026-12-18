# System 90 — Audio Workstation Playback Controls

**Canonical owner:** `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Workstation/`

This module owns the audio-domain preview-control contract used by the desktop Audio Editor. It reuses the project's single `Runtime::GameRuntime` and audio engine; it does not create a second device, engine, or playback backend.

## Files

- `include/GPlatform/Audio/AudioPreviewController.hpp` — preview voice lifetime, per-source transport, seeking, playback state, and source parameter controls.
- `CMakeLists.txt` — the `GPlatformAudioWorkstation` interface target and its public include path.

## Ownership boundary

Level 7 owns preview-voice and source-control behavior because these operations orchestrate the audio engine and runtime audio contracts. Level 10 owns the Audio Editor window, Win32 controls, theme integration, and presentation lifecycle. The Level 10 UI consumes `GPlatformAudioWorkstation`; Level 7 must not depend on Level 10 UI or theme targets.

The workstation control API is a facade over the existing runtime audio engine. It must not initialize an independent playback engine, bypass runtime asset resolution, or duplicate audio voice ownership. The consumer links the runtime target separately to provide the `GameRuntime` and audio-engine contracts.

## Build integration

The Level 7 build adds this module for the full application build. Audio-only standalone builds omit it because the workstation preview facade depends on `GPlatformRuntime`, which is not part of the standalone audio-only configuration. The Level 10 Audio Editor target links `GPlatformAudioWorkstation` and `GPlatformRuntime` and receives the Workstation public include path transitively.

## Verification status

The target is an interface library. Its integration point is the Level 10 Audio Editor consumer; verify it with the full Windows application build. Runtime playback behavior remains implemented by the shared runtime/audio engine and is not duplicated here.
