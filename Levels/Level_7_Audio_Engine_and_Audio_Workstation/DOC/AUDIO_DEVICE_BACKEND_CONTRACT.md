# Audio device backend contract

## Ownership

The canonical platform-neutral device boundary is owned by Level 7, under
`Engine/include/GPlatform/Audio/IAudioDeviceBackend.hpp`. Its public include is:

```cpp
#include <GPlatform/Audio/IAudioDeviceBackend.hpp>
```

No parallel public header tree is permitted. Implementations belong inside Level 7;
platform SDK headers, native handles, backend enums, and third-party device types
must remain in private implementation files.

## Independent lifecycle phases

The interface deliberately separates six concerns. A backend must not combine
these operations into a single "initialize device" call:

1. **Enumeration:** `EnumerateDevices` discovers endpoints and returns opaque
   backend-issued identifiers and display names. It must not open, configure, or
   mutate the active stream.
2. **Device opening:** `Open` acquires the selected endpoint only. An empty ID
   requests the platform default. Opening does not configure or start a stream.
3. **Stream configuration:** `ConfigureStream` negotiates sample rate, channel
   count, and period size after a successful open, and returns the actual format.
4. **Callback delivery:** `SetProcessCallback` independently installs or detaches
   the real-time data callback after configuration. `Start` is rejected until a
   non-null callback has been installed.
5. **Clock reporting:** `GetClockSnapshot` reports stream-relative frame position,
   monotonic host time in nanoseconds, latency in frames when available, sample
   rate, and stream generation. A snapshot is explicitly invalid when the stream
   is not running or the backend cannot provide a trustworthy clock.
6. **Recovery notification:** `SetEventCallback` reports lifecycle, disconnection,
   interruption, format-change, and backend-error notifications. Notifications
   are signals only. They must be handed off to the recovery/control thread; they
   must never perform discovery, open/configure/start/stop/close, or recovery work
   from the callback that delivered the event.

The valid normal sequence is:

```text
EnumerateDevices (zero or more times)
        |
        v
Open -> ConfigureStream -> SetProcessCallback -> Start
                                                   |
                                      GetClockSnapshot (while running)
                                                   |
                                                   v
                                                Stop
                                                   |
                                    callback may be replaced/detached
                                                   |
                                                   v
                                                  Close
```

A backend may support reconfiguration only while stopped. It must reject invalid
phase transitions with an explicit error and leave the last stable state intact.
`Stop` is safe when already stopped; `Close` is idempotent and releases callback
user data and all native resources. Destruction must not invoke callbacks after
returning.

## Data and format contract

Input, output, and duplex directions are represented by `AudioDeviceDirection`.
`AudioDeviceStreamFormat` describes float32 interleaved data and validates sample
rates from 8 kHz through 192 kHz, one through eight channels, and period sizes from
1 through 8192 frames. A backend may reject a valid request when its device cannot
satisfy it; on success it must return the actual negotiated format.

Process-buffer pointers are null for directions not opened. Non-null buffers
contain `frameCount * channels` interleaved float32 samples. The callback receives
the actual negotiated sample rate and channel count, not merely the requested
values.

Device identifiers are opaque, backend-scoped runtime tokens. They are not stable
project IDs, asset references, or values that callers may parse. Backend error
codes are likewise opaque diagnostics and must not be treated as operating-system
error constants.

## Clock semantics

`framePosition` is monotonically non-decreasing within one stream generation and
resets only when a new stream generation is established. `hostTimeNanoseconds`
must use a monotonic host clock, never wall-clock time. `latencyFrames` is an
estimate, not a promise of end-to-end presentation time; zero means unavailable.
The pair (frame position, host timestamp) is the synchronization anchor for
consumers. Consumers must not infer device hardware clock identity or cross-device
synchronization merely from these values.

A backend increments `streamGeneration` whenever it creates a new stream timeline
after close/reopen or recovery. A snapshot from an older generation must never be
silently compared with the new stream's frame position.

## Threading and real-time rules

All control-plane calls (enumeration, open, configure, callback registration,
start, stop, close, and recovery) are serialized by one owning control thread per
backend instance. A concrete implementation must document any stricter native
thread/apartment requirements.

The process callback runs on the backend's real-time thread and must not block,
allocate, perform file/network I/O, log, throw, discover devices, wait on a
condition variable, or call lifecycle methods. Event callbacks are notification
only and must enqueue a bounded control-plane message. Queue overflow must be
observable and must not trigger blocking work on the audio thread.

The contract intentionally contains only standard C++ types. Native device
discovery, format negotiation, callback registration, event translation, clock
sampling, and resource lifetime remain private to concrete Level 7 adapters.

## Recovery boundary

The backend reports device/stream events and exposes lifecycle primitives. The
Audio Device Recovery system owns policy, retry/backoff, interruption state,
and recovery telemetry. Audio Engine owns safe execution of stop/reconfigure/
reopen/start transitions and must ensure no callback is still using resources
before they are released. Recovery is never performed from the process or event
callback. A failed reopen or format negotiation leaves the engine stopped with
an explicit error; it must not silently switch devices or formats.

## Verification

`Engine/tests/Audio/AudioDeviceBackendContractTests.cpp` provides a deterministic
fake backend and verifies that:

- enumeration does not open or configure a device;
- opening does not configure or start a stream;
- invalid formats are rejected without advancing lifecycle state;
- stream negotiation and callback registration are separate phases;
- start is rejected until a process callback is installed;
- process callback delivery receives the negotiated stream metadata;
- event callbacks report start/stop without performing recovery;
- clock snapshots are valid only while running and remain scoped to a stream
  generation;
- stop retains the configured open device, callback detachment is possible while
  stopped, and close is idempotent.

The test is registered as `GPlatform.AudioDeviceBackendContract`.

## Implementation status and qualification boundary

The fake-backend test verifies the platform-neutral `IAudioDeviceBackend`
contract. Production output lifecycle is now managed through a separately owned
miniaudio `ma_context` and `ma_device`, while the engine graph remains alive
across endpoint recreation. That production path is implemented directly in
`VoiceManagement/src/Audio/AudioEngine.cpp`; it is not yet expressed as an
injected concrete `IAudioDeviceBackend` adapter.

The current production path opens the default playback endpoint and negotiates
float32 at the configured engine mix rate/channel count through miniaudio's
format conversion. It does not yet expose explicit endpoint selection through
`IAudioDeviceBackend`, nor does the fake contract test qualify native endpoint
enumeration, hardware clocks, or every platform's unplug/driver-reset behavior.
Those require adapter integration and hardware qualification per
`DOC/PLATFORM_QUALIFICATION.md`.

A passing fake contract test is not proof of complete physical-device support.


## Production engine lifecycle integration

The production voice engine now keeps the miniaudio mixer graph independent from
its native playback endpoint. The endpoint is created from a separately owned
`ma_context` and `ma_device`; its data callback feeds the persistent engine
through `ma_engine_read_pcm_frames()`. Device loss therefore recreates the
context/device pair instead of attempting to restart an invalid native handle or
destroying active voices and DSP nodes.

The host-facing permission bridge is
`AudioEngine::SetDeviceAccessGranted(bool)`. Application focus and system
suspend/resume are forwarded through
`AudioEngine::SetInterruptionActive()` with independent reason bits. The detailed
event policy, callback constraints, recovery backoff, and platform integration
requirements are documented in
`DOC/AUDIO_DEVICE_LIFECYCLE_RECOVERY.md`.

miniaudio does not guarantee that every backend reports every physical unplug or
reroute. The monitor combines notifications with safe device-state polling. OS
integrations that need guaranteed detection on a backend that leaves the device
reported as started must add that platform's native device-change watcher; the
generic monitor does not claim to infer an event the backend never exposes.
