# Native audio backend assessment and qualification gate

**Owner:** Level 7 — Audio Engine and Audio Workstation  
**Status:** Architecture decision and qualification plan; not a declaration of platform support.  
**Dependency baseline:** miniaudio 0.11.26.  
**Normative rule:** Every production backend must pass the same Level 7 device-contract suite and the applicable native/hardware gates before it may be advertised as supported.

## 1. Findings from the current implementation

The current production engine owns a miniaudio `ma_context` and `ma_device` privately in `VoiceManagement/src/Audio/AudioEngine.cpp`. The public device boundary is `Engine/include/GPlatform/Audio/IAudioDeviceBackend.hpp`; its deterministic fake-backend tests qualify lifecycle semantics only.

The current evidence does **not** establish separately selectable, injected production adapters for WASAPI shared/exclusive, CoreAudio, AAudio, ALSA, or PipeWire. Platform link libraries and miniaudio's upstream backend availability are not proof of those modes being selected or qualified. The Android CMake path explicitly links OpenSL ES, while the current policy records AAudio as unqualified. The Unix link path does not establish whether ALSA, PulseAudio compatibility, or PipeWire is selected at runtime.

Consequently, the truthful current status remains:
- Windows: miniaudio-backed build path; WASAPI mode/event behavior not independently qualified.
- Apple: CoreAudio framework build path; runtime route/interruption behavior not qualified.
- Android: OpenSL ES partial integration; AAudio not qualified.
- Linux: generic Unix build path; ALSA/PipeWire runtime selection and behavior not qualified.

Do not change these statuses to supported based on this assessment or a successful compile.

## 2. Backend decisions

### 2.1 Windows: WASAPI

**Default: shared mode.** It preserves system mixing and is the correct general-purpose choice for games and workstation playback. Where the OS and endpoint support IAudioClient3, query the engine's supported shared-mode periods and request a supported low-latency period; never hard-code a period or assume every driver supports the minimum.

**Optional: exclusive mode.** Expose it only as an explicit user-selected capability for bit-exact output, device-native formats, or a demonstrated latency requirement. It can silence/block other applications, can be disabled per endpoint, and must relinquish the endpoint on loss of foreground/stream demand. Failure to acquire or initialize exclusive mode must leave the engine stable and offer a deliberate shared-mode fallback; never silently change the user's selected mode.

**Scheduling: event-driven first.** Qualify `AUDCLNT_STREAMFLAGS_EVENTCALLBACK` with `SetEventHandle` for both shared and exclusive modes. The event only wakes the audio processing thread when endpoint work is ready. If a supported driver/device requires a polling path, qualify it as a distinct mode and report it; do not label polling as event-driven. Device invalidation and endpoint notifications must enqueue control-plane work, not perform recovery inside the real-time callback.

**Decision:** WASAPI shared + event-driven is the first Windows target. Exclusive + event-driven is a separately gated optional mode, not the default.

### 2.2 Apple: CoreAudio

Use CoreAudio/AudioUnit as the native device and render/capture path. Treat macOS device/aggregate-device changes separately from iOS route and session policy. On iOS, AVAudioSession category, mode, activation, interruptions, route changes, permissions, and background behavior are policy inputs around the CoreAudio I/O path, not optional UI concerns.

The adapter must report the negotiated sample rate, channel layout, buffer duration/frames and host-time clock semantics. Reconfiguration after route or sample-rate changes must establish a new stream generation. Full-duplex tests must detect drift when input and output clocks are not identical.

**Decision:** CoreAudio is the Apple target. macOS and iOS require separate qualification profiles; passing one does not qualify the other.

### 2.3 Android: AAudio with a justified fallback

Prefer AAudio on supported Android API levels. Request low-latency performance mode and an appropriate sharing mode, then query/observe the actual stream properties. Exclusive/MMAP behavior is device/HAL dependent and must never be assumed merely because AAudio opened successfully. Use callback-driven stream processing with bounded real-time work.

Keep OpenSL ES only as a compatibility fallback for older API levels or a documented AAudio-unavailable/device failure case. Fallback must be explicit in diagnostics and must preserve the requested format contract or return a clear failure; it must not silently claim AAudio latency or capability. Audio focus, runtime record permission, route changes, Bluetooth transitions, app pause/resume and call interruptions are mandatory lifecycle inputs.

**Decision:** AAudio is the preferred Android path; OpenSL ES is a compatibility fallback, not an equal-preference second default. A fallback event is observable and testable.

### 2.4 Linux: PipeWire and ALSA

Prefer a real PipeWire integration when the runtime environment exposes PipeWire and the implementation can identify and negotiate it directly. PipeWire's PulseAudio compatibility server may be a supported deployment route, but it must be reported as PulseAudio-compatible transport over the observed server, not mislabeled as a native PipeWire backend.

Retain ALSA direct as a deliberate fallback for minimal/headless systems, environments without a running audio server, and explicit low-level device use. ALSA direct may contend with desktop audio services and must not be selected silently when it makes the device unavailable to the desktop.

The adapter must detect server disappearance/restart, device/profile changes, permissions, suspend/resume, and hot-plug. Runtime diagnostics must name the actual selected backend and device path.

**Decision:** PipeWire is the preferred desktop Linux integration; ALSA direct is a supported candidate fallback. Neither is qualified until its own native tests and physical-device evidence pass.

## 3. One mandatory cross-backend conformance suite

All production adapters must implement `IAudioDeviceBackend` and execute the same backend-neutral conformance cases. The existing fake test is the contract seed, not a substitute for adapter tests.

Required shared cases:
1. Enumerate without opening, configuring, starting, or mutating the active stream.
2. Open default and explicit devices; reject unknown/stale opaque IDs safely.
3. Configure output, input and duplex independently; verify actual negotiated rate, channels, format and period.
4. Reject invalid formats and illegal lifecycle transitions without corrupting the last stable state.
5. Require a process callback before Start; support safe callback detach/replacement only while stopped.
6. Verify callback frame count, interleaving, null direction buffers, sample rate and channel metadata.
7. Verify callback real-time constraints: no allocation, blocking lock/wait, logging, I/O, exceptions, discovery or lifecycle calls.
8. Verify monotonic frame position, monotonic host timestamp, latency validity and stream-generation reset rules.
9. Verify event delivery is notification-only and bounded; queue overflow is observable.
10. Exercise Stop/Close idempotence, destruction quiescence, callback-user-data lifetime and shutdown races.
11. Exercise device removal/reconnect, default-device change, server/driver reset, permission denial, format change, suspend/resume and interruption.
12. Exercise full-duplex clock drift, long-duration stability, CPU contention, underflow/overflow and recovery backoff/cancellation.

Every adapter must run these cases against its own implementation. Shared test source and shared expected semantics are mandatory; platform-specific setup/fixtures may extend but must not weaken the common suite.

## 4. Backend-specific qualification extensions

| Backend profile | Additional required gates |
|---|---|
| WASAPI shared/event | IAudioClient3 period query, event wake cadence, mix-format negotiation, default endpoint changes, device invalidation |
| WASAPI exclusive/event | endpoint exclusivity conflict, disabled exclusive permission, unsupported format/period, foreground relinquish, shared fallback |
| CoreAudio macOS | device and aggregate-device changes, AudioUnit stop/start, host-time mapping, sample-rate/buffer renegotiation |
| CoreAudio iOS | AVAudioSession interruption/route/activation, permission, background and foreground policy |
| AAudio | API-level gating, performance/sharing mode actually obtained, callback burst/frames-per-callback, MMAP capability reporting, focus and route changes |
| OpenSL ES fallback | fallback activation reason, supported API/device matrix, lifecycle parity and latency reporting without AAudio claims |
| PipeWire | native server detection, node/device changes, server restart, quantum changes, permissions and reconnect |
| ALSA direct | device busy, hw/sw parameter negotiation, period/buffer constraints, XRUN recovery, unplug and device-node changes |

## 5. Support-state policy

Each profile has exactly one evidence state:
- **Not implemented:** no production adapter.
- **Implemented:** adapter exists but has not passed its conformance suite.
- **Build verified:** target compiles; runtime tests are still missing.
- **Runtime tested:** automated/native tests pass in a declared environment; hardware qualification remains missing.
- **Hardware qualified:** required physical-device matrix and lifecycle/performance evidence pass.
- **Supported:** release owner has accepted the complete evidence record for the declared OS/device matrix.

A profile may not skip states. A passing fake backend, compile, or simulator/loopback run cannot advance a profile to Hardware qualified or Supported.

## 6. Evidence record required for each claimed profile

Record repository commit, OS release/build, architecture, compiler/toolchain, miniaudio revision (if used), selected native backend and mode, device/driver/server versions, input/output capability, requested and negotiated stream properties, measured round-trip/output latency methodology, callback deadline/underrun metrics, recovery outcomes, and exact test command/results.

For physical qualification, include at least one built-in endpoint and one external USB audio interface on desktop where applicable. Android qualification must identify physical devices and OS/API versions across representative low-, mid- and high-tier hardware. Preserve logs and test artifacts without collecting personal audio content.

## 7. Implementation sequence

1. Keep the current public contract stable and add a shared conformance-test registration interface so each production adapter can run identical assertions.
2. Implement and inject the Windows WASAPI shared/event adapter; qualify it before exposing exclusive mode.
3. Implement CoreAudio adapters with separate macOS and iOS session-policy fixtures.
4. Implement AAudio and explicit OpenSL ES fallback selection/diagnostics.
5. Implement PipeWire and ALSA as distinct selectable Linux adapters; test the PulseAudio-compatibility case separately.
6. Only after each adapter passes its common suite and native extension, add its profile to the supported release matrix.

No platform-native SDK type, native handle, or backend-specific enum may leak into Level 7 public headers or consumer levels.
