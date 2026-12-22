# Microphone Permission and Privacy Contract

**Status:** normative policy for every Level 7 microphone-capture integration. This document defines required behavior; it does not claim that a platform backend exists merely because its policy is specified.

## 1. Security boundary and terminology

Microphone capture is access to a sensitive user-controlled sensor. The operating system's permission is a necessary boundary, not a substitute for the application's own consent and recording UX.

Keep these concepts separate:

- **Application intent:** the user explicitly starts a feature that needs live microphone input (record, voice chat, voice command, or an explicitly enabled input monitor).
- **OS authorization:** the platform grants this application/process access to the microphone.
- **Capture session:** a native input stream is actually open and delivering samples.
- **Recording:** samples are being retained to a file, project, network stream, or other durable destination. Starting capture does not by itself authorize durable storage or transmission.
- **Output loopback:** capturing audio rendered by the device. It is not microphone capture and must not be mislabeled as microphone permission. Platforms can impose separate system-audio or screen-capture consent for loopback.

Level 7 owns the audio capture implementation and capture lifecycle. The calling product owns the user-facing explanation, explicit action, and product workflow. Platform adapters own the native permission handshake and must report its result to the caller. Level 7 must never infer consent from device presence, a saved device ID, a previous session, or a successful playback stream.

## 2. Mandatory cross-platform behavior

1. **No implicit activation.** Do not enumerate/open a microphone as a side effect of application startup, project loading, device discovery, playback initialization, device recovery, scene loading, or background scheduling.
2. **Just-in-time request.** Ask for OS authorization only after the user invokes a feature that needs microphone input. Explain what will be captured and why before the system prompt when the platform permits a rationale UI.
3. **No prompt from a real-time callback.** Permission checks, OS dialogs, device discovery, and lifecycle changes belong to the UI/control thread, never the audio callback or real-time thread.
4. **Fail closed.** If authorization is denied, restricted, unknown, revoked, unavailable, or cannot be verified, do not start the microphone stream. Never switch to another device/backend/source to evade denial.
5. **Distinguish outcomes.** Preserve distinct outcomes for not-yet-requested, granted, denied, restricted/system-blocked, revoked while active, unsupported backend, device unavailable, and native I/O failure. Do not translate every failure into “no microphone found.”
6. **Re-check at each start.** A prior grant is not permanent proof. Check current platform authorization before every new capture session and respond to runtime revocation/interruption while active.
7. **Stop promptly.** On revocation, privacy-switch disablement, app suspension where capture is not permitted, or explicit user stop: stop the native stream, release the device, invalidate the session, and prevent further packets from being delivered. Clear queued, unconsumed microphone buffers owned by the capture service.
8. **Visible state.** While the application has an active microphone stream, show an unmistakable in-app recording/capture indicator and a one-action stop control. Do not rely solely on an OS indicator. The indicator must reflect the native stream's actual state, not merely a requested state.
9. **No silent persistence or transmission.** Captured PCM is transient by default. Writing it to disk, attaching it to a project, uploading it, or sending it to another process/network requires a separate, explicit product action and clear destination disclosure. Do not include sample data in logs, crash reports, telemetry, or diagnostics.
10. **Least privilege.** Request only microphone access. Do not request camera, contacts, location, or unrelated capabilities for audio capture. Do not request background capture unless a separately designed and platform-compliant user feature requires it.
11. **Permission denial is not a product failure.** Keep playback, editing, offline project work, and unrelated functionality usable. Explain how the user can change system settings without repeatedly prompting after a permanent denial.
12. **No false consent cache.** Do not persist a boolean “permission granted” as an authority. Persist only non-sensitive UX state if needed; always query the OS again. Do not persist raw device identifiers as project identity.

## 3. Platform policy and current implementation status

The table describes the policy required for each target and the state of the current Level 7 capture implementation. Playback support does not imply microphone-capture support.

| Platform | Required permission and UX | Revocation / background behavior | Current Level 7 microphone capture |
|---|---|---|---|
| Windows desktop (Win32 / packaged) | For packaged apps, declare the microphone capability in the package manifest. For desktop apps, respect Windows Microphone access and “Let desktop apps access your microphone” privacy controls. WASAPI does not provide a general-purpose app-owned consent dialog for classic Win32 capture; never pretend that opening WASAPI is an application permission prompt. Tell users where to enable access when Windows blocks it. | Treat access-denied and endpoint activation failures as blocked capture; stop and surface a permission/device state if access is withdrawn or stream activation fails. Windows desktop privacy controls can apply at a broader desktop-app scope than one individual executable. | **Implemented:** Windows/WASAPI capture path. OS privacy enforcement is relied upon; there is no Level 7 permission preflight/prompt API yet. |
| macOS | Before capture, include a meaningful `NSMicrophoneUsageDescription` in the shipped app's `Info.plist`, enable the Audio Input entitlement, query/request AVFoundation microphone authorization at a user-initiated point, and wait for the result before opening input. Missing usage description/entitlement is a packaging defect, not a reason to bypass TCC. | Observe authorization changes and capture failures; stop on revocation. Do not assume permission survives user changes, app updates, or a new launch. | **Not implemented:** no native Level 7 microphone-capture provider. |
| iOS / iPadOS | Include `NSMicrophoneUsageDescription`; use AVFoundation authorization status/request APIs; request only after a clear user action and before configuring an input session. Do not attempt capture while status is not determined or denied. | Re-check before every start; stop on interruption, route/session failure, permission loss, and app lifecycle transitions that make capture invalid. Background recording is not implicit: it requires a specifically designed, user-visible, platform-compliant audio-session/background mode. | **Not implemented:** no native Level 7 microphone-capture provider. |
| Android | Declare `android.permission.RECORD_AUDIO` in the manifest and request it at runtime (dangerous permission) only when the user invokes microphone functionality. Check the current grant before each start. Explain denial and provide a settings route after permanent denial; do not loop permission prompts. | Honor one-time grants, while-in-use restrictions, foreground-service microphone prerequisites, Android 12+ global microphone privacy toggle and system indicators. Stop on revocation, sensor privacy disablement, service/lifecycle restrictions, or loss of permission. A silent input caused by the global toggle must not be presented as valid microphone data. | **Not implemented:** Android audio playback exists, but this AudioCaptureStream provider is Windows-only. |
| Linux desktop | For sandboxed desktop applications, use the supported desktop portal/PipeWire permission and node-grant flow; do not access ALSA/PulseAudio/PipeWire directly as a way around portal/sandbox restrictions. For unsandboxed distributions without a standard OS permission broker, show an explicit app-level explanation and capture control, document that the desktop may not provide per-app enforcement, and honor desktop/session policy. | Handle portal denial, closed portal sessions, PipeWire node removal, device loss, and session logout as stop/revoke events. Do not silently fall back to a direct device API after portal denial. | **Not implemented:** no native Level 7 microphone-capture provider. |
| Web / browser-hosted | Use `navigator.mediaDevices.getUserMedia({ audio: ... })` only in a secure context and eligible top-level origin (or explicitly delegated frame). The browser owns the permission prompt. Do not emulate permission with a custom boolean. Do not enumerate labels as though permission were granted. | Stop every acquired MediaStreamTrack on user stop, permission loss, page teardown, or feature closure; handle track `ended` and device changes. Browser and OS privacy controls remain authoritative. | **Not implemented:** no web capture provider. |

### Platform-specific clarifications

- **Windows:** classic desktop applications do not receive the same per-app permission prompt/list behavior as Microsoft Store apps. Windows provides global microphone access controls and a desktop-app access switch; organization policy may also block access. The WASAPI `Start` call is not a user-consent UX. A native access-denied HRESULT must remain visible as a blocked/denied outcome.
- **macOS:** TCC authorization is app-identity based. `NSMicrophoneUsageDescription` and the Audio Input entitlement are release/package requirements. System-audio capture on newer macOS releases is a separate capability and must not be conflated with microphone authorization.
- **iOS:** microphone authorization is distinct from audio-session configuration. A configured audio session is not proof of user authorization. Background operation must be justified by the actual audio product feature and declared platform capability.
- **Android:** manifest declaration alone is insufficient. Runtime permission is required. Android 11+ can grant one-time access; Android 12+ exposes microphone indicators and a device-wide sensor toggle. Microphone foreground services are subject to while-in-use restrictions and their own manifest/service requirements.
- **Linux:** desktop portal behavior varies by desktop environment and portal backend. A missing portal or unsupported portal version is an explicit unsupported/blocked state for sandboxed capture, not permission to bypass the sandbox.
- **Web:** browser permission is origin-scoped and may be constrained by Permissions Policy. A browser grant does not authorize server upload; network transmission requires a separate user-visible action.

## 4. Capture API integration contract

The current public `AudioCaptureStream::Start` method opens a native stream directly; it does not display a consent dialog or expose a cross-platform authorization query. Therefore:

- A caller must not expose a microphone-start path until its platform permission flow has completed successfully.
- On Windows, the caller must explain that the operating system controls access; the WASAPI open result is authoritative for whether a stream could be activated, not proof that a prompt was shown.
- Non-Windows callers must receive an explicit unsupported-backend result from the current provider. They must not report “permission granted” or “recording started” when no provider exists.
- A future permission API must represent authorization state separately from device enumeration and stream state, and must distinguish a user denial from a missing backend or device error.
- Native permission requests are asynchronous where the platform requires it. The API must not block the UI/audio callback waiting for the user. The stream may start only after the async request resolves to granted and a fresh authorization check succeeds.
- Permission results must not contain audio samples, persistent device IDs, account identity, or other unrelated personal data.

## 5. Recording and data handling

- Keep input samples in bounded memory owned by the active capture session. Define an explicit maximum queue size and overflow policy; never allow an unbounded capture queue.
- Do not write microphone samples to temporary files as a hidden side effect of device testing or diagnostics.
- If the user chooses recording, display recording state and destination before samples are committed. If recording is stopped or permission is revoked, finalize or discard the partial output according to an explicit product policy and report which outcome occurred.
- Do not upload, transcribe, analyze remotely, or share captured speech without a separate clear disclosure and user action.
- Logs may include permission state, backend name, native error code, and lifecycle timestamps, but never PCM, transcript text, or raw device identifiers.
- Crash recovery must not automatically resume microphone capture. The user must explicitly start a new session after restart.
- Device names may be displayed locally, but should not be sent in telemetry by default. Opaque device IDs are ephemeral selection tokens, not project metadata.

## 6. Required state transitions

```text
Idle
  -> UserInitiated
  -> PermissionCheck
       -> Denied / Restricted / Unsupported -> Idle (no stream)
       -> NotDetermined -> OSRequest -> Granted or Denied
       -> Granted -> DeviceOpen
  -> Capturing (visible indicator on)
       -> UserStop / Revoked / Interrupted / DeviceLost / AppSuspended
       -> StopNativeStream -> DrainOrDiscardBoundedQueue -> Idle
```

The implementation must make transitions observable and idempotent. Duplicate stop/revoke notifications must not double-release native resources. A failed permission request must never enter `Capturing`. Device recovery may reopen a stream only while the original user-authorized capture intent remains active and current OS authorization is still granted; recovery must not create a new permission grant or restart after the user stopped capture.

## 7. Verification requirements

Before a platform is marked as microphone-capture supported, its implementation must pass:

1. First-use permission request is shown only after the user invokes a microphone feature.
2. Grant starts capture; denial starts no stream and returns a distinct permission outcome.
3. Permanent denial does not cause repeated system prompts.
4. Permission is re-checked on a subsequent start and after app resume.
5. Revocation/global privacy switch/one-time grant expiry stops or invalidates capture and prevents further packets.
6. Stop is idempotent; device loss and interruption release resources safely.
7. Enumeration alone does not request permission or activate the microphone.
8. Playback remains usable when microphone permission is denied.
9. No samples, transcripts, or raw device IDs enter logs/telemetry.
10. Recording, file persistence, and network transmission each require their own explicit product-level authorization.
11. Background behavior follows the platform-specific restrictions and has a visible user-facing state.
12. Automated tests cover granted, denied, restricted, revoked, unsupported, device-lost, and stop-during-capture paths; hardware tests verify OS privacy settings on each supported OS release.

A platform must not be advertised as microphone-capture supported until the native permission handshake, revocation handling, packaging declarations, and tests are implemented. Documentation alone does not satisfy this gate.

## 8. Platform references

- Microsoft: [Turn on app permissions for your microphone in Windows](https://support.microsoft.com/en-us/windows/privacy/turn-on-app-permissions-for-your-microphone-in-windows).
- Microsoft: [Windows desktop apps and privacy](https://support.microsoft.com/en-gb/windows/privacy/windows-desktop-apps-and-privacy).
- Apple: [Requesting authorization to capture and save media](https://developer.apple.com/documentation/avfoundation/requesting-authorization-to-capture-and-save-media).
- Apple: [NSMicrophoneUsageDescription](https://developer.apple.com/documentation/BundleResources/Information-Property-List/NSMicrophoneUsageDescription).
- Android: [Request runtime permissions](https://developer.android.com/training/permissions/requesting).
- Android: [Explain access to more sensitive information](https://developer.android.com/training/permissions/explaining-access).
- freedesktop: [PipeWire portal integration](https://flatpak.github.io/xdg-desktop-portal/docs/pipewire.html).
- MDN: [MediaDevices.getUserMedia()](https://developer.mozilla.org/en-US/docs/Web/API/MediaDevices/getUserMedia).
