# Audio lifecycle state machines

## Purpose and ownership

This document publishes the implemented Level 7 audio lifecycle states, their legal
transitions, failure semantics, invalidation rules, and the boundaries between
independent state machines. It is normative for the current implementation; it does
not claim that every native platform backend or codec has been hardware-qualified.

Three state machines must remain independent:

1. **Device recovery monitor**: detects endpoint health and coordinates retry policy.
   It is owned by `AudioDeviceRecovery`.
2. **Native endpoint/backend lifecycle**: opens, configures, attaches callbacks,
   starts, stops, and closes a platform endpoint. Safe execution is owned by
   `AudioEngine` and its backend boundary.
3. **Voice playback lifecycle**: tracks one logical source/decoder instance and its
   playback state. It is owned by `VoiceManagement` / `AudioEngine`.

A device failure does not, by itself, invalidate a voice or destroy the mixer graph.
A decoder failure does not imply that the native endpoint failed. A released voice
must never be revived by decoder recovery.

## 1. Device recovery monitor

### States

| State | Meaning |
|---|---|
| `Idle` | No monitor thread is running. |
| `Monitoring` | The monitor is polling the endpoint at the healthy-probe interval. |
| `DeviceUnavailable` | The latest probe reports no usable endpoint. |
| `DeviceInterrupted` | Output is intentionally interrupted by an active host reason. |
| `Recovering` | A serialized recovery callback is executing on the monitor thread. |
| `WaitingToRetry` | Recovery failed; the monitor is waiting for its bounded retry delay. |
| `Recovered` | The recovery callback succeeded; the next healthy probe returns the monitor to `Monitoring`. |
| `Failed` | The monitor could not start its worker thread. This is not the ordinary result of an exhausted recovery retry. |
| `Cancelled` | Stop was requested and the worker has quiesced. |

### Probe results and transition rules

| Probe result | Monitor action |
|---|---|
| `Started` | Enter `Monitoring`; clear consecutive failures and reset backoff. |
| `Stopped` | Enter `Recovering` and invoke the recovery callback. |
| `Unavailable` | Enter/remain `DeviceUnavailable`; poll again. Do not invoke recovery while the endpoint is unavailable. |
| `Interrupted` | Enter/remain `DeviceInterrupted`; poll again. Do not fight an intentional host interruption. |

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Monitoring: Start succeeds
    Idle --> Failed: worker thread creation fails
    Monitoring --> DeviceUnavailable: Probe Unavailable
    Monitoring --> DeviceInterrupted: Probe Interrupted
    Monitoring --> Recovering: Probe Stopped
    DeviceUnavailable --> Monitoring: Probe Started
    DeviceUnavailable --> DeviceInterrupted: Probe Interrupted
    DeviceUnavailable --> Recovering: Probe Stopped
    DeviceInterrupted --> Monitoring: Probe Started
    DeviceInterrupted --> DeviceUnavailable: Probe Unavailable
    DeviceInterrupted --> Recovering: Probe Stopped
    Recovering --> Recovered: recovery returns success
    Recovering --> WaitingToRetry: recovery returns error or throws
    WaitingToRetry --> Recovering: retry delay expires
    Recovered --> Monitoring: next healthy probe
    Recovered --> DeviceUnavailable: endpoint becomes unavailable
    Recovered --> DeviceInterrupted: interruption becomes active
    Recovered --> Recovering: endpoint stops again
    Monitoring --> Cancelled: Stop
    DeviceUnavailable --> Cancelled: Stop
    DeviceInterrupted --> Cancelled: Stop
    Recovering --> Cancelled: callback returns, then Stop joins
    WaitingToRetry --> Cancelled: Stop interrupts wait
    Recovered --> Cancelled: Stop
    Failed --> Cancelled: Stop
    Cancelled --> [*]
```

### Retry and interruption semantics

- Default retry delay starts at 250 ms, doubles after each failed recovery, and is
  capped at 5,000 ms. The delay is bounded; the current monitor has no maximum
  consecutive-attempt count. It continues retrying until recovery succeeds or
  `Stop()` is requested.
- A successful probe resets the consecutive-failure count and backoff.
- `Unavailable` and `Interrupted` are polled at the healthy-probe interval; neither
  result schedules a recovery attempt by itself.
- `Stop()` wakes a pending wait and joins the worker. If a recovery callback is
  already executing, Stop waits for that callback to return; the callback itself
  must therefore have bounded, cancellation-safe behavior.
- The monitor catches exceptions from probe/recovery callbacks and converts them
  into observable failure results. It never runs recovery from the real-time audio
  callback.
- The monitor's `Failed` state currently represents worker-thread startup failure.
  A failed device reopen is represented by `WaitingToRetry`, not a permanent
  terminal failure.

### Interruption controller

Interruption is an independent reason bitmask, not a device or voice state:

- `ApplicationFocusLost` and `SystemSuspended` are separate bits.
- The engine receives one transition to interrupted when the first reason becomes
  active (mask 0 -> nonzero).
- It receives one transition back to running only when the final active reason is
  cleared (nonzero -> 0).
- Adding an already-active reason or clearing an absent reason is idempotent.
- If the engine transition callback fails, the reason mask and counters remain
  unchanged.
- Permission denial/revocation is separate from interruption. Access denial stops
  output and suppresses futile retry churn until the host reports permission again.

## 2. Native endpoint and backend lifecycle

The platform-neutral contract is
`Engine/include/GPlatform/Audio/IAudioDeviceBackend.hpp`. It deliberately separates
enumeration, endpoint acquisition, stream negotiation, callback attachment, clock
reporting, and lifecycle notifications.

### Normal phase sequence

```mermaid
stateDiagram-v2
    [*] --> Closed
    Closed --> Open: Open succeeds
    Open --> Configured: ConfigureStream succeeds
    Configured --> CallbackAttached: SetProcessCallback(non-null)
    CallbackAttached --> Running: Start succeeds
    Running --> Stopped: Stop
    Stopped --> Running: Start with callback still attached
    Stopped --> Configured: callback detached
    Stopped --> CallbackAttached: callback replaced while stopped
    Configured --> Open: reconfigure while stopped
    Open --> Closed: Close
    Configured --> Closed: Close
    CallbackAttached --> Closed: Close
    Stopped --> Closed: Close
    Running --> Invalidated: device/driver invalidation detected
    Invalidated --> Closed: old endpoint quiesced and destroyed
    Closed --> Open: reopen replacement endpoint
    Closed --> Closed: Open failure, explicit error
    Open --> Open: Configure failure, explicit error
    Configured --> Configured: callback attachment failure, explicit error
    CallbackAttached --> CallbackAttached: Start failure, explicit error
    Closed --> [*]
```

The diagram names conceptual phases; the public backend interface does not expose
a public endpoint-state enum. The contract's enforced ordering is:

1. `EnumerateDevices` may run zero or more times and must not mutate an active stream.
2. `Open` acquires an endpoint only; it does not configure or start a stream.
3. `ConfigureStream` negotiates the actual rate, channel count, and period.
4. `SetProcessCallback` attaches the callback after successful configuration.
5. `Start` is rejected until a non-null callback is attached.
6. `Stop` is safe when already stopped and retains the configured open endpoint.
7. Callback replacement/detachment and reconfiguration are performed while stopped.
8. `Close` is idempotent, releases callback user data and native resources, and
   guarantees that no callback can run after it returns.

Invalid phase transitions must return an explicit error and leave the last stable
phase intact. Native device IDs and native error values remain opaque runtime
identifiers/diagnostics.

### Invalidation and device failure

- A stopped/rerouted/disconnected/driver-reset notification is only a signal. The
  notification callback enqueues a bounded control-plane request; it never performs
  discovery, stop, close, open, configuration, or recovery itself.
- The control plane marks the old endpoint invalid and prevents new work from being
  submitted to it.
- The engine stops the old endpoint at a safe point, waits for callback quiescence,
  then releases the old context/device. It must not reuse an invalid native handle.
- The endpoint is recreated and negotiated before output resumes. A new stream
  generation is published; old clock snapshots cannot be compared to the new
  generation.
- If reopen or negotiation fails, the endpoint remains stopped and the failure is
  explicit. There is no silent endpoint or format substitution.
- The current production miniaudio path rebuilds a separately owned context/device
  while preserving the mixer graph, voices, buses, DSP nodes, and engine timeline.
  The fake `IAudioDeviceBackend` contract test does not by itself qualify native
  hot-unplug, reroute, driver-reset, or hardware-clock behavior on every platform.

## 3. Voice playback lifecycle

The public state enum is `AudioPlaybackState` in
`VoiceManagement/include/GPlatform/Audio/AudioEngine.hpp`.

### States and allowed transitions

| Current state | Allowed next states |
|---|---|
| `Ready` | `Scheduled`, `Playing`, `Stopped`, `Failed`, `Invalidated` |
| `Scheduled` | `Playing`, `Stopped`, `Failed`, `Invalidated` |
| `Playing` | `Paused`, `Virtualized`, `Stopped`, `Finished`, `Failed`, `Invalidated` |
| `Paused` | `Playing`, `Scheduled`, `Stopped`, `Failed`, `Invalidated` |
| `Virtualized` | `Playing`, `Stopped`, `Failed`, `Invalidated` |
| `Stopped` | `Playing`, `Scheduled`, `Failed`, `Invalidated` |
| `Finished` | `Playing`, `Invalidated` |
| `Failed` | `Stopped`, `Invalidated` |
| `Invalidated` | None; terminal |

A repeated transition to the current state is idempotently accepted. Every other
transition is rejected by the central transition validator and increments
`rejectedTransitions`; accepted edges increment the corresponding transition
counter.

```mermaid
stateDiagram-v2
    [*] --> Ready
    Ready --> Scheduled
    Ready --> Playing
    Ready --> Stopped
    Ready --> Failed
    Ready --> Invalidated
    Scheduled --> Playing
    Scheduled --> Stopped
    Scheduled --> Failed
    Scheduled --> Invalidated
    Playing --> Paused
    Playing --> Virtualized
    Playing --> Stopped
    Playing --> Finished
    Playing --> Failed
    Playing --> Invalidated
    Paused --> Playing
    Paused --> Scheduled
    Paused --> Stopped
    Paused --> Failed
    Paused --> Invalidated
    Virtualized --> Playing
    Virtualized --> Stopped
    Virtualized --> Failed
    Virtualized --> Invalidated
    Stopped --> Playing
    Stopped --> Scheduled
    Stopped --> Failed
    Stopped --> Invalidated
    Finished --> Playing: replay
    Finished --> Invalidated
    Failed --> Stopped: successful decoder recovery
    Failed --> Invalidated
    Invalidated --> [*]
```

### State meanings and events

- `Ready`: a voice object has been prepared but has not entered scheduled or active
  playback.
- `Scheduled`: both native playback paths are scheduled against the engine frame
  clock; it becomes `Playing` only when both paths are observed playing.
- `Playing`: both logical playback paths are active and synchronized.
- `Paused`: the source cursor is retained and playback can resume.
- `Virtualized`: the voice is intentionally removed from active rendering while
  retaining its source-frame cursor and logical identity; reactivation seeks both
  spatial and non-spatial playback paths to that retained frame before either path
  is allowed to resume. A seek issued while virtualized updates the retained cursor,
  not a stale native cursor. The existing source objects, loop points, loop-enabled
  state, bus connections, voice identity, automation bindings, and envelope state
  remain owned by the same live voice. Envelope time is frozen while the voice is
  virtualized because envelope evaluation is limited to `Playing` voices.
- `Stopped`: playback is stopped and its cursor is reset; it may be played or
  scheduled again.
- `Finished`: natural source completion was observed. A finished voice may be
  replayed; history is recorded on completion.
- `Failed`: a live voice encountered a runtime playback/decoder recovery failure.
  A successful explicit decoder recovery returns it to `Stopped`, `Paused`, or
  `Playing` according to the state that was being restored.
- `Invalidated`: the voice handle no longer owns a usable native voice. Release,
  voice destruction, and engine shutdown invalidate live handles. It is terminal.

### Decoder failure is not a device failure

There are two different decoder-failure moments:

1. **Initial source open/decode failure:** if the file is missing, rejected, or the
   decoder cannot provide a valid source format, `PlayFile` returns an empty voice
   and a typed `AudioPlaybackError` (for example `FileNotFound`,
   `SourceFileRejected`, or `DecoderInitializationFailed`). No usable voice is
   published, so there is no live voice state to transition to `Failed`.
2. **Failure while recovering an existing voice:** reopening either spatial or
   non-spatial decoder path, restoring its source cursor, or restoring playback may
   fail. The live voice transitions to `Failed` and publishes a failure event.
   A successful `RecoverDecoder()` restores the prior Playing/Paused state, or
   returns a previously Failed voice to `Stopped`.

A runtime playback path that stops unexpectedly or whose spatial pair becomes
desynchronized also transitions the voice to `Failed`. A device endpoint loss alone
does not: endpoint recovery preserves the mixer graph and logical voices.

### Invalidation and decoder-recovery guard

`Invalidated` is terminal. `Release()`, engine shutdown, or destruction must not be
followed by decoder reconstruction through a stale handle. Decoder recovery is
permitted only while the voice remains registered in the owning engine and is not
`Finished` or `Invalidated`. A failed-but-still-registered voice remains eligible
for an explicit recovery attempt.

When the engine is shut down, a stale handle reports `Invalidated` even if its
previous stored state was different. A completed `Finished` handle remains
`Finished` when its native resource is retired, preserving the completion result.

## 4. Cross-machine invariants

1. Device endpoint recovery never changes a voice to `Invalidated` merely because
   the physical endpoint disappeared.
2. Device loss preserves the engine mixer graph, buses, DSP state, voice identities,
   and engine mix time; only the endpoint/context is recreated.
3. Decoder/source failure is reported on the affected voice or as a typed
   pre-creation `PlayFile` error; it does not restart the physical endpoint.
4. `Invalidated` handles cannot be played, paused, stopped, or decoder-recovered.
5. No recovery, discovery, native resource destruction, or blocking wait executes
   in the real-time process callback.
6. Event callbacks only enqueue control-plane work; one serialized control-plane
   owner executes lifecycle transitions.
7. Old endpoint clock snapshots and old voice handles cannot be silently reused
   across a new stream generation or a released voice lifetime.
8. A failure to restore a decoder or endpoint is observable and never reported as
   successful playback.
9. Virtualization is a render-activity transition, not voice reconstruction: source
   cursor reads/seeks, playback events, and playback-history snapshots use the
   retained source frame while virtualized; loop configuration, bus routing,
   automation identity, and envelope phase remain attached to the same voice.

## 5. Verification map

| Contract | Existing verification |
|---|---|
| Voice legal-edge accounting | `GPlatform.AudioStandalone`: Ready → Playing → Paused → Playing → Stopped and per-edge counters. |
| Virtual voice continuity | `GPlatform.AudioStandalone`: source cursor read/seek and source-clock snapshot while virtualized; loop region and looping flag; unchanged voice ID and bus route; automation application by voice ID; frozen envelope phase; cursor and state continuity after reactivation. |
| Voice invalidation | `GPlatform.AudioStandalone`: explicit release and engine shutdown invalidate retained handles. |
| Decoder recovery | `GPlatform.AudioStandalone`: recovery preserves source/mix formats, cursor, and Playing/Paused state. |
| Initial decoder rejection | `GPlatform.AudioStandalone`: malformed source produces `SourceFileRejected` and does not steal an active voice. |
| Device recovery/backoff | `GPlatform.AudioDeviceRecovery`: worker-thread dispatch, bounded exponential retry, success, Stop cancellation, in-flight callback quiescence, and non-retrying Unavailable/Interrupted probe states. |
| Backend phase ordering | `GPlatform.AudioDeviceBackendContract`: enumerate/open/configure/callback/start/stop/close ordering, clock generation, and idempotent close. |

The voice-state regression verifies that explicitly released/invalidated and
finished voices cannot be resurrected by `RecoverDecoder()`. The recovery-monitor
regression verifies that Unavailable and Interrupted probes do not start recovery. Run the
Level 7 audio-only configure/build/CTest commands in the Level 7 README. Do not
trigger GitHub Actions or any other workflow as part of this verification.


## 6. Source-file failure and mutation

The detailed admission, corruption/truncation, unsupported-format, file-mutation,
recovery, diagnostic, and deterministic-test contract is defined in
[`AUDIO_SOURCE_FILE_FAILURE_POLICY.md`](AUDIO_SOURCE_FILE_FAILURE_POLICY.md).
That policy is normative for source-file behavior and must be read together with
this voice lifecycle state machine. Initial source rejection remains a pre-creation
error (empty voice); a read/decode failure after publication transitions only the
affected live voice to `Failed`. Source-file failures never imply output-device
failure. Do not claim the full source-version policy is implemented until the gap
section and verification matrix in that document have been closed.
