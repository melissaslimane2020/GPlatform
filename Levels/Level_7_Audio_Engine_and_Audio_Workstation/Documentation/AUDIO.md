# GPlatform Audio

## Implemented boundary

This increment adds a real audio playback engine to the editor-independent runtime library. It uses miniaudio as the platform backend and decoder layer. The default device backend is selected by miniaudio for the host platform; on Windows this uses the native Windows audio path.

This increment includes live per-bus DSP nodes and effect chains in the runtime mixer graph. The broader audio platform remains incremental: recording, voice chat/network transport, NPC speech providers, scene audio components, explicit device enumeration/selection, and Android/iOS validation are not implemented.

## Backend and licensing

The project declares the miniaudio vcpkg dependency without pinning a specific port version in `vcpkg.json`. The resolved version therefore depends on the consumer's vcpkg registry baseline. miniaudio is available under either the Unlicense or MIT No Attribution license. It is a single-header C audio library with playback, capture, device abstraction and common decoder support. GPlatform keeps miniaudio types private to src/Audio/AudioEngine.cpp.

The backend abstraction keeps operating-system audio handles out of GPlatform's public API. This does not mean every platform backend has been verified. The existing GPlatform build still requires Windows x64 and MSVC.

## Public API

Include GPlatform/Audio/AudioEngine.hpp. Initialize AudioEngine explicitly after the host runtime is ready. Audio does not initialize automatically during GameRuntime::Initialize, so a machine without an output device does not prevent non-audio runtime use.

AudioEngineConfig::noDevice is intended for headless tests and offline hosts. It produces no audible output and must not be used as the production default. `AudioEngineConfig::maxBuses` reserves one fixed scratch block per bus, including Master; its default is 64 and its supported range is 1–64.

PlayFile supports decoded playback and an opt-in streaming path. The bundled miniaudio decoder layer includes common formats such as WAV/PCM, MP3, FLAC and Ogg Vorbis. Decoder support is not inferred from file extensions: invalid or unsupported content fails to initialize. Opus and AAC/M4A are not claimed by this integration.

Example:

    #include <GPlatform/Audio/AudioEngine.hpp>
    GPlatform::Audio::AudioEngine audio;
    if (!audio.Initialize()) return;
    GPlatform::Audio::AudioPlaybackOptions options;
    options.stream = true;
    options.looping = true;
    auto music = audio.PlayFile("Assets/Music/theme.mp3", options);
    if (!music) { /* Handle the load or decoder error. */ }

## Mixer buses and ducking (incremental)

The runtime exposes named hierarchical buses backed by miniaudio sound groups. The built-in
`Master` bus is created during audio initialization. Create child buses with a parent name,
then select a bus per voice through `AudioPlaybackOptions::bus`. Parent/child group volume
provides hierarchical routing and gain staging.

Ducking rules are configured with source and target bus names, a threshold in dBFS, attenuation
in dB, and attack/release time constants. The host supplies the measured source level and frame
delta through `UpdateDucking()`; this keeps metering policy outside the audio callback and
allows an engine mixer/update loop to drive smooth gain envelopes. Multiple rules targeting one
bus combine multiplicatively. The source level must be measured by the host; this increment does
not yet include a bus meter or automatic side-chain detector.

Example:

    GPlatform::Audio::AudioBusConfig music{"Music", "Master", 1.0f};
    audio.CreateBus(music);
    GPlatform::Audio::AudioBusConfig dialogue{"Dialogue", "Master", 1.0f};
    audio.CreateBus(dialogue);
    GPlatform::Audio::AudioDuckingConfig duck;
    duck.sourceBus = "Dialogue";
    duck.targetBus = "Music";
    std::uint32_t duckId = 0;
    audio.AddDuckingRule(duck, duckId);
    audio.UpdateDucking(duckId, -12.0f, 1.0f / 60.0f);

The runtime EQ, reverb, compressor and limiter are available as live per-bus DSP effects. Arbitrary send/return routing, bus metering, automatic side-chain detection, and dynamic bus reparenting are not exposed.

## Per-bus DSP graph nodes and mandatory routing

Every named bus owns a miniaudio custom processing node. The managed graph is:

```text
Audio Sources
  → Child Sound Group → Child DSP
  → Parent Sound Group → Parent DSP
  → ...
  → Master Sound Group → Master DSP → Audio Endpoint
```

During bus creation, the sound group's output is attached to its DSP node, and the DSP node's output is attached to the selected parent sound group. The Master DSP output is attached to the engine endpoint. The group output's initial destination is replaced when it is attached to the DSP node; the implementation does not intentionally create a parallel direct-to-parent or direct-to-endpoint route. Each node runs the fixed-capacity `AudioDspChain::Process()` in-place and applies an independently adjustable atomic linear gain. The gain control is published atomically and does not acquire the engine mutex from the audio callback. `ReadPcmFrames()` is available only for `noDevice` engines and reads the actual engine graph endpoint for deterministic offline/headless validation.

Parent selection is supported when a bus is created. There is currently no public API to reparent an existing bus or to create arbitrary sends/returns; those behaviors must not be assumed.

The public control surface exposes per-bus gain and effect-slot add, replace, enable/disable, reorder, and removal. Each edit builds a replacement chain on the caller thread, atomically publishes it, and retires the previous chain only after every in-flight node callback has left its read section. The callback only increments/decrements a lock-free reader counter, loads the published chain, and processes its callback-owned DSP history; it does not allocate, lock, or destroy effects. Effect edits reset DSP history in the replacement chain.

## Fixed audio memory pool and callback scratch

Each initialized engine creates a fixed-block `FixedMemoryPool` before starting its miniaudio engine. `AudioEngineConfig::maxBuses` sets its capacity (1–64 blocks, including the built-in Master bus; default 64). Every bus reserves one 64-byte-aligned block large enough for the DSP chain's eight-channel frame workspace. The block is acquired during engine/bus initialization, stored in the bus DSP node, and released only after that node has been uninitialized. The pool is reset after all buses and the backend engine have been torn down.

The live bus callback passes its already-owned scratch block to `AudioDspChain::Process()`; it does not acquire or release pool memory. The processor uses that workspace for its per-frame channel samples and processes the supplied PCM buffer in place. Standalone `AudioDspChain::Process()` calls retain a bounded stack-workspace path. The pool itself uses one preallocated, aligned backing allocation and a 64-bit atomic occupancy bitmap. Acquire/release use bounded compare/exchange attempts (at most 64) and never fall back to the general heap. Pool initialization and reset are control-thread-only operations. Reset refuses to release backing storage while blocks remain checked out.

Pool exhaustion has a deterministic policy: engine initialization fails if the Master block cannot be reserved, and `CreateBus()` returns 0 with an error if no block is available. Increase `AudioEngineConfig::maxBuses` before initialization when more buses are required. The configured value includes Master, and the current fixed-pool implementation deliberately caps the total at 64 buses.

The audio test executable overrides global C++ `new`/`new[]` (including aligned forms) and matching delete operators, and the miniaudio implementation in `AudioEngine.cpp` routes its `MA_MALLOC`, `MA_REALLOC`, and `MA_FREE` hooks through process-wide counters exposed by `AudioHeapInstrumentation.hpp`. The no-device callback tests assert zero observed C++ heap operations and zero calls through those miniaudio C allocator hooks, including with an enabled DSP effect. This is targeted instrumentation of miniaudio's configured allocator macros, **not** a process-wide interception of arbitrary `malloc/free/realloc` calls from unrelated libraries or platform code. It also does not by itself prove behavior on a live backend thread. Do not interpret the test definition as a successful runtime result until it has been built and executed.

An opt-in live-device stress path is also available in `GPlatformAudioTests`. On a Windows machine with a working output device, set `GPLATFORM_AUDIO_REAL_DEVICE_STRESS=1` before launching the test executable. It initializes a real miniaudio device, plays a looping fixture through a bus, performs 2,000 DSP-effect replacements while the device callback is active, and checks the miniaudio allocator hooks across all threads during that interval. It then stops playback and shuts the engine down; it repeats the device lifecycle three times. This path is deliberately opt-in because it requires a physical/virtual audio endpoint and is not suitable for headless CI. Adding the test does not mean it has been executed or passed.

The dependency manifest currently declares `miniaudio` without a pinned vcpkg baseline or port version. Consequently, the exact miniaudio source revision used by a consumer is not reproducible from this repository state alone, and a version-specific internal-allocation audit cannot honestly be marked complete. Pin and record the resolved vcpkg baseline/port revision before treating any miniaudio source audit as authoritative. Process-wide interception of arbitrary C allocator calls outside miniaudio's configured macros, a pinned-version audit of miniaudio internals, and a verified Windows/MSVC run also remain outstanding.

## PCM DSP processing

`GPlatform/Audio/AudioDspChain.hpp` provides a fixed-capacity, allocation-free PCM processor for interleaved float samples. It implements a peaking biquad EQ, feedback-delay reverb, envelope-based compressor, and a delayed peak limiter. Effects can be appended, reconfigured, enabled/disabled, reordered, and removed. Processing performs no heap allocation or locking and is suitable for offline/headless PCM work when the caller owns the audio buffer.

Example:

    GPlatform::Audio::AudioDspChain chain(48000, 2);
    GPlatform::Audio::AudioDspChain::EffectConfig eq;
    eq.type = GPlatform::Audio::AudioDspChain::EffectType::ParametricEq;
    eq.frequencyHz = 1200.0f; eq.gainDb = 3.0f; eq.q = 0.8f;
    std::size_t effectIndex = 0;
    chain.AddEffect(eq, effectIndex);
    chain.Process(interleavedFloatSamples, frameCount);

The `AudioDspChain` type is available both as a standalone PCM API and as the live processing chain owned by each bus node. The headless audio tests read PCM from the no-device engine endpoint. Their coverage includes child and master gain, a four-level nested hierarchy with per-level gain, sibling-bus independence and summation, and a graph-level non-commutative ordering check (EQ before compressor versus compressor before EQ across parent/child levels). They also cover live EQ enable/bypass differences, effect removal, variable read block sizes, and a six-channel engine configuration. These are test definitions; they are not evidence of a successful test run unless the test executable has actually been built and run. The no-device tests do not substitute for a concurrent real-device stress test or prove audible device behavior.

## Threading and lifetime

Device mixing is owned by miniaudio's backend thread. File existence checks, decoder setup and sound creation run on the caller thread. GPlatform does not perform disk I/O or decoding in an application-provided real-time callback. Public voice operations are serialized through the engine state mutex. Effect-chain replacements are built on the control thread, published atomically, and the previous chain is reclaimed only after active DSP readers leave their processing section. Engine shutdown invalidates outstanding voice handles and releases native sounds and bus nodes before releasing the backend engine.

The DSP callback performs no explicit heap allocation, mutex acquisition, logging, or waiting. The lock-free atomic assumptions are guarded by compile-time assertions. This source-level review does not replace runtime stress testing under a real audio device.

## Bounded audio command queue (Feature 5 — initial safe-update surface)

The runtime includes a bounded, preallocated MPSC command queue for a deliberately small
set of operations that can be applied without calling miniaudio graph-mutation APIs or
taking the engine mutex from the audio callback.

### Producer and consumer model

Application/control threads obtain an `AudioBusCommandHandle` on a control thread with
`AudioEngine::GetBusCommandHandle(name)`, then submit commands using
`SubmitBusDspGainCommand(handle, gain)` or
`SubmitBusDspEnabledCommand(handle, enabled)`. The handle contains the bus ID and a 64-bit
engine-session generation. A handle retained across shutdown/reinitialization is rejected.
Bus slots are stable for one initialized engine lifetime; there is no bus-destroy/reuse API.

The queue is a bounded Vyukov-style sequence-number ring with multiple producers and one
consumer. Producers reserve a position with a bounded CAS loop (at most 64 attempts), write
the fixed-size trivially-copyable command, then publish the slot with a release store. The
consumer observes the publication with acquire ordering, copies the command, and releases
the slot for reuse. A producer never exposes a partially written command. Reservation order
defines the total FIFO order across producers; each producer's sequential submissions retain
their FIFO order. If a producer is descheduled after reservation, the consumer does not wait:
it leaves the unpublished head slot for a later callback, preserving queue order. Later
published slots cannot bypass that head reservation, so a producer suspended after reserving
a slot can delay all later commands until it publishes. The callback itself never spins or
waits for that producer; this is a head-of-line progress limitation, not a hard real-time
latency guarantee under a permanently stalled producer.

The single consumer is the Master bus DSP node callback. It processes at most
`AudioEngineConfig::maxCommandsPerCallback` commands at each invocation. Child bus nodes
are upstream of Master in the current graph, so a child-bus update consumed at Master takes
effect on the next graph processing quantum; Master-node gain/bypass changes can affect the
current Master node invocation. At the start of each invocation, the consumer snapshots the outstanding reservation depth
and processes at most the smaller of that snapshot and the configured budget. Reservations
made after that snapshot are deferred to the next invocation. A producer that reserved a
slot before the snapshot but has not published it yet may temporarily block the consumer at
the head; the callback does not wait and retries at the next invocation.

### Capacity, submission and overflow

`AudioEngineConfig::commandQueueCapacity` must be a power of two from 2 through 1024
(default 256). `maxCommandsPerCallback` must be from 1 through 256 (default 32). Queue
storage is a fixed 1024-slot array embedded in engine state; the configured capacity sets
the active ring range and no queue allocation or growth occurs during submission or
consumption.

Submission results distinguish `Accepted`, `QueueFull`, `QueueContended`,
`InvalidCommand`, `EngineNotInitialized`, and `InvalidTarget`. Accepted means only that
the command was published to the queue; it does not mean execution has completed. QueueFull
and QueueContended never silently discard a command: the caller receives the result and
chooses whether/how to retry. The producer reservation loop is bounded.

Example:

```cpp
const auto music = audioEngine.GetBusCommandHandle("Music"); // control thread
const auto result = audioEngine.SubmitBusDspGainCommand(music, 0.8f); // lock-free producer path
if (result != AudioCommandSubmissionResult::Accepted) {
    // Handle QueueFull / QueueContended / stale handle explicitly.
}
```

### Supported operations and explicit exclusions

- **SetBusDspGain** writes the target bus DSP node's atomic linear output gain (0–8).
- **SetBusDspEnabled** atomically enables or bypasses the complete DSP chain on that bus.

These commands carry only an enum, numeric slot/ID/generation, and scalar value. They do not
carry strings, owning pointers, callbacks, vectors, or heap-backed resources. The callback
validates slot, bus ID and generation before touching the target node.

Bus creation/destruction, sound-group volume/mute, voice start/stop/pause, per-voice volume
and pitch, file playback, decoder/resource preparation, and DSP effect add/replace/remove/
reorder/configuration are **not** command types in this increment. Those operations continue
to use the existing control-thread APIs because they currently require engine synchronization,
miniaudio object operations, file/decoder work, or allocation-backed DSP-chain construction.
In particular, this queue does not claim that miniaudio graph mutation or arbitrary
`ma_sound_*` calls are safe from the callback. Use the existing control-thread methods for
those operations; file playback remains prepared on the control thread.

### Lifetime, shutdown and diagnostics

The command payload contains no raw object pointer. Bus command handles are generation
checked, and the target node registry is published atomically. Buses are not individually
destroyable today, so their node addresses remain stable until engine shutdown. Shutdown
first rejects new submissions, waits for already-entered control-thread producers to leave,
stops the miniaudio engine, records the number of pending commands cancelled at shutdown,
then clears the queue/registry and tears down voices, bus nodes and scratch blocks. The
wait is on the shutdown/control thread, never the audio callback.

The callback performs only bounded queue operations, bounded slot validation, atomic state
stores, and existing DSP processing. It does not acquire the engine mutex, wait on a
condition variable, allocate, perform file I/O, decode, log, or destroy command targets.
Existing FixedMemoryPool scratch ownership is unchanged. The queue has no per-command
completion wait; callers can inspect aggregate submitted/executed/rejected counts instead.

`GetCommandQueueStats()` reports submitted, executed, rejected, queue-full events, producer
contention, invalid targets, callbacks that deferred work after reaching the budget,
pending commands cancelled at shutdown, maximum observed occupancy, approximate current
depth, and configured capacity. Depth/high-water observations are approximate under
concurrent producers; monotonic counters are atomic.

### Verification scope and limitations

The audio tests now include empty/full/wrap-around/reuse checks, a four-producer/one-consumer
ordering stress test, engine-level concurrent submission, queue saturation, bounded-drain
statistics, invalid targets, shutdown cancellation, and stale-generation rejection. The existing allocator instrumentation can cover
the no-device submission/consumption path when the test is run. The opt-in real-device test
still requires a Windows host and working endpoint; it must be explicitly enabled with
`GPLATFORM_AUDIO_REAL_DEVICE_STRESS=1`.

These are source/test definitions, not evidence that the build or tests passed. The project
still requires Windows x64/MSVC, which is not available in this environment. The miniaudio
vcpkg dependency remains unpinned, so a source-revision-specific audit cannot be claimed.
This is a safe initial command surface, not full asynchronous coverage of every voice, bus,
and DSP editing API. Those excluded operations must not be described as queue-supported.


### Windows test commands

From a Visual Studio 2022 x64 Developer PowerShell with the repository's vcpkg dependencies
available, configure and build the audio test target, then run only its CTest entry:

```powershell
cmake -S . -B build -A x64 -DGPLATFORM_BUILD_TESTS=ON
cmake --build build --config Debug --target GPlatformAudioTests
ctest --test-dir build -C Debug -R GPlatform.Audio --output-on-failure
```

To include the opt-in real-device stress scenario, set
`$env:GPLATFORM_AUDIO_REAL_DEVICE_STRESS = "1"` before running the same audio test. It
requires a working Windows audio endpoint and is not suitable for headless machines.

## Runtime and assets

GameRuntime::InitializeAudio opts into audio separately from general runtime initialization. GameRuntime::PlayAudioAsset resolves an existing registry record of type AssetType::Audio through the project root and delegates to the audio engine. The existing AssetRegistry continues to own asset identity and discovery; no parallel audio asset registry is introduced.

## Known limitations

- Hierarchical named buses, per-voice routing, per-bus graph nodes, live per-bus EQ/reverb/compressor/limiter effect slots, bus gain and host-driven ducking are implemented. Arbitrary sends/returns and automatic side-chain metering are not implemented.
- No first-class AudioSourceComponent, AudioListenerComponent or serialized scene audio component yet.
- No device enumeration, explicit device switching or reconnect policy exposed through GPlatform.
- No microphone capture/recording API surfaced yet.
- No Opus voice-chat transport, jitter buffer or multiplayer integration.
- No STT/TTS provider integration or NPC conversation manager.
- No audio import/cooking metadata beyond the existing registry's extension classification.
- Windows/MSVC build and audible device playback require verification on a Windows host; they have not been run in this environment.


## DSP chain reclamation and publication

Live bus DSP chains use a bounded, control-thread retirement set (8 old chains per bus).
A replacement is fully constructed and mutated before publication. Publication uses a
sequentially-consistent exchange of the chain pointer; callback entry increments
`activeReaders` before loading that pointer and decrements it only after processing. These
operations share sequentially-consistent ordering, so any callback that could have loaded
the old pointer is represented in the reader count when the writer tests for quiescence.
A chain is destroyed only by a later control-thread collection after the reader count is
observed as zero. Callbacks never collect or destroy chains.

Before each replacement, the control thread reclaims previously retired chains only when
there are no active readers. If all 8 retirement slots remain occupied, replacement returns
`false` before publishing anything; the current chain remains live and unchanged. Callers
may retry on a control thread or surface backpressure to their UI. This is intentionally
bounded and may reject rapid edits while a callback remains active. Shutdown stops the audio
engine, uninitializes graph nodes, waits for any in-flight node process call to leave on the
control thread, and then destroys active and retired chains as bus state is torn down.

Lifecycle:

```text
Created -> Prepared -> Published -> Retired -> Reclaimable -> Destroyed
                                      |             ^
                                      |             |
                                      +-- readers still active --+
```

The transition to `Destroyed` is forbidden while `activeReaders != 0`. The protocol protects
DSP-chain replacement/removal of effects inside a replacement chain; it does not turn
miniaudio graph mutation, voice operations, or arbitrary engine teardown into callback-safe
operations. Existing voice APIs remain control-thread operations. The audio engine still
requires platform build and real-device stress verification before making a hard real-time
claim.


## Feature 7 — PCM DSP quality and stability improvements

The fixed-capacity PCM chain now supports five RBJ cookbook biquad modes:
peaking EQ, low-pass, high-pass, low shelf, and high shelf. The filter coefficients
are prepared when an effect is added or a replacement chain is built; the audio
processing loop uses the transposed direct-form II state update. Frequency must
remain below 0.49 of the configured sample rate, Q is limited to 0.05–20, and
peaking/shelf gain is limited to ±24 dB. The API still exposes one frequency/Q
pair per filter; it does not claim a multi-band graphic EQ or an automated
coefficient crossfade.

The compressor uses a linked-channel RMS-amplitude detector, attack/release
one-pole envelope smoothing, a configurable soft knee, ratio, threshold, and
makeup gain. The detector is shared across all channels to avoid changing the
stereo image when one channel is louder. Threshold is limited to -60..0 dB,
ratio to 1..40, knee to 0..24 dB, makeup gain to ±24 dB, attack to
0.1 ms..1 s, and release to 1 ms..5 s.

The limiter uses the ITU-R BS.1770-5 Annex 2 four-phase, 12-tap-per-phase
FIR interpolator to estimate 4x oversampled true peaks. At 48 kHz the detector
stream is 192 kHz. Its six-input-frame group delay is included in the preallocated
audio delay; configured lookahead is limited to 2,041 frames so the combined
lookahead and filter delay fit the 2,047-frame ring. A monotonic peak deque
tracks the maximum interpolated peak over that window. Gain reduction is
immediate and recovery follows a one-pole release. The configured ceiling is
represented in linear float amplitude. The final PCM output is still bounded
to [-1, 1] as a separate format-safety step, and that final bound must not be
mistaken for the limiter algorithm itself. The 4x detector does not reach the
192 kHz minimum suggested by BS.1770 for input sample rates below 48 kHz; those
rates require a higher oversampling factor for the same measurement guidance.

The feedback reverb remains a single fixed-delay comb-style effect with a
71 ms delay line and feedback derived from the requested decay time using a
-60 dB decay target. It is not a multi-line room model, convolution reverb, or
stereo-diffuse algorithm. Its per-effect delay memory is prepared with the
effect slot and its feedback coefficient is computed off the processing path.

AudioDspChain::GetProcessingStats() exposes cumulative atomic counters for
processed frames, processed buffers, non-finite input/intermediate samples
replaced with zero, and output samples bounded by the final PCM safety range.
Counters are per chain instance. The live engine exposes the current chain snapshot through AudioEngine::GetBusDspProcessingStats(busName); a successful chain replacement starts a new counter epoch because it publishes a fresh chain. They do not claim to count every allocation or
destruction in the process, nor do they measure callback duration. Reading the
snapshot is safe from another thread; values can advance while a snapshot is read.

Input samples and every effect stage are checked for non-finite results. Such
values are replaced with zero before reaching the next stage and are counted.
Finite values outside the final PCM range are counted before the final bounded
write. This is defensive signal containment, not a substitute for finding the
source of invalid DSP state.

The DSP quality tests use deterministic sine signals at 22,050, 44,100, 48,000,
and 96,000 Hz to compare low-pass passband/stopband RMS at four sample rates, verify high-pass DC rejection and reverb impulse-tail decay, measure compressor
steady-state attenuation, assert the limiter ceiling on a sustained high-level
stereo sine, validate NaN/Inf containment and instrumentation, and reject an
unrepresentable limiter lookahead. These are test definitions until the target
has been built and executed.

Live effect edits build and publish a prepared replacement on the control thread. The live node crossfades the previous and replacement chains over 20 ms and retains the previous chain until the transition ends and a later control-thread collection observes zero readers. A second edit during an active transition is rejected as bounded backpressure and must be retried by the caller. Bus output gain uses a 10 ms linear ramp, and the independent `GainRamp` effect provides a configurable one-shot linear-amplitude transition between start and end gain levels. Automated filter coefficient smoothing and geometry-aware/convolution spatial reverb remain outside the implemented scope. The 4x true-peak detector follows the BS.1770-5 48 kHz coefficient set; lower input sample rates need a higher oversampling factor for full standard-rate guidance. Windows x64/MSVC and live-device stress runs are still
required for platform and backend verification.


### Live transitions, additional effects, and callback telemetry

Each successful live DSP-chain replacement publishes a fixed per-bus transition descriptor. The audio callback processes the old and new chains frame-by-frame and linearly crossfades them over 20 ms. The old chain remains in the bounded retirement set until the transition has completed and a later control-thread collection observes zero active readers. A second replacement during an active fade is rejected as explicit backpressure; callers should retry from a control thread. The callback does not allocate a block-sized second buffer.

Bus output gain and queued gain commands now update a target value. The callback applies a 10 ms linear ramp from its current gain to the latest target, avoiding a discontinuous scalar gain step. The ramp state is callback-owned; producers only publish the atomic target.

Two fixed-memory effects are available: a feedback Delay with a bounded delay line and feedback coefficient, and a normalized tanh Saturation stage with configurable drive and wet mix. They share the preallocated per-slot delay memory and do not allocate while processing.

`GetBusDspRuntimeStats` reports callback count/frames, cumulative/average/maximum callback duration and DSP-only processing duration, current/maximum active readers, pending retired chains, transition state, crossfade/ramp frame totals, chain publications/retirements/reclamations, and retirement backpressure. `estimatedCpuLoad` divides measured callback wall time by the audio duration represented by processed frames. It is a diagnostic estimate, not a portable hardware CPU counter; timer overhead and scheduler effects are included. The source-level counters and test assertions are not evidence of a successful platform test run.

The vcpkg builtin registry is pinned by `vcpkg-configuration.json` to baseline `db20020a4860fff83f4345c0f67f24eba553b7d7`. At that baseline, the miniaudio port manifest resolves to version `0.11.26`. Updating the baseline is an explicit dependency update and should be reviewed as such.


### Lifetime and timing instrumentation scope

The DSP chain also maintains process-wide atomic lifetime totals for chain objects and effect-slot objects created and destroyed. These totals include standalone chains and temporary replacement-chain copies across all audio-engine instances; they are not per-bus counters. Per-bus runtime stats expose the process-wide totals alongside average, cumulative, and maximum callback wall time. The callback CPU-load estimate uses total callback wall time; the DSP-only estimate uses the measured chain-processing interval. Both ratios divide measured wall time by processed audio duration and must not be interpreted as a hardware CPU utilization counter. Lifetime counters describe C++ DSP objects only; they do not count miniaudio's internal allocations or native voice/device objects.


### Stereo multi-tap room reverb

The optional `RoomReverb` effect adds four staggered feedback taps per channel, channel-pair decorrelation/crossfeed controlled by `roomWidth`, and decay feedback derived from the requested decay time. Its fixed delay storage reuses the preallocated per-effect delay memory. The original `Reverb` type remains unchanged for compatibility. This is a compact stereo room-style algorithm, not a geometry-aware acoustic simulator or convolution reverb; it does not model source/listener positions, room dimensions, or HRTF spatialization.


The limiter's `truePeakOvershootsDetected` counter records frames where the interpolated 4x peak exceeded the raw sample peak. The filter coefficients are from ITU-R BS.1770-5 Annex 2; the implementation uses normalized phase coefficients and includes the FIR group delay in the lookahead path. Reference: https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I%21%21PDF-E.pdf


The standalone `GainRamp` effect prepares its start/end linear gains and ramp step when the chain is built. Processing applies the current gain then advances a fixed frame counter; it performs no per-frame allocation or coefficient calculation. The ramp is one-shot per effect instance and restarts when the effect is reset in a newly prepared chain.

### Transition shutdown regression coverage

The audio test suite now creates a live DSP-chain replacement on a headless engine,
verifies that the crossfade descriptor and one retired chain remain pending when no
render callback has advanced the transition, and then shuts the engine down. The test
compares process-wide DSP chain/effect creation and destruction deltas to ensure both
sides of that unfinished transition are reclaimed during teardown.

This deterministic headless case covers shutdown with a pending transition, not a
callback that is deliberately held after acquiring a reader reference. A deterministic
late-reader test still requires a test-only callback gate or an equivalent controlled
reader harness; the existing real-device stress test only observes naturally occurring
callback overlap and is not a substitute for that proof. No build or test result is
implied by adding these test definitions.
The `RoomReverb` regression test also renders a four-second left-only stereo impulse
through the multi-tap room effect. It checks finite output, non-zero right-channel
energy, channel decorrelation, and a lower late-tail energy than the early reflection
field. This is signal-level coverage of the implemented stereo room algorithm; it
does not validate geometry-dependent impulse responses or HRTF localization.

## Feature 8 — Headless PCM integration verification

`AudioEngine::ReadPcmFrames(float*, uint64_t, uint64_t&)` is the existing
headless/offline endpoint. It is valid only after successful initialization with
`AudioEngineConfig::noDevice = true`; it delegates to miniaudio's
`ma_engine_read_pcm_frames`, so the generated samples come from the initialized
engine graph and its attached voices, bus nodes, and DSP processing. It is not a
second DSP implementation and does not require a physical audio endpoint. The
method is an offline/control-side API: it currently takes the engine mutex and
must not be presented as a real-time callback API.

The audio integration test creates a deterministic 48 kHz mono PCM WAV fixture,
plays it through `PlayFile`, and captures interleaved float PCM at the engine
output. Its PCM analyzer accumulates in double precision and reports peak, RMS,
mean/DC offset, clipped-sample count, zero-sample count, and non-finite-sample
count. A single-frequency DFT projection checks that the expected 440 Hz tone is
present and that an unrelated 1 kHz component is sufficiently lower.

The test also verifies exact silence from an initialized graph with no voices,
invalid/null and zero-frame read behavior, failure after shutdown, repeated
headless initialization, and stable output when rendering one continuous block
versus a sequence of irregular blocks (including one-frame reads). Independent
fresh-engine renders are compared with explicit floating-point tolerances.
Mono at 44.1 kHz, stereo at 48 kHz, and six-channel output at 48 kHz are exercised
using the same real file voice. The broader `GPlatform.Audio` test continues to
cover actual bus routing/gain, command consumption, multi-bus mixing, live DSP
effects, and DSP-chain replacement through `ReadPcmFrames`.

These are source-level regression checks until `GPlatformAudioTests` has been
built and run on a supported Windows x64/MSVC environment. The current project
CMake configuration explicitly rejects non-Windows platforms and the runtime
requires MSVC plus Windows system libraries, so Linux CMake execution cannot
validate this target. Offline PCM functional tests do not establish device
callback deadline performance or prove that `ReadPcmFrames` is lock-free.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 7 may depend on systems in Level 7 and all lower levels (Levels 1 through 6). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
