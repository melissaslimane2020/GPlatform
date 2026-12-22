# Level 7 — Audio Engine and Audio Workstation

## Purpose and sole ownership

Level 7 is the canonical owner of GPlatform's audio domain. It owns audio engine execution, DSP, mixing/routing, voice management, audio-specific automation, audio device recovery, audio quality diagnostics and the platform-independent audio workstation session model.

Other levels consume Level 7's public contracts. They do not create duplicate audio engines, mixers, voice managers, device managers, audio session models or audio resource registries.

This README describes the current system ownership layout. The cross-level contract is normative at [INTEGRATION_CONTRACTS.md](INTEGRATION_CONTRACTS.md). The broader adapter/product requirements remain in [Integrations/README.md](Integrations/README.md).

## Systems in this level

| System | Ownership and responsibility |
|---|---|
| `Engine/` | Audio engine API, playback and the Level 7-owned `AudioCaptureStream` provider (device enumeration, microphone/loopback capture and timestamped PCM packets) |
| `AudioDSP/` | Audio signal processing primitives and processing behavior |
| `AudioMixing/` | Production mixer graph, routing, buses, sidechain, metering and mix/export operations |
| `VoiceManagement/` | Audio voice/source allocation, concurrency limits and voice lifecycle |
| `AudioAutomation/` | Audio parameter automation and safe delivery to audio controls |
| `AudioDeviceRecovery/` | Audio device loss/change detection, stream recovery and reconfiguration |
| `AudioQualityDiagnostics/` | Signal/runtime quality measurements and diagnostics |
| `Workstation/` | Project-bound, platform-independent and non-destructive audio workstation session/workspace model |
| `Integrations/` | Audio-side adapters that expose Level 7 capabilities through other platform contracts without transferring domain ownership |

## Cross-level ownership

| Consumer | Consumer owns | Level 7 provides |
|---|---|---|
| Level 2 — Project/Asset/Content | Project identity, canonical asset references, registry, import, metadata, dependency extraction, cooking and durable asset records | Audio runtime resource creation/use and audio-domain validation from Level 2-resolved content |
| Level 6 — Game Runtime | Engine-wide lifecycle, game/session lifecycle, frame execution and input | Audio service, mixing, voices, audio clock/stream state and device recovery |
| Level 8 — Video Editing | Video timeline/clips, video composition, audio/video synchronization policy and video/offline rendering | Audio sample execution, mixing, audio clock anchors and offline audio rendering service |
| Level 9 — Screen Recording | Screen capture, frame timing, recording orchestration, video encoding/muxing and MP4 validation | Audio input stream/capture, PCM format and sample timestamps, device status/recovery |
| Level 10 — Studio UI | Windows, widgets, interaction/presentation state and application composition | Workstation session/workspace model and audio services through public APIs |
| Level 11 — Commands/Automation | Cross-level command permissions, dependency graph, durable history, transactional execution and scheduling | Typed audio operations, audio-specific automation semantics and safe parameter application |

The consumer owns its workflow and data model; Level 7 owns the audio behavior and runtime state. See the normative integration contract for call direction, lifecycle, clock domains, errors, thread rules, forbidden coupling and tests.

## Build and public API rules

- The Level 7 `CMakeLists.txt` is the owner-level build entry point and adds the system subdirectories.
- Consumers must link the exporting public target and use owner-published include roots. They must not include private source paths or copy public headers.
- Audio engine and Workstation public interfaces remain under their owning system's `include/` tree.
- Audio provider adapters may live under `Integrations/`; consumer-specific workflow adapters belong to the consumer level.
- No consumer may make Level 7 depend on its implementation. Cross-level target dependencies must remain acyclic.
- Audio callbacks remain non-blocking and free of I/O, UI, command scheduling, unbounded allocation and waits.

## Platform qualification

The normative qualification protocol for physical devices/backends, audio containers and codecs, third-party plug-ins, accessibility and performance is [DOC/PLATFORM_QUALIFICATION.md](DOC/PLATFORM_QUALIFICATION.md).

The protocol distinguishes implemented code from build-, runtime- and hardware-verified capabilities. A platform or format must not be advertised as supported until its evidence record passes the applicable gates. The presence of miniaudio or a platform-specific CMake branch is not proof of complete device qualification, and built-in DSP is not proof of a third-party plug-in host.

## Verification

Unit tests belong to the system that owns the behavior. Cross-level tests must be explicitly labelled as integration tests and cover the matrix in [INTEGRATION_CONTRACTS.md](INTEGRATION_CONTRACTS.md).

At minimum, changes affecting a boundary must verify ownership, public API use, lifetime, thread-safety, timebase conversion, cancellation, failure propagation, CMake direction and the relevant integration tests. Documentation alone does not certify implementation completion.
