# Formal Audio Routing Graph

## Ownership

Level 7 AudioMixing owns routing topology, route validation, and publication of
runtime mixer graphs. Consumers may construct candidates through the public
Bus, Send, and sidechain contracts, but may not mutate the live callback graph.

## Graph model

- A vertex is a mixer bus with a unique, non-reserved bus ID.
- An enabled send is a directed signal-flow edge source -> destination.
- A sidechain dependency is detector source -> target bus. It participates in
  ordering and cycle detection although it does not add audible samples.
- A valid graph has exactly one Master bus, an audible send path from every
  non-Master bus to Master, and an acyclic combined send/sidechain graph.
- Self edges, unknown endpoints, duplicate sends, invalid destination kinds,
  invalid gains, and cycles are rejected before publication.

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
and retirement collection are control-plane operations.

## Failure semantics

- Invalid candidate: Create() returns null; active graph is unchanged.
- Pending slot occupied: Publish() returns false; caller retains ownership.
- Retire queue full: current graph continues and adoption is deferred.
- Invalid block arguments: processing returns false; active graph is retained.
- Shutdown: callback quiescence is required before exchange destruction.

## Verification

GPlatform.AudioMixing.GraphExchange covers multi-hop send-cycle rejection,
sidechain-cycle rejection, pending-slot backpressure, block-boundary adoption,
retirement, and invalid block handling.
