# Level 9 — Screen Recording and Content Creation

## Purpose and ownership

Level 9 owns screen/window capture orchestration, display/frame timing, recording-session policy, video encoding/container assembly and final MP4 validation.

It does **not** own audio device enumeration, native audio capture clients, PCM capture lifecycle or audio device recovery. Those responsibilities belong to Level 7.

## ScreenRecorder integration

`GPlatformScreenRecorder` links the Level 7 `GPlatform::Audio` target. `ScreenRecorder` requests microphone and output-loopback streams through `GPlatform::Audio::AudioCaptureStream`, consumes timestamped float32 PCM packets on its recording worker, and writes those packets into its Media Foundation output streams.

Level 7 owns the native audio device and capture-client boundary. Level 9 owns synchronization of captured audio with screen-frame timestamps, recording policy, Media Foundation encoding/muxing and MP4 validation. Audio capture discontinuities are surfaced in `RecordingStats`.

The ScreenRecorder must not include or activate `IAudioClient`, `IAudioCaptureClient` or `IMMDeviceEnumerator` directly. This avoids a second audio-device owner inside the screen-recording system.

## Verification

- ScreenRecorder configuration tests remain owned by Level 9.
- Audio capture API contract tests are owned by Level 7 under `Engine/tests/Audio`.
- `tests/Integration/ScreenRecorderAudioCaptureIntegrationTests.cpp` is registered as `GPlatform.ScreenRecorderAudioCaptureIntegration`; it links both owner targets, exercises real device capture plus MP4 finalization/validation, and is opt-in via `GPLATFORM_RUN_HARDWARE_AUDIO_INTEGRATION_TESTS=1`. It has not been executed as part of this change.

See [Level 7 cross-level integration contracts](../Level_7_Audio_Engine_and_Audio_Workstation/INTEGRATION_CONTRACTS.md).
