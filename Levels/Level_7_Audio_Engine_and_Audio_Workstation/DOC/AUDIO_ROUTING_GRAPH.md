# Formal Audio Routing Graph

## Ownership

Level 7 AudioMixing owns routing topology, route validation, send tap semantics,
and publication of runtime mixer graphs. Consumers construct candidates through
the public Bus, Send, and sidechain contracts; they never mutate the live
callback graph.

## Graph model

- A vertex is a mixer bus with a unique, non-reserved bus ID.
- An enabled send is a directed signal-flow edge source -> destination.
- Track, Group, AuxReturn, and Master buses may receive sends. Master may not
  originate a send. This permits track-to-track, track-to-group, group-to-aux,
  aux-to-group, and multi-source auxiliary-return routing.
- A sidechain dependency is detector source -> target bus. It participates in
  ordering and cycle detection although it does not add audible samples.
- A valid graph has exactly one Master bus, an audible send path from every
  non-Master bus to Master, and an acyclic combined send/sidechain graph.
- Self edges, unknown endpoints, duplicate source/destination pairs, invalid
  tap points, invalid gains, and cycles are rejected before publication.

## Send tap points

Each Send owns an independent level, enabled state, and tap point:

| Tap | Signal position |
|---|---|
| PreFader | After the source bus sidechain dynamics stage, before its channel fader and pan. |
| PostFaderPrePan | After the source channel fader, before its pan law. |
| PostFaderPostPan | After the source channel fader and pan law. |

The legacy `Tap::PostFader` enumerator remains an alias of
`Tap::PostFaderPostPan`, preserving existing aggregate initializers and
routing behavior. A pre-fader send is independent of the source bus gain;
post-fader sends follow that gain. Send level is applied after the selected tap.

An AuxReturn is an ordinary routable bus with a dedicated semantic kind. It can
receive multiple sends, apply its own gain/pan/mute/solo and sidechain settings,
and route its summed signal onward. The graph does not create hidden return
buffers: the caller supplies one interleaved buffer per bus for each block.

## Headroom and output boundary

Intermediate Track, Group, and AuxReturn buffers retain finite floating-point
headroom and are not clipped to [-1, 1]. This prevents a sum of multiple sends
from being irreversibly clipped before it reaches the master. The Master bus is
the PCM output boundary and clamps its final samples to [-1, 1]; its clipping
meter counts samples that cross that boundary. Non-finite samples are replaced
with zero and counted as invalid. Peak/RMS/true-peak meters report the processed
bus signal, with intermediate-bus peaks allowed to exceed 1.0.

## Validation

AudioMixingGraph::Compile() uses bounded Kahn topological sorting over fixed
arrays. It counts incoming dependencies from enabled sends and sidechains,
then visits zero-indegree buses. A candidate is rejected unless every bus is
visited and Master is last. A separate reachability check requires every
non-Master bus to reach Master through enabled audio sends. Limits are 32 buses,
96 sends, and one sidechain dependency per target bus.

## Atomic update protocol

1. The control thread creates a PreparedAudioMixingGraph from complete bus,
   send, and sidechain spans. Allocation and validation happen off-callback.
2. Create() returns no candidate if any field or graph invariant is invalid.
   The active graph is untouched.
3. Publish() transfers ownership only if the single pending slot is empty.
   Otherwise it returns false and preserves caller ownership.
4. At the start of an audio block, the callback adopts the pending pointer with
   an acquire/release atomic exchange. The whole graph becomes active at one
   block boundary; partially edited topology is never visible.
5. The outgoing graph enters a bounded SPSC retire queue. The callback never
   destroys graphs. A maintenance thread calls CollectRetired().
6. A full retire queue defers adoption and preserves the pending graph.

The exchange requires lock-free pointer atomics, one publishing control thread,
and one audio callback consumer. Quiesce the callback before destruction.

## Real-time contract

The callback uses bounded pointer/atomic operations and the existing
fixed-capacity ProcessBlock() implementation. It does not allocate, free, lock,
wait, compile, perform I/O, or release shared ownership. Graph construction
and retirement collection are control-plane operations. Send processing is
bounded by MaxSends * frames and uses caller-owned buffers only.

## Failure semantics

- Invalid candidate: Create() returns null; active graph is unchanged.
- Pending slot occupied: Publish() returns false; caller retains ownership.
- Retire queue full: current graph continues and adoption is deferred.
- Invalid block arguments: processing returns false; active graph is retained.
- Shutdown: callback quiescence is required before exchange destruction.

## Verification

`GPlatform.AudioMixing` covers pre-fader, post-fader/pre-pan, and
post-fader/post-pan sends; multi-source auxiliary returns; track-to-track
routing; intermediate floating-point headroom; master-only clipping; sidechain
processing; and cycle rejection.
`GPlatform.AudioMixing.GraphExchange` covers multi-hop send-cycle rejection,
sidechain-cycle rejection, pending-slot backpressure, block-boundary adoption,
retirement, and invalid block handling.


## Per-effect processing order, fader placement, mix and latency

`AudioEffectProcessingChain` is the fixed-capacity execution contract for serial
insert effects. The control thread configures the chain before publishing it to
the audio callback; the callback treats its configuration and processor state
ownership as immutable. The rack has eight effect slots and supports up to
eight bus channels. It does not allocate, lock, or destroy processors while
processing.

- **Order:** effects execute in stable slot order. `MoveEffect(from, to)`
  changes that order without rebuilding the processor callback or changing
  unrelated slot settings.
- **Fader position:** each effect is assigned to `PreFader` or `PostFader`.
  All pre-fader inserts run in slot order, the channel fader is applied once,
  and all post-fader inserts then run in slot order. Nonlinear effects make
  the distinction observable; the rack does not infer placement from UI order.
- **Bypass:** `SetBypassed` bypasses processing but retains the slot, its
  ordering, declared latency and dry-path alignment. It is not implemented by
  removing or moving the effect.
- **Dry/wet:** every effect has independent linear `dryGain` and `wetGain`
  values in [0, 2]. The original bus signal is preserved before channel
  conversion and mixed with the processed return after conversion. A failed
  processor frame falls back to the latency-aligned dry path and increments a
  diagnostic counter.
- **Channel mapping:** each effect declares its processing channel count and
  fixed input/output matrices. The input matrix maps bus channels into the
  effect's channel domain; the output matrix maps the processed channels back
  to the bus. Identity mapping is the default. Explicit matrices support
  mono/stereo folds, duplication, and custom multi-channel layouts.
- **Latency:** each processor declares its fixed integer `latencyFrames`.
  The rack delays that effect's dry branch by the same number of frames before
  dry/wet summation, keeping the two branches time-aligned. Total serial rack
  latency is the sum of declared slot latencies, including bypassed slots so
  bypass does not shift downstream timing. The declaration must match the
  processor's actual fixed latency; time-varying or block-varying latency is
  not supported by this rack.
- **Real-time boundary:** processors are non-owning function/context pairs.
  Their code and context must outlive the rack and obey the callback's
  allocation-free, non-blocking contract. Configure or replace the rack only
  off the audio thread and publish an immutable prepared instance through the
  owning graph-exchange mechanism. The rack deliberately does not make
  concurrent control-thread mutation safe.

The effect rack keeps intermediate floating-point headroom and does not clamp
each insert. The downstream bus/master output boundary remains responsible for
final clipping and output metering.

Verification is registered as `GPlatform.AudioDSP.EffectProcessingChain`.
It covers pre/post-fader nonlinear behavior, per-effect dry/wet, bypass,
deterministic reordering, stereo-to-mono-to-stereo matrix mapping, declared
latency alignment, and invalid configurations.

The rack exposes `ProcessAudioDspChainAdapter` to host the existing built-in
`AudioDspChain` implementation in an insert slot. The adapter validates the
wrapped chain's channel count before processing and returns a dry-fallback
failure for mismatches. The wrapped chain is non-owned and must outlive the
rack. Call `PrepareAudioDspChainForRackMix()` on the control thread before
processing when the rack owns the dry/wet blend; it sets built-in Reverb, Delay,
RoomReverb and Saturation stages to fully wet so their internal mix is not
applied a second time.
