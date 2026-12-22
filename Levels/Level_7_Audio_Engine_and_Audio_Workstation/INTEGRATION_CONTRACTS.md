# Level 7 — Cross-Level Ownership and Integration Contracts

**Status:** Normative architecture contract  
**Owner:** Level 7 — Audio Engine and Audio Workstation  
**Applies to:** Levels 2, 6, 8, 9, 10 and 11  
**Branch baseline:** `main`

This document defines the authoritative ownership and integration boundaries for audio across GPlatform. It complements the product-level requirements in `Integrations/README.md`; it does not claim that every capability described here is already implemented. A contract is normative, while implementation status must be demonstrated by code and tests.

## 1. Governing ownership rule

**Level 7 is the sole owner of audio-domain behavior and runtime audio resources.** This includes the audio engine, audio DSP, mixing/routing, voice management, audio-specific automation, device recovery, audio quality diagnostics, and the platform-independent audio workstation session model.

A consumer level may request audio operations, retain opaque handles or immutable snapshots, provide timestamps and source references, and observe results. It must not create a second authoritative audio engine, mixer, device manager, voice allocator, audio session state machine, or audio resource registry.

Ownership is not transferred by integration. The level that owns a project, timeline, capture session, UI, or command remains its owner. Level 7 owns the audio side of the boundary only.

### 1.1 Level 7 owned systems

| Level 7 system | Canonical responsibility | Must not become |
|---|---|---|
| `Engine/` | Audio engine API, playback/capture execution and audio device stream interaction | Game/Studio application lifecycle owner |
| `AudioDSP/` | Audio processing primitives and processing graph behavior | Video effects or generic timeline processing |
| `AudioMixing/` | Mix graph, buses, routing, gain, metering and mix/export behavior | Project asset database or video timeline |
| `VoiceManagement/` | Runtime voice/source allocation, voice limits and voice lifecycle | Game session or scene owner |
| `AudioAutomation/` | Audio parameter automation semantics and delivery to audio controls | Global command scheduler or editor UI |
| `AudioDeviceRecovery/` | Device change/loss detection and audio stream recovery | Platform window/message pump or application restart owner |
| `AudioQualityDiagnostics/` | Audio signal/runtime quality metrics and reports | Heavy analysis in the real-time callback |
| `Workstation/` | Project-bound, non-destructive audio workstation session/workspace model | Audio editor widgets or application composition |
| `Integrations/` | Audio-side adapters and translations to external domain contracts | A second source of truth for any integrated domain |

The current Level 7 build file includes the above systems through its subdirectories. New systems must be added to the owner Level 7 build graph and documented here before consumers depend on them.

## 2. Contract shared by every integration

Every cross-level audio integration must specify all of the following:

1. **Provider and consumer:** exact owning system and consuming system, not merely level numbers.
2. **Data authority:** which side owns persistent data, runtime state, identifiers and schema.
3. **Public surface:** owner-published header/target or a versioned message contract. No consumer may include private implementation headers.
4. **Lifetime:** creator, owner, valid-use interval, invalidation, shutdown and stale-handle behavior.
5. **Threading:** permitted calling threads, callback restrictions, synchronization and queue capacity.
6. **Time:** clock domain, unit, sample/frame rate, timestamp origin and conversion authority.
7. **Failure:** structured error, cancellation, retry policy and recovery owner.
8. **Version/capabilities:** required and optional capabilities and behavior when unsupported.
9. **Verification:** owner unit tests and explicitly labelled cross-level integration tests.

An integration that omits any of these is not production-ready. Consumers must receive structured failures rather than silent fallback, fake success or dropped state.

### 2.1 Real-time safety

The audio callback and other real-time audio execution paths must not perform file or network I/O, wait on a mutex/future/promise, call UI code, run command scheduling, load assets, discover devices, compile DSP graphs, or perform unbounded allocation.

Cross-level requests enter through a bounded, non-blocking control/data handoff. Graph changes, device changes, resource loading and expensive diagnostics are prepared on non-real-time threads and published through a safe handoff. Queue-full behavior must be explicit and observable; it must never corrupt the stream or silently claim that a command was applied.

Queue-full behavior is defined per command class, not left to caller convention:

- Normal voice-control updates (play, pause, volume, pitch and position) use the bounded normal lane. A full lane returns `QueueFull`; producer CAS contention returns `QueueContended`. Neither result is an accepted command, and callers must not report success or assume eventual application.
- Voice `Stop` requests use a separately bounded reserved lane with the same configured capacity. Saturation of normal traffic therefore cannot consume the Stop reserve. Both lanes are merged by the engine-assigned monotonic command sequence, preserving submission order across the lanes. If the reserved lane itself is full, submission returns `QueueFull` and increments both the aggregate queue-full counter and `criticalQueueFull`; this is an explicit failure, never a silent drop.
- Accepted commands are deferred, not discarded, when a consumer batch reaches its configured processing limit. `deferredBatches` records this condition. Accepted means queued, not executed.
- Bus and voice-group mute operations are synchronous control-plane operations protected by the engine control mutex; they do not enter either bounded voice-command queue and therefore do not have a queue-overflow path. Their boolean result must be checked by the caller.
- Shutdown closes producer admission and waits for active producers/consumers before resetting either queue. Any accepted but unprocessed commands are counted in `cancelledOnShutdown`; shutdown cancellation is not reported as execution.

`GetVoiceCommandQueueStats()` exposes aggregate depth/capacity, queue-full and contention counts, rejected/executed counts, deferred batches, shutdown cancellations, high-water occupancy, plus the reserved Stop lane's submitted/full/depth/capacity values. Queue depth is an approximate diagnostic snapshot only and must not be used as an admission or correctness check.

### 2.2 Resource and reference semantics

- Persistent project asset identity is not an audio-engine handle.
- An audio runtime handle is scoped to the owning engine/context and its documented lifetime; it is not a durable project identifier.
- Consumers may retain opaque handles and immutable snapshots, but may not free Level 7 resources or assume that a handle survives engine/device/context recreation.
- Cross-level messages must carry stable correlation/session identifiers and generation information where stale messages could otherwise affect a new session.
- Source files and project assets remain immutable during playback, preview, analysis and recording unless an explicit Level 2-owned edit/import transaction says otherwise.

### 2.3 Callback context and runtime-object lifetime

Every object reachable from a real-time callback must remain alive until the callback has completed its final access. This includes the callback owner/context, engine state, device user data, graph nodes, DSP chains and transition descriptors, scratch/sample buffers, and any voice or bus state reachable through callback-owned pointers.

The implementation follows these rules:

- A callback context is published as one logical generation. Replacing or clearing it first closes callback admission, drains callbacks that already acquired a reader lease, updates the context/function pair while no reader can observe either value, and only then reopens admission. A standalone reader counter is not sufficient: a control thread could observe zero immediately before a new callback increments it.
- Callback admission and reader ownership use one lock-free atomic gate. The closed bit prevents new readers from entering while the remaining bits count callbacks already admitted. The real-time callback never waits; if admission is closed, it emits a silent block and returns.
- The control thread may wait for admitted readers to drain. It must never hold a lock that an admitted callback could need while waiting for that drain.
- Device callback pUserData remains owned by the engine state until the native device has been stopped and uninitialized. Device and notification callbacks must be quiescent before their user data, device context, or engine state is destroyed.
- Graph nodes and their referenced buffers/chains are detached or made unreachable only after device callback execution has stopped. DSP chain replacement retains retired chains until the callback reader set is quiescent and no transition descriptor references them.
- Shutdown closes producer/callback admission before teardown, drains admitted producers/readers, stops and joins the native device callback, uninitializes graph nodes, and only then releases graph buffers, DSP chains, buses, voices, and engine state.
- Device recovery is serialized with shutdown and reinitialization. A device generation change invalidates stale device-scoped observations; it does not invalidate the engine-owned graph or callback context unless the engine itself is shut down.
- Concurrent public control operations are serialized by the engine lifecycle/control mutex. No operation may publish a new device, callback context, or graph generation after shutdown has closed admission. Reinitialization resets admission only after the prior generation has been fully retired.

The verification contract must include both the ordering of these transitions and a concurrent callback-context replacement test that proves the previous context is not destroyed while a callback still holds it. Static source checks complement, but do not replace, runtime stress/sanitizer testing on supported device backends.
### 2.4 Engine frame clock, monotonicity and exhaustion

The timeline-source engine frame clock is a 64-bit unsigned frame position owned by Level 7. It advances by complete callback frame counts using a checked atomic compare/exchange; callback duration is never accumulated through rounded wall-clock values.

- Valid positions are 0 through UINT64_MAX - 1. UINT64_MAX is reserved as the terminal exhausted sentinel and is never exposed as a valid frame position.
- An advance is all-or-nothing. If the complete callback block would exceed the maximum valid position, the clock atomically enters the exhausted state and rejects that block. It never wraps to zero, clamps silently, or publishes a partial range.
- The render-path implementation requires `std::atomic<uint64_t>::is_always_lock_free`; unsupported targets fail at compile time rather than silently introducing a blocking library lock into the real-time callback.
- Once exhausted, all later advances fail, including zero-length advances. Timestamped PCM callbacks are not invoked with an ambiguous frame; their output is zero-filled. The clock remains exhausted for the lifetime of that engine timeline generation.
- TryGetTimelineMixFramePosition returns false on exhaustion and clears its output. The legacy value-returning getter returns UINT64_MAX as the explicit sentinel; callers requiring a valid timestamp must use the checked getter.
- Reset to zero is permitted only during engine/timeline initialization after callback admission is closed and in-flight callbacks have quiesced. Device recovery does not reset the engine timeline clock.
- The clock's epoch is the lifetime of the timeline-source engine generation. It is not a wall clock, device-output clock, workstation timeline, or persistent project timestamp. Cross-domain mapping must continue to use explicit AudioClockMapping anchors and rational sample rates.
- Overflow is a terminal, observable failure, not a supported wraparound interval. Consumers must stop timestamp-dependent scheduling and recreate the owning engine/timeline generation through its lifecycle contract; they must not infer a new epoch from a zero value.

The reserved sentinel keeps the clock representation unambiguous without a second atomic flag. A frame advance that reaches the last valid position is accepted; the next positive advance exhausts the clock. No callback is allowed to observe a repeated or wrapped frame number.

## 3. Level 7 ↔ Level 2 — Projects, assets and content management

### 3.1 Ownership

**Level 2 owns:** project identity and persistence; canonical `AssetReference`, `ProjectId`, `RegistryNamespace` and `AssetType`; asset records and registry snapshots; import; dependency extraction; cooking/export; media metadata extraction; asynchronous media processing; and resource-management workflows.

**Level 7 owns:** audio runtime resources created from resolved content; audio decoding/playback/capture behavior within its public audio services; audio-specific processing; audio session state; and audio workstation runtime/session behavior.

### 3.2 Required integration flow

1. Level 2 imports, identifies, records and resolves an audio asset using its canonical asset contracts.
2. Level 2 supplies a validated asset reference plus the resolution/cooked-resource information required by the consuming audio operation.
3. Level 7 requests or consumes the resolved content through the published Level 2 contract. It may create a runtime audio resource/stream, but must not mint a competing durable asset ID or write a parallel asset registry.
4. Level 7 reports runtime load/format/device errors with the source asset reference and correlation ID. Level 2 remains responsible for project-level missing-asset, rebind, import and persistence decisions.
5. Derived waveforms, peaks, previews, converted files or other persistent derivatives must be registered through Level 2's asset/content workflow. Level 7 may own transient analysis buffers and runtime caches, but not an unregistered durable project asset.

### 3.3 Forbidden coupling

- Level 7 must not parse or mutate Level 2 project documents or registry storage directly.
- Level 2 must not link against Level 7 internals to implement import, metadata extraction, dependency extraction or cooking.
- A filesystem path, filename or transient runtime handle must not replace `AssetReference` as durable identity.
- Level 7 must not silently modify source audio during playback, preview, analysis or non-destructive editing.
- Neither level may create duplicate public asset-reference types.

### 3.4 Failure and lifecycle

A missing, stale or invalid asset reference is a Level 2 resolution/content error surfaced by Level 7 as a structured load failure. Unsupported audio format, decoder failure, stream exhaustion and device/runtime failures are Level 7 audio errors. Cancellation must be propagated without publishing a partially initialized resource. Level 7 releases its runtime resource; Level 2 controls project-record changes and persistent cleanup.

## 4. Level 7 ↔ Level 6 — Engine runtime and game execution

### 4.1 Ownership

**Level 6 owns:** `EngineRuntime`, `GameRuntime`, `GameSessionController`, frame execution, input state, game/session lifecycle, engine subsystem ordering and application-facing runtime orchestration.

**Level 7 owns:** audio engine initialization internals, audio callback/device lifecycle, mix/DSP state, voice allocation, audio resource lifetime, audio-specific automation and device recovery.

Level 6 decides when an audio service is required by an engine/game/session and orchestrates the service through its public contract. Level 7 decides how the audio service safely starts, runs, recovers and stops.

### 4.2 Runtime contract

- Level 6 registers/starts the Level 7 audio service through the established subsystem/service boundary; the existing `Integrations/Foundation/AudioSubsystemAdapter` is an audio-side adapter, not a replacement for Level 6's engine lifecycle owner.
- `GameRuntime` and `GameSessionController` use Level 7 public APIs or a thin Level 6-owned adapter. They must not include audio private headers or own a second mixer/voice/device state store.
- A game session receives audio context/voice/resource handles scoped to that session. Session generation changes invalidate stale session-scoped requests and callbacks.
- Frame execution may submit bounded audio control requests and consume non-blocking snapshots. It must not wait for the audio callback, device I/O or an audio render completion.
- Audio playback time is not derived from render-frame cadence. Level 7 reports the audio sample clock/position; Level 6 may correlate it with game/session timing but must not synthesize a competing audio clock.

### 4.3 Startup and shutdown ordering

Startup: Level 6 initializes the required platform/foundation services, then initializes the Level 7 audio service and validates its capabilities before exposing audio-dependent game features. Audio unavailability may be non-fatal only when the selected game/session profile explicitly permits silent operation; the capability failure must remain visible.

Shutdown: Level 6 first prevents new session audio submissions and stops session producers; Level 7 then stops/flushes or safely retires voices according to the documented bounded policy, stops the stream/device callback, waits for callback quiescence on a non-real-time thread, and releases audio resources. Level 6 must not destroy session state while audio callbacks can still access it.

Device loss/recovery is executed by Level 7 and reported to Level 6. Level 6 may change game/session state or notify the host, but must not implement a parallel device-recovery loop.

### 4.4 Forbidden coupling

No Level 6 frame loop, GameRuntime, GameSessionController or EngineRuntime may duplicate audio mixing, voice allocation, DSP graph execution or device management. Level 7 must not own game session, scene, input or engine-wide subsystem lifecycle.

## 5. Level 7 ↔ Level 8 — Video editing and audio/video synchronization

### 5.1 Ownership

**Level 8 owns:** video project/timeline semantics, video clips and their edit operations, video composition, video decode/playback scheduling, offline video rendering, and the cross-media synchronization policy implemented by `AudioVideoSynchronization`.

**Level 7 owns:** audio sample production/consumption, audio rendering and mixing, audio device interaction, audio processing, and audio-specific resource/session behavior.

Level 8 owns the editorial timeline and synchronization coordinator. Level 7 owns the audio sample clock and the audio output/input execution. Neither side may claim the other's clock or data model.

### 5.2 Synchronization contract

- Level 8 supplies timeline positions and timestamped audio work using an explicit timebase/rational rate and a documented conversion contract.
- Level 7 supplies audio sample rate, sample-frame position, stream latency/clock anchors and stream status through a read-only/non-blocking snapshot.
- Level 8's synchronization coordinator maps the project/timeline clock to the Level 7 audio sample clock. It owns drift estimation and audio/video presentation policy for the video-editing session.
- Audio blocks and video frames carry presentation timestamps and durations. Conversion must be deterministic and must not repeatedly round through an imprecise floating-point time value.
- During preview with active audio output, video scheduling follows the synchronization policy and must not stall or rewrite the audio stream merely to compensate for a late video frame.
- Offline export uses the project timeline timebase and deterministic sample/frame calculations. It must not depend on wall-clock time, UI refresh or the physical audio device clock.
- Level 8 may request offline audio rendering/mix output from Level 7 through an explicit export contract. Level 7 returns a result/status and output artifact reference; Level 8 owns the video export orchestration and final muxing.

### 5.3 Forbidden coupling

- Level 8 must not implement a second audio mixer, audio device manager, voice manager or DSP engine.
- Level 7 must not own video clips, video composition, video frame scheduling or the video editor timeline.
- Neither side may assume that UI frame rate equals project time or audio sample time.
- Audio/video synchronization must not be implemented as a second independent clock hidden in the audio engine.

## 6. Level 7 ↔ Level 9 — Screen recording and content creation

### 6.1 Ownership

**Level 9 owns:** screen/window capture orchestration, frame capture/timing, recording-session coordination, video encoding/container assembly and MP4 validation.

**Level 7 owns:** audio input-device discovery and capture stream behavior, PCM format/sample timestamps, input monitoring where supported, audio stream health and device recovery.

The Level 9 recording session coordinates the overall capture. It does not become the audio capture engine. Level 7 provides audio capture as a source; Level 9 decides how the source is synchronized with captured video and included in the recording output.

### 6.2 Capture contract

- Level 9 requests a microphone or output-loopback source through Level 7's `AudioCaptureStream`, with an explicit sample rate/channel layout and an opaque device identifier. Stream lifetime is controlled by `Start`/`Stop`; the consumer does not own native device handles.
- Level 7 enumerates microphone/output devices and owns native device activation, capture-client lifetime, PCM conversion to interleaved float32, sample/device positions, monotonic QPC timestamps and packet discontinuity flags.
- The current Windows provider is implemented in `Engine/include/GPlatform/Audio/AudioCapture.hpp` and `Engine/src/Audio/AudioCapture.cpp`. It uses WASAPI internally; that implementation detail is not exposed to Level 9. Capture packets have an explicit maximum frame bound and are read by the non-real-time recording worker, not by the audio render callback.
- Level 9 owns the mapping between screen-frame timestamps and Level 7 capture timestamps, including drift/offset policy and how discontinuities affect the final recording timeline.
- Device/permission/format failures are returned as structured `AudioCaptureError` values with native result codes; timestamp validity and data discontinuity are explicit packet flags. Level 7 owns device-recovery mechanisms. The current capture stream reports capture failure but does not yet provide automatic reconnection after device removal; that remains an explicit implementation gap.
- Level 9 owns the recording-session policy (continue silently, pause, stop or request user action), encoded media/container output and MP4 validation. Level 7 does not write the final screen-recording container or claim that the recording is valid.
- Level 9 owns encoded media/container output and MP4 validation. Level 7 does not write the final screen-recording container or claim that the recording is valid.
- Any persistent audio recording file created by Level 7 must be explicitly registered/handed off according to Level 2 asset rules; temporary capture buffers are not project assets.

### 6.3 Forbidden coupling

Level 9 must not open/manage native audio devices directly when using the GPlatform audio service, and must not duplicate Level 7 device recovery. `ScreenRecorder.cpp` now consumes `GPlatform::Audio::AudioCaptureStream`; native `IAudioClient`/`IAudioCaptureClient` and device enumeration belong only to Level 7. Level 7 must not own screen capture, video encoding, MP4 muxing or screen-recording UI/session policy.

## 7. Level 7 ↔ Level 10 — Studio UI and application composition

### 7.1 Ownership

**Level 10 owns:** Studio windows, widgets, interaction state, editor presentation, user-facing workflows and application composition/startup/shutdown. `AudioEditorWindow` is a Level 10 presentation/interaction system.

**Level 7 owns:** the platform-independent Workstation session/workspace model, non-destructive audio edit semantics, audio project/session data, audio engine state and audio processing behavior.

The Workstation model is not a UI model. The AudioEditorWindow is not a second Workstation implementation.

### 7.2 UI contract

- Level 10 opens, presents and closes audio workspaces by calling the Level 7 Workstation public API.
- Level 7 returns immutable/read-only snapshots or explicit query results for rendering. Level 10 owns selection, focus, layout, panels, widget state and transient presentation state.
- User actions are expressed as typed commands/operations against the Level 7 Workstation or audio service contract. Level 7 validates domain invariants and returns a structured result.
- Level 10 must not mutate Workstation internals, access private session storage or keep a shadow authoritative copy of tracks, clips, routing or audio automation.
- Level 7 must not depend on UI frameworks, windows, widgets or Level 10 presentation code.
- Save/open of the GPlatform project and durable asset identity remain Level 2 responsibilities. Level 7's workstation session persistence must integrate with the owning project/save contract rather than create a competing project database.
- ApplicationComposition in Level 10 coordinates service startup/rollback/shutdown; it does not take ownership of the audio engine's internal lifecycle or device recovery.

### 7.3 Failure and responsiveness

UI operations must remain responsive. Long imports, waveform generation, device enumeration and export are asynchronous operations with progress/cancellation and structured completion. Level 10 displays the state; Level 7 or Level 2 performs the operation according to domain ownership. UI closure must unsubscribe safely and invalidate view callbacks without destroying a still-running shared engine service.

## 8. Level 7 ↔ Level 11 — Commands, scheduling and automation

### 8.1 Ownership

**Level 11 owns:** cross-product command definitions/execution orchestration, command permissions, dependency graph, conditional execution, durable command history, transactional command behavior and command scheduling.

**Level 7 owns:** audio-specific automation data/parameter semantics, audio command validation/application, and the bounded handoff that applies accepted parameter changes to audio execution.

A Level 11 command is an authorized request to an audio-owned operation. It is not permission to write audio engine internals or mutate the real-time graph directly.

### 8.2 Command contract

- Level 11 resolves target identity, validates permissions and dependencies, schedules/executes the command and records the authoritative command history/result.
- Level 7 publishes or registers typed audio operations with declared capabilities, parameter ranges, preconditions, cancellation behavior and error codes.
- Level 11 submits an operation through the public Level 7 contract. Level 7 revalidates audio-domain state and parameter constraints at application time; acceptance by Level 11 is not proof that the audio operation succeeded.
- Level 7 reports accepted, queued, applied, rejected, cancelled or failed outcomes with a correlation ID. Level 11 records the command lifecycle and must not mark a command successful before the actual Level 7 result confirms the required effect.
- Time-tagged audio automation is authored/evaluated according to Level 7 audio automation semantics. Level 11 may trigger or schedule high-level operations, but it does not replace sample-accurate automation delivery.
- Parameter changes are transferred to the audio thread through a bounded non-blocking mechanism. Command permission checks, history writes, dependency resolution, scripting, UI and retries never execute inside the audio callback.
- Retrying a command must respect idempotency and the operation's result state. A command with an unknown outcome must be reconciled before replay.

### 8.3 Forbidden coupling

Level 11 must not own audio DSP state, mixer graph state, voice allocation or device lifecycle. Level 7 must not own global command permissions, cross-level command history, durable scheduling or generic transactional command execution. Level 7 must not directly depend on Level 11.

## 9. Dependency direction and build boundaries

The allowed conceptual dependency direction is:

```text
Level 2 (project/assets) ──contracts/data──┐
Level 6 (runtime/session) ──service use────┤
Level 8 (video/timeline) ──sync/use────────┤
Level 9 (screen capture) ──capture/use─────┼──> Level 7 audio public contracts
Level 10 (Studio UI) ──Workstation API─────┤
Level 11 (commands) ──typed audio commands─┘
```

The diagram describes consumer/provider direction, not permission to create a build cycle. The implementation dependency graph must remain acyclic:

- Level 7 may consume Level 1 foundation services and narrowly scoped Level 2/6 contracts where required, through public targets only.
- Level 2 must not link to Level 7 to implement project/asset ownership.
- Level 6 may link to the Level 7 public audio service target; Level 7 must not link to Level 6 runtime implementation.
- Levels 8 and 9 may link to Level 7 public audio contracts/services; Level 7 must not link to video or screen-recording implementation.
- Level 10 may link to Level 7 Workstation/audio public targets; Level 7 must not link to Level 10 UI or composition.
- Level 11 may link to a Level 7 public command/automation adapter; Level 7 must not link to Level 11 command implementation.
- Consumer-specific adapters belong to the consumer when they translate consumer-owned types/workflows. Audio-provider adapters belong to Level 7 when they translate Level 7 audio state to a platform contract. Neither adapter may absorb the other domain's ownership.
- Public headers remain under the owning system's `Public/` or `include/` directory. No repository-root duplicate `include/GPlatform` tree, copied public headers or shadow domain types may be introduced.

A target must expose only the owner include roots required by its consumers. Linking a target is preferred over manually adding another level's private include path.

## 10. Verification matrix

| Boundary | Required integration evidence |
|---|---|
| Level 2 ↔ 7 | Canonical AssetReference resolution; missing/stale asset; format rejection; cancellation; source immutability; derived artifact registration |
| Level 6 ↔ 7 | Subsystem start/stop ordering; repeated init/shutdown; session-generation invalidation; frame-thread non-blocking behavior; device loss and recovery |
| Level 8 ↔ 7 | Clock-anchor conversion; long-run drift; seek/pause/resume; timestamp discontinuity; late video frame without audio stall; deterministic offline render |
| Level 9 ↔ 7 | Capture format negotiation; timestamp alignment; bounded queue overflow; device unplug/permission failure; recording policy; final mux/validation ownership |
| Level 10 ↔ 7 | Workstation open/close; immutable snapshot; command/result flow; UI unsubscribe; concurrent session changes; no private-header dependency |
| Level 11 ↔ 7 | Permission rejection; invalid parameter; queued/applied distinction; cancellation; duplicate/retry reconciliation; no callback blocking |

Tests for a single system belong to that system. Cross-level tests must be explicitly labelled `integration` and placed with the designated integration-test owner; they must not be disguised as unit tests. Test doubles may replace a provider at a contract boundary, but at least one integration path must exercise the real provider and consumer implementations.

Required static review for every contract change:

- Search for duplicate public type/header declarations and stale include paths.
- Inspect CMake target dependencies for cycles and private include leakage.
- Verify the owning README and this contract are updated together.
- Verify lifecycle, clock, resource lifetime, cancellation and failure behavior.
- Build and run relevant tests locally where the environment supports them.
- Do not trigger GitHub Actions or other workflows as part of this work.

## 11. Implementation status and change control

The Level 7↔Level 9 capture ownership migration is implemented for the current Windows screen-recorder path: Level 7 now publishes `AudioCaptureStream` and device enumeration, Level 9 links `GPlatform::Audio`, and `ScreenRecorder.cpp` no longer activates or reads native audio capture interfaces directly. The capture API contract unit test is registered as `GPlatform.AudioCaptureContract`; screen recording also exposes audio discontinuity counters. This is not a claim that the full six-boundary acceptance matrix is complete. An opt-in real-device ScreenRecorder↔AudioCapture integration test is now registered as `GPlatform.ScreenRecorderAudioCaptureIntegration`; it requires `GPLATFORM_RUN_HARDWARE_AUDIO_INTEGRATION_TESTS=1` and has not been executed in this session. Automatic capture-device reconnection remains outstanding.

This document establishes the intended ownership contract. It does not certify implementation completeness. The existence of a directory, class, adapter or README is not evidence that the full boundary behavior is implemented.

For each boundary, implementation work must be tracked against the verification matrix. Any gap must be recorded as a concrete missing implementation/test, not hidden by describing a future capability as complete.

Changes to ownership require an explicit architecture decision, updates to this document and the affected owner-level documentation, migration of consumers, and tests proving that no duplicate owner or dependency cycle remains. A consumer cannot silently take ownership by adding a local copy or fallback implementation.

**Acceptance condition:** all six boundaries have one authoritative owner per domain, stable public contracts, documented lifetime/thread/time/error semantics, acyclic build dependencies and passing owner/integration tests. Until those conditions are demonstrated, the contract may be defined while implementation remains explicitly incomplete.
