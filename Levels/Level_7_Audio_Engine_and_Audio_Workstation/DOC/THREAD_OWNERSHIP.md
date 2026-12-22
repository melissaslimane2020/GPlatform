# Audio Thread Ownership and Execution Contract

**Status:** Normative Level 7 threading contract.  
**Owner:** Level 7 — Audio Engine and Audio Workstation.  
**Applies to:** Level 7 audio systems and integrations with Levels 2, 6, 8, 9, 10 and 11.

This document assigns ownership of execution contexts and cross-thread handoffs. It does not claim that every proposed worker exists today. A thread role, its creator, its lifetime, and its shutdown authority must be evidenced by implementation; consumers must not infer a dedicated thread from a subsystem name.

## 1. Governing rules

1. The creator/owning subsystem controls a thread's start, stop, join, task admission, and thread-affine resources. A consumer may submit work or receive immutable results, but may not stop or destroy another subsystem's worker.
2. Every object crossing a thread boundary has an explicit lifetime rule. A pointer/context passed to a callback remains valid until callback detachment has completed and all in-flight readers have quiesced.
3. The audio device process callback and every node/client callback reachable from it are strict real-time boundaries. They must not allocate or free dynamic memory (including implicit STL allocation), access files or networks, acquire locks, wait/yield/sleep, log text, throw exceptions, execute scripts/UI work, discover devices, decode/load assets, perform device lifecycle/recovery work, or contain unbounded loops/retry paths. Any loop must have a bound derived from the current frame count or a fixed queue/work budget.
4. Control-plane and background work uses bounded queues or explicit asynchronous operations. Queue capacity, overflow/rejection behavior, cancellation, ordering, and observability are part of the contract.
5. A thread name is diagnostic metadata, not proof of ownership, priority, affinity, or scheduling guarantees.
6. Shutdown is ordered: stop accepting work, stop producers, detach callbacks, wait for in-flight readers/callbacks to quiesce on a non-real-time thread, stop/join owned workers, then release the state they can access.
7. No cross-level integration may assume that UI, frame, script, decoder, and audio-device callbacks share a thread.

### 1.1 Hard real-time callback restrictions

The restrictions above are prohibitions, not performance recommendations:

- Dynamic allocation/deallocation is forbidden, even when an allocator is expected to be fast or memory is likely cached. All graph nodes, DSP chains, scratch storage, command slots, and PCM ring storage must be prepared before the device starts.
- File access, asset/decoder operations, text formatting, logging, tracing APIs, thread naming, mutexes, condition variables, sleeps, yields, and synchronous cross-thread calls are forbidden on the callback path.
- Callback entry points and the public timeline PCM callback type are `noexcept`. This prevents exception propagation across the native audio ABI; it does not make throwing from a callback safe. A callback implementation must not throw, because an exception escaping a `noexcept` function terminates the process.
- Callback loops must be statically bounded by the supplied frame count, a configured maximum, or a fixed number of queue attempts. Retry-until-success CAS loops are forbidden. Optional high-water diagnostics use a single best-effort atomic update and may under-report under contention; audio correctness must never depend on those counters.
- The callback may only process prebuilt DSP state, copy/zero preallocated PCM buffers, consume bounded trivially-copyable commands, and update lock-free atomics. Any operation whose implementation may allocate, block, or perform I/O must be moved to a control/background context.
- Native thread naming and profiler/tracing instrumentation must happen outside the process callback. A callback must not perform platform service calls merely to annotate its execution thread.

The miniaudio output callback pulls the already initialized graph. Therefore these rules apply transitively to every miniaudio node process function, DSP effect, and installed `AudioPcmCallback`, not just to the top-level device callback. A safe top-level wrapper does not make an unsafe downstream callback acceptable.

## 2. Thread ownership matrix

| Execution context | Creator / owner | Work allowed | Prohibited work and lifetime rule |
|---|---|---|---|
| Audio device process callback (miniaudio output callback; diagnostic name `GPlatform.Audio`) | Level 7 `Engine/` and its `AudioEngineState`; backend creates/invokes the callback thread | Pull the already-prepared engine graph, run bounded DSP/mixing, consume bounded commands, advance audio-frame state, fill output | No blocking, contended locks, allocation/free, logging, UI, scripts, filesystem/network, asset loading/decoding, device discovery, recovery, or waits. Engine state, graph nodes, scratch buffers and callback context must outlive callback quiescence. |
| Audio DSP / timeline source callback | Level 7 audio graph, invoked within the audio processing callback | Read the currently published callback/context or consume the preallocated PCM ring and produce the current block | This is not an independent worker. It inherits all real-time restrictions. Callback context remains valid until the callback is cleared and active readers reach zero. |
| Device notification callback | Native backend / Level 7 engine device adapter | Publish an atomic recovery/event request and return | Notification only. Never recreate, stop, open, configure, or close a device here. |
| Device recovery monitor/control worker | Level 7 `AudioDeviceRecovery` policy as invoked by `Engine/`; created and joined by the engine-owned recovery monitor | Probe safe device state, apply retry/backoff, serialize endpoint recreation, report recovery status | Not a real-time callback. It owns its monitor thread lifetime; it must stop before endpoint/engine state is destroyed. Native endpoint calls remain serialized on the backend's required control thread. |
| Engine/control caller thread | The host subsystem that constructs and controls `AudioEngine`; Level 7 owns internal state and enforces serialization | Initialize/shutdown engine, configure graph/resources, submit commands, attach/detach callbacks, query snapshots, perform bounded control operations | Do not call blocking control operations from the audio callback. Backend control calls for one instance must be serialized on one designated control thread; respect native thread/apartment affinity. |
| Runtime decoder/resource loading | Level 7 owns runtime audio decoder/resource lifetime; Level 2 owns import, metadata, dependency extraction, cooking and persistent asset work | Create/release runtime playback resources and decode state using validated content references; expensive preparation belongs on a non-real-time load/decode executor | Current code does not establish a separately named, Level 7-owned decoder-worker API/contract. Do not claim a dedicated decoder thread or assume file-based decoder initialization is off-thread. Never decode/load on the device callback. If a dedicated executor is introduced, document its creator, bounded queue, cancellation, worker count, and join-before-engine-destruction behavior. |
| Level 2 asset/media workers | Level 2 project/asset/content system | Import, scan, metadata extraction, dependency extraction, cooking, persistent derived assets and media processing | Level 7 does not create, own, or shut down Level 2 workers. Pass validated immutable/resolved content through public contracts; do not access Level 2 storage from the audio callback. |
| Audio capture owner thread (WASAPI `AudioCaptureStream`) | The caller that invokes `AudioCaptureStream::Start`; the stream records that OS thread as owner | Start, packet Read, Stop, and COM interface release on the same thread | Current implementation explicitly rejects Read from another thread and refuses cross-thread Stop because COM capture interfaces are thread-affine. The caller must keep the owner thread alive through Stop/destruction; do not move the stream between UI and worker threads. Capture packet reading is not the output render callback. |
| Playback event callback dispatcher | The caller that invokes `AudioEngine::DispatchPlaybackCallbacks`; Level 7 owns registration/snapshot semantics, not a dedicated dispatch thread | Drain queued playback events, invoke a snapshot of registered client callbacks, update dispatch statistics | Callbacks do not run on the audio thread. They run synchronously on the dispatch caller's thread. Unregister prevents future snapshots; an already snapshotted callback may complete once. Do not destroy callback context until dispatch is quiescent. |
| Studio/UI thread | Level 10 Studio/application UI | Widget updates, user interaction, presentation, UI-owned subscriptions and displaying immutable audio snapshots | No audio callback waits for UI. UI callbacks must not be invoked from real-time code. UI closure unsubscribes and invalidates view context without destroying a shared engine service. |
| Game/frame and session thread | Level 6 `EngineRuntime` / `GameRuntime` / `GameSessionController` | Frame/session orchestration, transform updates, bounded audio command submission, non-blocking audio snapshot consumption | Does not own Level 7 device, mixer, voice or recovery threads. Never waits for audio render completion or performs audio graph mutation from the render callback. |
| Timeline renderer / PCM producer | The timeline subsystem that owns the timeline: Level 8 for video-editing timeline/render orchestration; Level 7 Workstation for its own audio-workspace model and operations | Decode/render timeline blocks off the audio callback, convert timeline time to the agreed audio-frame domain, and write bounded PCM blocks through the published producer API | The renderer is not the audio callback. It must not own the device callback or device clock. The audio callback consumes already-buffered PCM. Producer/consumer cardinality and ring-buffer contract must be respected; backpressure/underflow/overflow must be observable. |
| Script execution | The owning script/runtime scheduler (for game scripts, Level 6; for command automation, Level 11; UI scripts remain Level 10) | Execute script logic on its host-controlled execution context and submit typed/bounded audio operations through public APIs | Level 7 does not create a general script thread and scripts never execute inside the audio callback. Script execution must not hold engine locks while calling back into the engine. Long-running scripts cannot block UI, frame, or audio execution. |

## 3. Concrete implementation anchors

The following implementation details constrain the matrix above:

- `VoiceManagement/src/Audio/AudioEngine.cpp` names the miniaudio output callback thread `GPlatform.Audio` and records callback timing. The name is diagnostic only.
- The output data callback feeds the persistent engine graph using `ma_engine_read_pcm_frames()`. The native endpoint is replaceable while the mixer graph and voices remain owned by the same engine state.
- The device notification callback only publishes a recovery request. The recovery monitor performs serialized endpoint recreation with bounded retry/backoff. It is stopped before endpoint and mixer state are released.
- `AudioTimelineSourceNode` invokes its installed PCM callback from the audio graph callback. `WriteTimelinePcmFrames` is the single-producer/audio-callback-consumer ring contract. `SetTimelinePcmCallback` clears the old callback and waits for active readers before replacing its context.
- Playback event callbacks are invoked only by `DispatchPlaybackCallbacks`, on the thread that calls that method. The method snapshots registrations before invocation; an already-snapshotted callback may complete once after unregister.
- `Engine/src/Audio/AudioCapture.cpp` records `GetCurrentThreadId()` at Start and requires Start/Read/Stop on that same thread. WASAPI COM interfaces are released on that owner thread.
- `DOC/AUDIO_DEVICE_BACKEND_CONTRACT.md` requires all control-plane calls for one backend instance to be serialized by one owning control thread and forbids lifecycle work from process/event callbacks.
- Level 2 owns asynchronous media processing and persistent asset workflows. Level 7's runtime decoder/resource use does not transfer import/cooking ownership or persistent asset identity to Level 7.

## 4. Required handoff contracts

### 4.1 Control commands and their queue cardinality

- **Bus DSP commands (`commandQueue`):** bounded MPSC, zero-to-many concurrent control/game/script producers, exactly one consumer: the Master bus DSP node on the audio callback. Capacity is the configured power-of-two `commandQueueCapacity`; each callback processes at most `maxCommandsPerCallback` (validated to 1..256). Producers make at most 64 reservation CAS attempts per submission and return `QueueFull` or `QueueContended` rather than waiting.
- **Voice commands (`voiceCommandQueue`):** bounded MPSC, zero-to-many concurrent API producers, exactly one control-thread consumer through `ProcessVoiceCommandQueue`. The consumer is guarded against concurrent drains; this queue is not consumed by the audio callback. Queue-full/contention, invalid voice, deferred batches and shutdown cancellation are counted.
- Both queues carry trivially-copyable command records only. Successful submission means **accepted/queued**, not executed. Concurrent producer ordering is the successful reservation order; each producer's own sequential submissions retain FIFO order. A producer preempted after reserving the head slot can temporarily delay FIFO consumption; `TryPop` does not spin or skip that slot, so the audio callback completes its current block and retries at a later block.
- **Memory ordering:** producers acquire-load a slot sequence before reusing it, reserve unique positions with a relaxed CAS, write the POD payload, then release-store the published sequence. The single consumer acquire-loads the sequence before reading the payload, then release-stores the next reuse sequence. The consumer-owned dequeue cursor is relaxed. `ApproximateSize` is diagnostic only and never controls correctness. Queue initialization/reset is permitted only after all participants have stopped.
- Queue-full, stale generation/handle, invalid target, cancellation during shutdown, and deferred-command outcomes remain observable through result values and statistics.
- Do not pass owning STL containers, UI objects, script VM objects, file handles, or borrowed pointers through a real-time queue unless the API explicitly defines a stable bounded representation and lifetime.

### 4.2 Timeline PCM producer to consumer

- This is a strict **SPSC** ring: exactly one timeline renderer/producer call stream and exactly one audio-graph callback consumer. Concurrent producer calls are rejected immediately by an `atomic_flag`; callers must not fan multiple renderer workers into this API without an explicit upstream single-producer handoff.
- `WriteTimelinePcmFrames` performs no engine-mutex acquisition. A shutdown admission gate plus active-writer count prevents ring storage from being released while a producer is in flight; shutdown closes admission and drains active writers on its non-real-time control thread.
- The producer owns `ringWriteFrame`; the callback owns `ringReadFrame`. The producer acquire-loads the consumer's read cursor, copies the PCM payload, then release-stores the write cursor. The callback acquire-loads the write cursor before reading PCM and release-stores the read cursor after consumption. These release/acquire pairs publish sample bytes and prevent overwrite of unread frames. Per-side cursor loads are relaxed where that side is the sole writer.
- The renderer/producer owns decoded source blocks and writes interleaved float PCM to the bounded ring through `WriteTimelinePcmFrames`.
- The audio callback owns the read cursor. It never waits for the producer and consumes only available frames.
- Partial writes/underflow/overflow are normal bounded-buffer outcomes and must be measured and handled by the timeline owner; they must not trigger allocation or blocking in the callback.
- Callback replacement/clear is a control-thread operation. The caller must keep callback context alive until `SetTimelinePcmCallback(nullptr, nullptr)` has returned after reader quiescence.
- Timeline timestamps must use the explicit project/audio frame timebase contract. The audio device callback's wall/host timestamp is not the project's editorial timeline.

### 4.3 Client callbacks and UI/script consumers

- Audio-thread events are first reduced to bounded event records; client callbacks are dispatched later by an explicit dispatcher call.
- A UI, game, or script subsystem chooses its own dispatch context and must marshal presentation/script work to its own owner thread when required.
- Unregistering a callback prevents future snapshots but is not a barrier for a callback already copied into the current dispatch snapshot. Use a separate quiescence barrier or owner-managed lifetime token before freeing callback context.
- Client callbacks must not assume they are called on the UI thread unless the registering/dispatching integration guarantees it.

### 4.4 Decoder and asset work

- Level 2 performs asset discovery/import/metadata/cooking and owns those worker pools and persistent outputs.
- Level 7 owns runtime decoder instances and playback resources. Resource creation, file access, decoder initialization, seeking, and teardown are control/background operations, never audio-callback operations.
- The current public documentation/source does not expose a Level 7 decoder executor contract. Until one is implemented and tested, callers must treat decoder/resource initialization as potentially synchronous on the API caller and schedule expensive operations away from UI/frame/audio-critical threads.
- Do not introduce an undocumented detached thread. A future decoder executor must have bounded admission, explicit cancellation and result delivery, a clear owner, and deterministic shutdown before engine state is released.

## 5. Shutdown and lifetime protocol

For an engine/service shutdown:

1. The host owner stops admitting new game, timeline, script, UI, and external audio requests.
2. Each producer stops submitting commands/PCM and releases its own producer-side work; Level 6 invalidates the old session generation.
3. Level 7 disables callback/event publication and detaches external timeline callbacks. It waits for active callback readers to reach zero on a non-real-time control thread.
4. Level 7 stops and joins the recovery monitor before destroying the native endpoint or engine state.
5. Stop the native output endpoint and ensure the backend will not invoke another process/notification callback after close returns.
6. Drain or explicitly cancel bounded command/event queues according to their documented shutdown policy.
7. Release decoder instances, voices, DSP nodes, ring buffers, scratch pools, and the mixer graph only after all callback/worker users have quiesced.
8. The capture-stream owner calls Stop and releases WASAPI/COM interfaces on the same thread that called Start.
9. Level 10 tears down UI subscriptions after the service has stopped publishing to them; it does not destroy Level 7 state directly.

Shutdown must be idempotent. No callback, event dispatcher, worker, or producer may access `AudioEngineState`, callback context, decoder state, or buffers after their owning lifetime ends.

## 6. Verification requirements

The following checks are required for implementation changes affecting these boundaries:

- Verify callback code contains no blocking lock/wait, file/network I/O, dynamic allocation/free, logging, UI calls, script execution, decoder work, or device lifecycle operations.
- Run `GPlatform.AudioRealtimeCallbackContract` to reject forbidden operations in the four native callback entry points, reject unbounded `while` loops in the transitive DSP/diagnostics helpers, and require explicit command-queue work bounds. This is a source-level regression gate, not a substitute for runtime allocation instrumentation, backend tests, or review of third-party callback behavior.
- Verify callback/context replacement waits for in-flight readers and that context destruction occurs only after the replacement/clear barrier.
- Verify recovery monitor stop/join precedes endpoint and engine-state destruction.
- Verify WASAPI Start/Read/Stop thread-affinity enforcement and failure cleanup.
- Verify playback event callbacks run on the explicit dispatch caller, never the audio device callback; test unregister during dispatch and context lifetime.
- Verify timeline ring single-producer/single-consumer behavior, partial writes, underflow, overflow, clear-at-block-boundary, and callback detachment.
- Verify queue-full, stale-generation, cancellation, and shutdown outcomes for all cross-thread command queues.
- Use race/thread sanitizers where supported and stress repeated initialize/start/stop/recovery/shutdown while callbacks and dispatch are active.
- Test UI close, game-session end, timeline cancellation, and script cancellation while audio is active; no consumer may free Level 7-owned state.
- Report tests actually executed. This contract is not evidence that an unrun test, dedicated decoder pool, or hardware backend is implemented.

## 7. Known implementation boundaries

- The output callback and recovery monitor have concrete Level 7 implementation paths; see `DOC/AUDIO_DEVICE_LIFECYCLE_RECOVERY.md`.
- WASAPI capture is Windows-only and explicitly thread-affine; see `Engine/src/Audio/AudioCapture.cpp` and `DOC/MICROPHONE_PERMISSION_AND_PRIVACY.md`.
- Playback event callbacks are explicitly caller-dispatched; Level 7 does not promise a UI or script dispatcher thread.
- The timeline PCM callback runs inside the audio graph callback; the renderer/producer is external and must feed the bounded ring off-thread.
- A separately owned Level 7 decoder worker pool is **not established by the inspected implementation contract**. Do not document it as existing until its implementation, lifecycle, cancellation, tests, and diagnostics are present.
- Level 2 asset/media workers, Level 6 runtime/script scheduling, Level 8 timeline rendering, Level 10 UI, and Level 11 command scheduling retain their own execution ownership. Level 7 specifies safe boundaries but does not seize their thread ownership.

## 8. Related contracts

- [Level 7 system ownership](../README.md)
- [Cross-level ownership and integration](../INTEGRATION_CONTRACTS.md)
- [Audio device backend lifecycle and thread contract](AUDIO_DEVICE_BACKEND_CONTRACT.md)
- [Device lifecycle and recovery](AUDIO_DEVICE_LIFECYCLE_RECOVERY.md)
- [Microphone permissions and capture lifecycle](MICROPHONE_PERMISSION_AND_PRIVACY.md)
