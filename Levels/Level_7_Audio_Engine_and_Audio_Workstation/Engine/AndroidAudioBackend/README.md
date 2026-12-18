# Android Audio Backend (Level 7)

The Android lifecycle adapter now wraps the existing Level 7 `AudioEngine` through `Engine/include/GPlatform/Audio/AndroidAudioDevice.hpp`. The engine's miniaudio device backend owns native Android output; the adapter forwards app suspension and focus-loss as independent interruption reasons. It does not duplicate the mixer, DSP graph, asset registry, or gameplay audio policy.

The Android-only `GPlatformAndroidAudio` CMake target exports `libgplatform_audio.so` and the versioned C ABI in `Engine/include/GPlatform/Audio/AndroidAudioDeviceC.h`. Level 2's generated GameActivity host loads this artifact and forwards resume, pause, focus-gained and focus-lost transitions. Sample rate/channel format and device-recovery counters are exposed through the ABI.

## Capability boundary

- Implemented: native device initialization through the existing AudioEngine/miniaudio Android backend; independent application-suspension and focus interruption; lifecycle C ABI; output-format and recovery-stat snapshots.
- Not implemented: Oboe backend, direct Level 6 session composition, cooked audio-asset loading from Level 2, per-device latency calibration, physical-device underrun qualification, and verified device-removal recovery across vendors.
- The audio callback remains owned by the existing AudioEngine/miniaudio implementation. The host must not call control APIs from the callback.

Oboe is intentionally not added alongside miniaudio. A future migration must replace the device backend behind Level 7's owner boundary and prove lower latency/underrun behavior on target hardware rather than creating two competing output devices.
