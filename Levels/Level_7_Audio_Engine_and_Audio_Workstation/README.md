# Level 7 — Audio Engine and Audio Workstation

## Purpose and ownership boundary

Level 7 is the single owner of GPlatform's audio domain. It owns audio execution, signal processing, mixing, voices, audio-specific automation, device recovery, audio quality diagnostics, and the platform-independent workstation session model.

The seven core audio systems are listed below. `Workstation/` is the additional System 90 project/session model, and `Integrations/` contains boundary adapters and product-level integration requirements; neither is counted as a core runtime audio system. These distinctions keep the seven-system inventory explicit without hiding real Level 7 modules.

A consumer level may submit requests, retain documented opaque handles or immutable snapshots, and consume results through published contracts. It must not create a competing audio engine, mixer, voice allocator, device manager, audio session authority, or audio resource registry.

## Seven core systems

| Core system | Canonical owner | Goal and responsibility | Build target / pattern | Direct dependencies |
|---|---|---|---|---|
| Audio engine and I/O | `Engine/` | Own engine initialization, playback/capture execution, stream/device interaction, timestamped capture packets, and the public audio service. | `GPlatformAudio` static library; C++20; platform backend selected by CMake; optional `GPlatformAudioScripting` shared C ABI and Android `GPlatformAndroidAudio`. | miniaudio headers; Foundation `MemoryResources`; `AudioDSP`; `AudioDeviceRecovery`; `AudioQualityDiagnostics`; native platform libraries. |
| Audio DSP | `AudioDSP/` | Own reusable signal-processing primitives and DSP chain behavior. | `GPlatformAudioDSP` interface target; C++20; header-oriented module. | C++20 standard library; no engine or UI dependency. |
| Audio mixing | `AudioMixing/` | Own mixer graph, buses, routing, sidechain, metering, gain flow, and mix/export operations. | `GPlatformAudioMixing` interface target; C++20; header-oriented module. | `GPlatform::AudioDSP`. |
| Voice management | `VoiceManagement/` | Own voice/source allocation, concurrency limits, scheduling, stealing/virtualization policy, and voice lifecycle. | Source is compiled into `GPlatformAudio` from the VoiceManagement-owned translation unit; public engine header remains in this system's `include/` tree. | Audio engine private implementation context; Foundation audio memory contracts. |

| Audio automation | `AudioAutomation/` | Own audio parameter automation semantics and safe delivery to audio controls. | `GPlatformAudioAutomation` interface target; C++20; header-oriented module. | C++20 standard library; no global command scheduler ownership. |
| Audio device recovery | `AudioDeviceRecovery/` | Own device-change/loss state, recovery decisions, retry/reconfiguration state, and structured recovery outcomes. | `GPlatformAudioDeviceRecovery` static library; C++20. | C++20 standard library; called by the engine through its public target. |
| Audio quality diagnostics | `AudioQualityDiagnostics/` | Own audio-specific quality measurements and diagnostic reporting without putting heavyweight work on the real-time callback. | `GPlatformAudioQualityDiagnostics` static library; C++20. | C++20 standard library; engine consumes its public target. |

The canonical public engine header is repository-relative at `Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/include/GPlatform/Audio/AudioEngine.hpp`; include it as `#include <GPlatform/Audio/AudioEngine.hpp>` through the VoiceManagement-owned public include root. No parallel root-level `include/` copy is part of the public API.

The implementation translation unit is owned by **VoiceManagement (System 65)** at the exact repository-relative path `Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/src/Audio/AudioEngine.cpp`. Its CMake source reference is deliberately published by `VoiceManagement/CMakeLists.txt` through the `GPLATFORM_AUDIO_VOICE_MANAGEMENT_SOURCE` variable using CMake's `PARENT_SCOPE` mechanism; its value is `${CMAKE_CURRENT_LIST_DIR}/src/Audio/AudioEngine.cpp`. The Level 7 `Engine/CMakeLists.txt` consumes `${GPLATFORM_AUDIO_VOICE_MANAGEMENT_SOURCE}` in the `GPlatformAudio` static-library source list. This variable is a build-integration reference, not a transfer of source ownership: VoiceManagement remains the sole owner of the translation unit, while `GPlatformAudio` is the library target that compiles it. Do not add a duplicate source entry or create a second engine implementation.

### Supporting Level 7 modules

- **`Workstation/` (System 90):** owns the project-bound, platform-independent, non-destructive workstation session and workspace model, including serialization of workstation-specific session/workspace state under the project audio namespace. It consumes the canonical project identity and asset references from Level 2; it does not own project identity, the canonical asset registry, Studio widgets, or application composition.
- **`Integrations/`:** contains audio-side adapters and the broader integration/product requirements. Adapters translate public contracts; they do not take ownership of the integrated domain.
- **`DOC/`:** contains qualification and operational specifications. Documentation does not certify a backend, codec, plug-in format, or device as supported.

## Ownership across levels

| Level | That level owns | Level 7 owns/provides |
|---|---|---|
| Level 1 — Foundation | Generic memory, threading, diagnostics and platform primitives. | Audio-specific behavior built on approved Foundation contracts. |
| Level 2 — Project, assets and content | Project identity/persistence, canonical asset references, registry, import, metadata, dependency extraction, cooking and durable derived-asset records. | Runtime audio resource use, decoding/playback behavior, audio validation and transient runtime caches for content resolved by Level 2. |
| Level 6 — Game runtime | Engine-wide lifecycle, game/session lifecycle, frame execution, input and subsystem orchestration. | Audio service lifecycle internals, audio clock/stream state, mixing, voices, DSP and device recovery. |
| Level 8 — Video editing | Video timeline/clips, composition, synchronization policy and video/offline rendering orchestration. | Audio samples, audio rendering/mixing, audio clock anchors and offline audio rendering service. |
| Level 9 — Screen recording | Screen capture, frame timing, recording orchestration, video encoding/muxing and final container validation. | Audio capture stream, PCM format/timestamps, audio device status and recovery. |
| Level 10 — Studio | Windows, widgets, interaction/presentation state and application composition. | Workstation session/workspace model and audio services through public APIs. |
| Level 11 — Commands and automation | Cross-level permissions, dependency graph, durable command history, transactional execution and scheduling. | Typed audio operations, audio-specific automation semantics and safe parameter application. |

The consumer owns its workflow and persistent data model; Level 7 owns audio behavior and runtime audio state. The normative call direction, timebase, lifetime, threading, failure, and verification rules are in [INTEGRATION_CONTRACTS.md](INTEGRATION_CONTRACTS.md).

## Dependency and real-time rules

- The Level 7 root `CMakeLists.txt` is the only build entry point for these systems. It adds the system directories in dependency order; do not configure a child system as an independent repository project.
- The principal dependency path is `AudioMixing -> AudioDSP`; `Engine -> AudioDSP + AudioDeviceRecovery + AudioQualityDiagnostics + Foundation MemoryResources`. Voice management is compiled as part of the engine implementation, not as a second engine library.
- `Workstation` is a separate static library and does not make the audio engine depend on Studio UI or project-storage internals.
- Consumers link exported targets (`GPlatform::Audio`, `GPlatform::AudioDSP`, `GPlatform::AudioMixing`, `GPlatform::AudioDeviceRecovery`, `GPlatform::AudioQualityDiagnostics`, `GPlatform::AudioWorkstation`, and the applicable automation target) and use owner-published include roots. They must not include private source paths or copy public headers.
- Level 7 must not depend on consumer-level implementations. Cross-level target dependencies must remain acyclic.
- Real-time callbacks must not perform file/network I/O, UI work, device discovery, command scheduling, blocking waits, unbounded allocation, or graph compilation. Control changes and expensive preparation use bounded non-blocking handoffs; queue-full and failure behavior must be observable.
- Voice-command overflow policy is explicit: normal updates are rejected with `QueueFull`/`QueueContended`; `Stop` uses a separately bounded reserved lane and is merged by a publication-safe sequence with normal commands. Reserved-lane saturation is also rejected and counted. Mute/group-mute operations are synchronous control-plane calls, while shutdown closes admission and reports pending command cancellation. See `INTEGRATION_CONTRACTS.md` for the normative policy and diagnostics.
- Durable project identity remains a Level 2 concern. Runtime handles are scoped to their engine/context and must not be persisted as asset identifiers.

## Build and test commands

Run from the repository root with an installed C++20 toolchain, CMake, and the repository-configured vcpkg toolchain. The vcpkg manifest and baseline pin miniaudio to 0.11.26; CMake rejects system/developer-local headers and verifies the version macros. Follow [DOC/MINIAUDIO_DEPENDENCY_POLICY.md](DOC/MINIAUDIO_DEPENDENCY_POLICY.md) for the reproducible restore command and update procedure. Use an out-of-source build directory.

### Standalone, cross-platform audio build with tests

```sh
cmake -S . -B build/audio \
  -DGPLATFORM_AUDIO_ONLY_BUILD=ON \
  -DGPLATFORM_BUILD_TESTS=ON \
  -DGPLATFORM_AUDIO_BUILD_TESTS=ON
cmake --build build/audio --config Release --parallel
ctest --test-dir build/audio -C Release --output-on-failure
```

The audio-only profile configures Level 7 without the Windows editor/player, renderer, or Level 6 runtime. The repository root enforces this boundary at configure time: it rejects renderer/runtime/Studio subdirectories and known runtime/editor targets if they enter the audio-only build graph. This is the recommended first verification path for audio changes. To build without tests, set `GPLATFORM_BUILD_TESTS=OFF` and `GPLATFORM_AUDIO_BUILD_TESTS=OFF`.

With audio tests enabled, CTest first runs `GPlatform.AudioMiniaudioDependencyPolicy`, which verifies that an arbitrary developer-local include path and a mismatched miniaudio version are rejected at configure time. It then runs `GPlatform.AudioCMakeGeneratorMatrix`. It discovers the host generators whose native tools are installed and performs a fresh audio-only configure, build, install, and isolated external-consumer configure/build/run for each detected generator. The matrix covers Ninja and Ninja Multi-Config, Unix Makefiles, NMake/MinGW Makefiles, Visual Studio 17 2022, and Xcode when each is available on the host; the generator used for the parent build is always included. A missing generator tool is not reported as a pass.

For an Android NDK configuration with `GPLATFORM_BUILD_TESTS=ON`, CTest registers `GPlatform.AudioAndroidCMakeGeneratorMatrix`. It reconfigures and builds the native Android graph with each detected NDK-compatible generator (Ninja and the host make generator, plus the parent generator), installs the native audio package, checks the exported Android target and public/transitive headers, then configures and builds the independent consumer with the same NDK toolchain, ABI, platform level, and STL. The cross-compiled consumer is deliberately not executed on the desktop host.

### Focused test selection

After configuring with both test options enabled, run the core suites by CTest name:

```sh
ctest --test-dir build/audio -C Release --output-on-failure \
  -R 'GPlatform\.(AudioStandalone|AudioCaptureContract|AudioDeviceBackendContract|AudioDSP|AudioMixing|AudioAutomation|AudioDeviceRecovery|AudioQualityDiagnostics)'
```

Run the workstation session/workspace suites separately:

```sh
ctest --test-dir build/audio -C Release --output-on-failure \
  -R 'GPlatform\.AudioWorkstation(Session|Workspace)'
```

The seven core system test ownership is:

| System | CTest test | Notes |
|---|---|---|
| Engine | `GPlatform.AudioStandalone`, `GPlatform.AudioCaptureContract`, `GPlatform.AudioDeviceBackendContract` | Playback conformance, capture behavior, and the platform-neutral device backend lifecycle contract; the standalone suite also exercises engine/voice behavior. |
| AudioDSP | `GPlatform.AudioDSP` | DSP chain tests. |
| AudioMixing | `GPlatform.AudioMixing` | Mixer graph/routing tests. |
| VoiceManagement | `GPlatform.AudioStandalone` | Voice behavior is compiled into the engine translation unit and verified through engine tests; it has no separate CMake test executable today. |
| AudioAutomation | `GPlatform.AudioAutomation` | Automation behavior tests. |
| AudioDeviceRecovery | `GPlatform.AudioDeviceRecovery` | Recovery state and lifecycle tests. |
| AudioQualityDiagnostics | `GPlatform.AudioQualityDiagnostics` | Quality metric and diagnostic tests. |

Workstation tests are `GPlatform.AudioWorkstationSession` and `GPlatform.AudioWorkstationWorkspace`. Do not claim a test exists for a system unless its target is actually registered by the relevant CMake configuration.

### Full Windows product build

The full editor/player configuration is Windows 10/11 x64 only. Configure from the repository root with the repository's supported dependency/toolchain setup and `-DGPLATFORM_BUILD_TESTS=ON`, then build and run CTest from that same out-of-source build directory. The standalone audio profile above is the portable Level 7-specific command and should not be replaced with an unverified platform-specific claim.

## Platform and support qualification

The presence of a platform branch or successful compilation is not proof of runtime or hardware support. Use [DOC/PLATFORM_QUALIFICATION.md](DOC/PLATFORM_QUALIFICATION.md) to record exact OS, architecture, compiler, dependency, backend, device/driver, negotiated stream format, test corpus, and evidence.

In particular:
- Windows, Apple, Android and Unix build/link paths are not automatically qualified hardware backends.
- The current Android path must not be described as AAudio-qualified; the qualification document records the OpenSL ES path as partial and physical-device evidence as missing.
- Do not advertise codec/container support based only on miniaudio being present. Decoder and encoder support are separate and require a format manifest and test corpus.
- Do not advertise VST3, CLAP, LV2 or Audio Unit hosting unless an actual host/ABI and its isolation tests exist.
- Accessibility and performance claims require the documented assistive-technology and benchmark evidence.

## Native backend assessment

- [Modern native audio backend assessment and qualification gate](DOC/NATIVE_AUDIO_BACKEND_ASSESSMENT.md)

## Related contracts and documents

- [Cross-level ownership and integration contracts](INTEGRATION_CONTRACTS.md)
- [Audio thread ownership and execution contract](DOC/THREAD_OWNERSHIP.md)
- [Audio integration product requirements](Integrations/README.md)
- [Device, format, plug-in, accessibility and performance qualification](DOC/PLATFORM_QUALIFICATION.md)
- [miniaudio dependency, licensing, supported backends and update policy](DOC/MINIAUDIO_DEPENDENCY_POLICY.md)
- [Platform-neutral audio device backend contract](DOC/AUDIO_DEVICE_BACKEND_CONTRACT.md)
- [Complete audio lifecycle state machines, allowed transitions, invalidation and failure semantics](DOC/AUDIO_STATE_MACHINE.md)
- [Audio source-file failure, truncation, mutation and decoder-recovery policy](DOC/AUDIO_SOURCE_FILE_FAILURE_POLICY.md)
- [Third-party miniaudio license notice](../../ThirdPartyNotices/miniaudio-LICENSE.txt)

## Verification and change acceptance

For every change, verify the owning system's unit tests, public API and CMake dependency direction. For cross-level changes, also verify the relevant integration contract: provider/consumer, data authority, public surface, lifetime, thread rules, timebase, failure/cancellation, capability/version behavior and integration tests.

A documentation update is not evidence that implementation or hardware qualification is complete. Record what was actually built, executed and qualified; never convert an unrun test or an untested platform into a passing claim.

## Microphone permissions and privacy

The normative cross-platform policy is [DOC/MICROPHONE_PERMISSION_AND_PRIVACY.md](DOC/MICROPHONE_PERMISSION_AND_PRIVACY.md). It defines just-in-time user intent, OS authorization, fail-closed denial/revocation handling, visible capture state, data minimization, and the platform support gate. Current implementation status is intentionally explicit: `Engine/AudioCaptureStream` provides Windows/WASAPI capture only; macOS, iOS, Android, Linux and Web microphone providers and their native permission handshakes are not implemented. Android playback support is not microphone-capture support. `AudioCaptureStream::Start` opens a stream and does not display a permission prompt, so callers must enforce the documented authorization flow before calling it.


## Runtime safety contracts

- [Audio handle ownership, concurrency, and engine lifetime](DOC/AUDIO_HANDLE_OWNERSHIP_AND_LIFETIME.md)
- [Voice priority, audibility, protected voices and deterministic stealing policy](DOC/VOICE_PRIORITY_AUDIBILITY_AND_STEALING_POLICY.md)
- [Voice concurrency scopes, multi-rule conflict resolution and live policy changes](DOC/AUDIO_CONCURRENCY_POLICY.md)
