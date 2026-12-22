# Audio Platform Qualification: Devices, Formats, Plug-ins, Accessibility and Performance

**Owner:** Level 7 — Audio Engine and Audio Workstation  
**Status:** Qualification specification and evidence protocol. No platform is certified by this document alone.  
**Scope:** Runtime audio engine and audio workstation; desktop, mobile and future platform adapters.  
**Normative rule:** A platform, device backend, media format or plug-in format is supported only when its required evidence is recorded and the applicable gates pass. A successful compile or the presence of a platform conditional in CMake is not qualification.

## 1. Qualification principles

1. Separate *implemented*, *buildable*, *runtime-tested*, *hardware-tested* and *qualified* states. Never collapse them into a single “supported” label.
2. Record exact OS build, CPU architecture, compiler/toolchain, engine revision, dependency revisions, backend, device/driver and negotiated stream format.
3. Test input and output independently, then full-duplex, hot-plug/recovery, suspend/resume and long-running operation.
4. Do not run disk, UI, network, plug-in discovery, blocking synchronization or unbounded allocation on the real-time audio callback.
5. Keep platform-native handles and SDK types behind Level 7-owned backend boundaries. Consumer levels must not implement duplicate device managers or plug-in hosts.
6. Treat missing evidence as **Not qualified**, not as a pass.

## 2. Current evidence snapshot

This snapshot is based on the repository tree and Level 7 files inspected for this change. It is not a substitute for CI or physical-device execution.

| Area | Evidence present in repository | Qualification status |
|---|---|---|
| Audio core | C++20 engine target; miniaudio include dependency; public playback/capture APIs; standalone and capture contract tests | Implemented foundation; platform matrix not qualified |
| Windows device path | Windows link libraries in `Engine/CMakeLists.txt`; miniaudio is the selected abstraction | Build configuration present; exact backend/driver/device evidence absent |
| Apple device path | CoreAudio, AudioToolbox, CoreFoundation and AudioUnit framework linkage | Build configuration present; macOS/iOS runtime evidence absent |
| Android device path | OpenSLES linkage and `AndroidAudioDevice` lifecycle adapter | Partial platform path; AAudio qualification and physical-device evidence absent |
| Linux/Unix device path | Unix link configuration and miniaudio abstraction | Build configuration present; ALSA/PipeWire/PulseAudio evidence absent |
| Media formats | No Level 7-owned format qualification registry or complete codec test corpus was identified in the inspected tree | Not qualified |
| Third-party plug-ins | No VST3, CLAP, LV2 or Audio Unit host/ABI implementation was identified in the inspected tree | Not implemented / not supported |
| Accessibility | No audio-workstation accessibility conformance suite was identified | Not qualified |
| Performance | Diagnostics and callback-oriented tests exist, but no reproducible cross-platform benchmark evidence set was identified | Not qualified |

**Important:** Do not infer format support from the use of miniaudio. Verify the exact decoder/encoder configuration compiled into the shipped binary, including optional codec macros and licensing obligations.

## 3. Hardware and device qualification

### 3.1 Required backend matrix

The following are target backend families to investigate and qualify, not claims of current support.

| Platform | Backend candidates | Required qualification cases |
|---|---|---|
| Windows 10/11 x64 | WASAPI shared; WASAPI exclusive only if intentionally exposed; event-driven and polling modes as applicable | Integrated audio, USB interface, Bluetooth output, USB hot-unplug/replug, default-device switch, sample-rate change, sleep/resume, device busy and permission/error paths |
| macOS (supported releases must be declared per release) | CoreAudio | Built-in output/input, USB interface, aggregate/multi-device where supported, device switch, sample-rate change, sleep/wake, full-duplex clock drift |
| Linux distributions (declare tested distro/kernel/audio server) | PipeWire, PulseAudio compatibility path, ALSA direct path where supported | Default and explicit device, server restart, device removal, permission denial, profile change, suspend/resume, multi-device behavior |
| Android (declare minimum/target API and device list) | AAudio low-latency path; OpenSL ES only as a documented fallback where required | Built-in speaker/mic, wired/USB audio where available, Bluetooth route changes, audio focus, permission denial/revocation, app background/foreground, call interruption, screen lock and process recreation |
| iOS/iPadOS (only if included in product support) | CoreAudio / AVAudioSession policy | Route changes, interruptions, permission, background policy, sample-rate/buffer renegotiation and supported device families |

For each backend, record: backend selected at runtime, native device ID, device name, driver/OS version, input/output channel capability, supported sample rates, negotiated sample rate, sample format, period/buffer frames, latency estimate, exclusive/shared mode, and any fallback taken.


### 3.1.1 Modern native backend assessment

The binding and qualification decisions for WASAPI shared/exclusive and event-driven operation, CoreAudio on macOS/iOS, AAudio with OpenSL ES fallback, and Linux PipeWire/ALSA are maintained in [NATIVE_AUDIO_BACKEND_ASSESSMENT.md](NATIVE_AUDIO_BACKEND_ASSESSMENT.md). That document defines one mandatory cross-backend conformance suite and native extensions. It is an assessment, not a support declaration; missing adapter, runtime, and physical-device evidence remains Not qualified.

### 3.2 Device test cases

Every backend must pass all applicable cases:

- Enumerate devices without blocking the audio callback; stable IDs must be distinguished from display names.
- Select an explicit input and output device; reject stale IDs safely.
- Negotiate sample rate, channel map and buffer size; expose the *actual* negotiated format to callers.
- Handle default-device changes and explicit-device removal without use-after-free, deadlock or silent permanent failure.
- Exercise full-duplex input/output and detect clock drift between independent devices.
- Handle unplug/replug, driver reset, audio-server restart, permission denial, suspend/resume, focus/audio-session interruption and route changes.
- Verify recovery backoff is bounded, cancellable and observable; no busy retry loop.
- Verify shutdown while callbacks, command producers and recovery are active.
- Confirm no callback touches UI, disk, logging sinks, network, plug-in discovery or blocking locks.

### 3.3 Physical hardware evidence

A hardware run is not complete unless it includes at least one physical device per claimed backend family and records the device/driver identity. Virtual loopback devices are useful for automation but cannot replace physical qualification. Include at least one integrated device and one external USB interface on desktop platforms; include a representative low-, mid- and high-tier Android device for any Android claim.

## 4. Audio format and codec qualification

### 4.1 Separate container, codec and PCM capability

The product must distinguish:
- **Container/file type** (for example WAV, AIFF, CAF, FLAC, Ogg, MP4/M4A).
- **Encoded audio codec** (for example PCM integer/float, FLAC, Vorbis, Opus, AAC, MP3).
- **Runtime PCM format** (sample representation, rate, channel layout and frame count).
- **Export encoder** versus **import/decoder**. Supporting decode does not imply encode support.

Do not publish a format as supported until the implementation and the relevant test corpus prove it.

### 4.2 Required test corpus

For each implemented decoder/encoder, test:
- Valid small and large files; mono, stereo and supported multichannel layouts.
- Integer and floating-point PCM, all implemented bit depths, and supported sample rates.
- Truncated headers/data, corrupt frames, invalid metadata, unsupported codec profile, oversized dimensions/duration and malformed channel maps.
- Empty files, zero-length streams, very short clips, long-duration streams and seek near start/middle/end.
- Unicode filenames, non-ASCII metadata, long paths and missing/unavailable source files.
- Deterministic decode/encode behavior where the codec permits it; otherwise define numerical tolerances and compare decoded PCM using documented metrics.
- Round-trip tests where encode and decode are both implemented; measure peak error, RMS error and clipping.
- Fuzzing or mutation tests for parsers and resource limits; malformed input must not crash, hang or cause unbounded allocation.

### 4.3 Format manifest

Maintain a machine-readable manifest alongside the implementation with one row per container/codec/direction:
- canonical format and codec identifiers;
- decoder and/or encoder implementation and dependency/version;
- enabled build flags and platform restrictions;
- sample-rate, bit-depth, channel and metadata limits;
- streaming and seeking support;
- licensing/patent notice and redistribution obligations;
- test corpus IDs, expected results and qualification status.

Until this manifest and corpus exist, the repository must not advertise a broad “professional format support” claim.

## 5. Plug-in qualification and security

### 5.1 Current boundary

The inspected Level 7 tree does not establish a third-party plug-in host or a stable plug-in ABI. Therefore VST3, CLAP, LV2 and Audio Unit must not be advertised as supported. A DSP chain or built-in effect is not a third-party plug-in host.

### 5.2 Requirements before introducing a host

Any future host must be Level 7-owned and must specify:
- supported plug-in standards and exact versions per OS/architecture;
- ABI, discovery, scanning, metadata, parameter/state serialization and compatibility policy;
- in-process versus out-of-process isolation and crash containment;
- sandbox permissions, filesystem/network access policy and signed/trusted plug-in policy;
- real-time safety declaration and enforcement strategy;
- deterministic lifecycle: scan, instantiate, activate, deactivate, reset, suspend, restore, unload;
- latency reporting and compensation, sample-rate/block-size negotiation, channel layouts and sidechain buses;
- automation, preset/state migration, missing-plug-in behavior and project portability;
- license compliance and redistribution boundaries.

Plug-in scanning and loading must never occur on the real-time callback. A plug-in crash or invalid state must not corrupt the engine or project. Untrusted plug-ins should be isolated in a worker process before being considered safe for production.

### 5.3 Plug-in test gates

Test malformed descriptors, crashes during scan/activation/process/deactivation, hangs, NaN/Inf output, denormal-heavy output, oversized latency, invalid channel layouts, sample-rate changes, state corruption, missing binaries, architecture mismatch and concurrent project close. Verify bounded recovery and clear diagnostics.

## 6. Accessibility qualification

Accessibility is a product requirement for the workstation UI and all exposed audio controls. Level 7 owns semantic audio state and command semantics; Level 10 owns UI widgets, focus, presentation and assistive-technology integration.

Required checks:
- Every interactive control has a stable accessible name, role, value and state; labels are not conveyed by color alone.
- Full keyboard operation for transport, track selection, editing, mixer navigation, routing, plug-in parameters (when implemented), dialogs and undo/redo.
- Visible focus, logical focus order, no keyboard traps, and predictable focus restoration after dialogs and device changes.
- Screen-reader announcements for transport state, recording state, mute/solo/arm, selected track, device loss/recovery, clipping/overload and validation errors.
- Waveform, meters and automation lanes have non-visual alternatives: textual values, navigable markers, summaries and keyboard-editable numeric controls.
- Configurable scaling and high-contrast behavior; text and control contrast must meet WCAG 2.2 AA where applicable.
- Motion/animation can be reduced; no critical state depends on transient animation.
- Color-blind-safe meter/clip/selection states use shape, text or pattern in addition to color.
- Accessible error recovery: errors identify the affected device/track/operation and expose a keyboard reachable next action.

Test with Windows Narrator/NVDA, VoiceOver on Apple platforms and TalkBack on Android when those platforms are claimed. Record OS/AT versions, test scenario, result and defects. Automated UI checks supplement but do not replace assistive-technology runs.

## 7. Performance and reliability qualification

### 7.1 Baseline test profiles

Use fixed, versioned workload profiles and report hardware, OS, build type, sample rate, buffer frames, channel count, active voices, DSP graph, plug-in count (zero until a host exists), stream duration and thermal/power state.

At minimum:
- **P0 idle/transport:** start, stop, pause, seek and device switch.
- **P1 playback:** 1, 32, 128 and 512 active voices, where configured limits permit.
- **P2 DSP:** increasing graph depth and effect count with documented cost.
- **P3 full-duplex:** simultaneous capture and playback with resampling.
- **P4 stress:** CPU contention, memory pressure, slow disk/asset decode and UI load.
- **P5 soak:** continuous playback/capture for at least 60 minutes, including one device interruption/recovery.
- **P6 lifecycle:** repeated initialize/shutdown, project open/close and suspend/resume cycles.

### 7.2 Mandatory measurements

Report callback execution time p50/p95/p99/p99.9/max; callback deadline misses; output underruns and input overruns; device recovery count and duration; CPU by audio thread and process; resident/peak memory; allocations on the callback (must be zero); queue high-water marks and rejected commands; end-to-end input monitoring latency; and thermal throttling where applicable.

### 7.3 Initial release gates

These are engineering acceptance thresholds, not claims about current performance. A platform profile may define stricter limits, but must not weaken the callback safety invariants.

| Metric | Initial gate |
|---|---|
| Real-time callback allocations, blocking waits, file/network/UI access | Zero |
| Callback execution time | p99.9 at or below 50% of the callback period under the declared nominal workload |
| Callback deadline misses / underruns / overruns | Zero during the 60-minute nominal soak; any stress-induced event must be counted and explained |
| Recovery after transient device loss | No crash/deadlock; bounded retry and successful recovery or explicit terminal error |
| Resource growth | No monotonic unbounded growth during soak or lifecycle loop |
| Invalid/corrupt media and plug-in input | No crash, hang or unbounded allocation |
| Audio quality | No unintended clipping, NaN/Inf propagation or discontinuity beyond the documented test tolerance |

Do not compare performance across machines using raw CPU percentages alone. Publish normalized workload and hardware details, and retain percentile distributions rather than averages only.

## 8. Evidence record and release decision

Store one evidence record per platform/backend/device profile. Each record must contain:
- qualification ID and date;
- commit SHA and build configuration;
- OS/device/driver/toolchain/dependency versions;
- exact test suite and corpus revisions;
- commands and environment variables used;
- raw logs and benchmark output;
- pass/fail per gate, known limitations and linked defects;
- reviewer and release decision.

Use these states:

| State | Meaning |
|---|---|
| Not implemented | Required capability does not exist |
| Implemented | Code exists; no complete qualification evidence |
| Build verified | Target compiles and links in the named environment |
| Runtime verified | Automated tests pass on the named runtime |
| Hardware verified | Physical-device cases pass |
| Qualified | All applicable gates and evidence records are reviewed and accepted |
| Unsupported | Explicitly not provided by the product |

A release note may claim support only for profiles in **Qualified** state. Requalification is required after changes to backend, compiler, OS support range, audio dependency, codec configuration, plug-in ABI, callback scheduling or memory model.

## 9. Ownership and integration

- **Level 7:** owns device/backend contracts, audio format behavior, codec integration, plug-in host (if added), real-time safety, audio diagnostics and performance acceptance.
- **Level 2:** owns project asset identity, import/cooking, source-file persistence and asset metadata. It must not own runtime audio device or plug-in execution.
- **Level 6:** owns game/runtime lifecycle and forwards lifecycle/interruption events through Level 7 contracts.
- **Level 8/9:** own video and recording workflows; Level 7 supplies audio streams, sample timestamps and audio rendering/capture contracts.
- **Level 10:** owns accessible workstation UI and assistive-technology behavior while consuming Level 7 semantics.
- **Level 11:** owns cross-level command permissions/history; Level 7 owns audio-specific command semantics.

## 10. Completion checklist

- [ ] Backend matrix filled with actual tested OS/device/driver profiles.
- [ ] Physical-device qualification records accepted for every claimed platform/backend.
- [ ] Format manifest and malformed/round-trip corpus committed.
- [ ] Plug-in support explicitly marked unsupported until a host and its isolation tests exist.
- [ ] Accessibility tests completed with named assistive technologies.
- [ ] Performance profiles, raw measurements and release gates pass.
- [ ] Reproducible test commands are documented and executable in the relevant build configurations.
- [ ] README and release support claims match the evidence records.
