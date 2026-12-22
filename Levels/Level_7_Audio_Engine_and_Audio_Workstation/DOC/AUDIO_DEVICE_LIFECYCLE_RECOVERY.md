# Audio device lifecycle and recovery

## Ownership and lifetime split

The Level 7 voice engine owns the persistent mixer graph, voices, buses, DSP nodes,
resource manager, and engine-frame timeline. The native playback endpoint is a
separate \`ma_context\` + \`ma_device\` owned by the same \`AudioEngineState\`.

The mixer is initialized in miniaudio no-device mode with the configured engine
sample rate and channel count. The separately initialized playback device requests
interleaved float32 at that stable mix format and calls
\`ma_engine_read_pcm_frames()\` from its data callback. Miniaudio performs the
conversion between this application format and the native endpoint format.

This is deliberate: losing an OS endpoint must not destroy the mixer graph or
invalidate every live voice. Recovery tears down and recreates only the native
context/device, then reconnects it to the same engine graph.

## Event-to-action policy

| Condition | Detection / entry point | Control-plane response |
| --- | --- | --- |
| Physical disconnect | miniaudio stopped notification, stopped/uninitialized device state, or failed endpoint-info query | Mark recovery pending; stop and uninitialize the old endpoint; recreate context and default playback device; restart |
| Reconnect / default endpoint change | Recovery polling and rerouted notification | Recreate the context/device pair; retry with bounded exponential backoff |
| Device invalidation | Stopped/rerouted notification or endpoint query failure | Never reuse the invalid native handle; destroy it and open a new endpoint |
| Driver reset | Device leaves started state or endpoint query fails | Recreate both context and device, not merely call start on the stale device |
| Format / route change | Rerouted notification; new endpoint opened using the engine's stable float32 mix contract | Reopen endpoint; miniaudio converts native rate/channel layout to the engine mix format without changing live mixer state |
| Application focus loss | Host calls \`SetInterruptionActive(ApplicationFocusLost, true)\` | Stop output while retaining voices and graph state |
| Application focus regain | Host clears the focus-loss reason | Restart current endpoint; if it is stale, recreate it before clearing the interruption |
| System suspend | Host calls \`SetInterruptionActive(SystemSuspended, true)\` | Stop output and retain graph state |
| System resume | Host clears the suspended reason | Restart or recreate output; resume only after all active interruption reasons are cleared |
| Permission denied | miniaudio returns \`MA_ACCESS_DENIED\`, or the host calls \`SetDeviceAccessGranted(false)\` | Mark access unavailable, stop output, and suppress retry churn |
| Permission granted | Host calls \`SetDeviceAccessGranted(true)\` | Queue endpoint recreation on the recovery control thread |

## Threading and lifetime rules

- The miniaudio data callback only reads PCM from the existing engine graph and
  zero-fills any unproduced tail. It does not allocate, lock the engine control
  mutex, enumerate devices, or perform lifecycle operations.
- The miniaudio notification callback only publishes an atomic recovery request.
  It never stops, uninitializes, opens, or starts a device.
- The recovery monitor is the serialized control-plane owner for endpoint
  recreation. It uses the existing bounded retry backoff (starting at 250 ms and
  capped at 5 seconds).
- Shutdown stops the monitor first, stops and uninitializes the endpoint, then
  uninitializes the mixer graph. No endpoint callback may outlive its device or
  the owning state.
- A failed reopen leaves the engine graph initialized and silent. Retry continues
  only while permission is available and the engine is not intentionally
  interrupted.

## Host lifecycle integration

The engine cannot infer every application-level focus or suspend transition.
Window, game, and mobile lifecycle owners must forward those transitions:

\`\`\`cpp
engine.SetInterruptionActive(
    GPlatform::Audio::AudioInterruptionReason::ApplicationFocusLost, true);

// On focus regain:
engine.SetInterruptionActive(
    GPlatform::Audio::AudioInterruptionReason::ApplicationFocusLost, false);

// On OS suspend/resume use SystemSuspended in the same way.
\`\`\`

The host's permission broker must call \`SetDeviceAccessGranted(false)\` when the
platform denies/revokes audio access and call it with \`true\` after access is
granted again. A permission denial is not treated as a transient unplug event.

## Backend limits and verification boundary

miniaudio documents that not every backend reports every reroute or unplug event.
The implementation therefore combines notifications with periodic device-state
and endpoint-info checks, then rebuilds the context/device pair. A backend that
continues reporting a started device and returns stale-success endpoint metadata
after physical removal cannot be detected reliably by a generic cross-platform
poller; that case requires a platform-specific device-change watcher.

The engine's mix rate and channel count remain stable across endpoint changes.
The native device is requested in that format, and miniaudio performs native
format conversion. This avoids mutating DSP node formats or invalidating sound
objects during hot-plug recovery.

Hardware-specific unplug, Bluetooth handoff, OS permission prompts, sleep/wake,
and driver-reset verification must be run on each supported operating system.
The deterministic contract tests do not substitute for those hardware tests.
