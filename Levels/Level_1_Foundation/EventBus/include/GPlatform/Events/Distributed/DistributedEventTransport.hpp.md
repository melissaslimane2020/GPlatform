# DistributedEventTransport.hpp

## Purpose

`DistributedEventTransport.hpp` defines the transport boundary used by the distributed EventBus. It is the narrow I/O abstraction between the distributed-event protocol/security layer and a concrete byte-stream or message transport.

The header is a foundational contract, not a TCP implementation. It must let `Distributed::Node` exchange complete opaque frames without depending on sockets, DNS, TLS libraries, operating-system handles, or a particular deployment topology.

This document describes the **required architectural contract** for this header. It intentionally distinguishes that target contract from gaps visible in the currently inspected implementation; it does not treat an incomplete declaration as proof that the full contract is already implemented.

## Canonical ownership and boundaries

- **Owner:** Level 1 Foundation, EventBus.
- **Public API namespace:** `GPlatform::Events::Distributed`.
- **Canonical header:** `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp`.
- **Implementation boundary:** concrete transports implement the interface; `Distributed::Node` owns protocol, peer/topic policy, authentication integration, integrity checks, replay rules, and event semantics.
- **Build contract:** C++20; the public header should depend only on standard-library facilities and other stable public EventBus contracts.
- **Consumers:** `DistributedEventNode.hpp`, the TCP client transport, test/fake transports, and separately deployed ingress/session adapters.

The transport must not become the owner of event serialization, event schemas, durable outbox state, acknowledgements, peer identity, topic authorization, or application dispatch.

## Required interface shape

The abstraction must cover both directions because the distributed node receives frames through the same injected transport boundary that it uses to send them. The canonical contract should expose:

| Operation | Required behavior |
|---|---|
| `Send(frame, error)` | Send exactly one complete opaque frame or report failure. |
| `Send(frame, error, stop, deadline)` | Send with cooperative cancellation and an absolute `steady_clock` deadline. |
| `Receive(frame, error)` | Receive exactly one complete opaque frame, subject to the concrete transport's documented receive timeout/cancellation policy. |
| `Receive(frame, error, stop, deadline)` | Receive one complete frame while honoring cancellation and an absolute deadline. |
| `Close()` | Idempotently transition the transport to closed, wake blocked I/O, and prevent new operations. |
| virtual destructor | Permit safe destruction through a base-class pointer. |

The overloads that accept a stop token and deadline should have a well-defined compatibility strategy. A fallback may delegate to a legacy overload only when the limitation is explicit: checking cancellation before and after a blocking call does **not** interrupt that call and cannot guarantee a hard deadline. Production transports must override the cancellable overloads and make blocked I/O interruptible.

The interface should remain small. Connection configuration, endpoint selection, socket options, TLS configuration, retry policy, and platform handles belong to concrete implementations or higher-level composition.

## Frame contract

A transport moves opaque byte frames. It does not parse `FrameHeader`, decode `EventEnvelope`, inspect event IDs, or interpret application payloads.

1. A successful send transfers one complete frame without changing its bytes or order.
2. A successful receive returns one complete frame, not a partial stream fragment and not multiple concatenated frames.
3. A transport must preserve frame boundaries even when its underlying medium is a byte stream.
4. Frame size must be bounded before allocating memory for inbound data. The configured bound must be consistent with the protocol/node limit.
5. Empty frames and frames exceeding the configured maximum must fail deterministically.
6. A failed or interrupted operation must not expose a partially received frame as a successful result. Clear or leave the output in a documented safe state on failure.
7. A transport must not silently truncate, normalize, re-encode, reorder, or otherwise mutate frame bytes.

For the current TCP framing convention, the wire representation is a four-byte unsigned **big-endian** length prefix followed by exactly that many frame bytes. The prefix is transport framing and is removed before the complete frame is returned to `Node`. It is not the distributed protocol's own 24-byte `FrameHeader`.

The abstract interface should not force every future transport to use the TCP length-prefix convention. A datagram, in-process queue, named pipe, or message-broker adapter may preserve message boundaries using its native mechanism while honoring the same complete-frame contract.

## Cancellation and deadline semantics

- Deadlines are absolute values from `std::chrono::steady_clock`, not wall-clock timestamps.
- A deadline applies to the entire operation, including waiting for internal serialization, connecting, writing/reading framing bytes, and transferring the frame body.
- Once cancellation is requested, the operation must stop making progress as soon as practical, release its operation state, and return failure with a useful non-secret diagnostic.
- An operation must not report success if cancellation was observed or its deadline expired before completion.
- A concrete implementation must arrange for cancellation and `Close()` to wake blocked socket or OS I/O. Merely checking a token after a blocking system call is insufficient.
- A deadline must not be reset for each partial read/write; doing so permits a slow peer to extend one logical operation indefinitely.
- The no-token compatibility overload may use an implementation-defined bounded I/O timeout, but its behavior must be documented.

A deadline is a bound on transport work, not a guarantee that remote application processing or durable event commit has completed.

## Concurrency and lifetime

The contract must state concurrency behavior instead of leaving it to accidental implementation details.

- Concurrent calls must be safe according to the documented model.
- At minimum, a concrete stream transport should serialize writes against other writes and reads against other reads so frame bytes cannot interleave.
- One read and one write may proceed concurrently when the concrete transport supports full-duplex operation.
- `Close()` may race with active operations. It must prevent new operations, interrupt active I/O, and coordinate native-handle retirement so a handle is not closed while another thread is still using it.
- `Close()` must be idempotent and safe from repeated shutdown paths.
- Destruction must not leave owned worker threads, callbacks, or native handles running against a destroyed object.
- The interface does not make concurrent destruction and arbitrary member calls valid C++; owners must still establish object lifetime before invoking methods.

If a transport cannot support concurrent full-duplex use, that restriction must be explicit and enforced rather than silently corrupting the byte stream.

## Error reporting

The `error` output is diagnostic text for the caller, not a protocol field.

- Clear stale error text on entry to an operation that may succeed.
- On failure, provide a stable, actionable category and enough context to diagnose the failure.
- Do not expose credentials, proofs, private keys, session secrets, plaintext event payloads, or sensitive endpoint metadata in diagnostics.
- Do not use an empty error string to represent failure unless the API explicitly documents another error channel.
- Do not throw for ordinary I/O failures; report them through the return value and error output. Constructor/configuration failures may use documented exceptions.
- A failure after some bytes have reached a peer is an ambiguous delivery outcome. The caller must rely on protocol sequence/idempotency and durable outbox rules, not assume that a failed send means the peer received nothing.

## Connection and security boundaries

The base interface must not imply that a connected peer is trusted.

- Transport connectivity is not peer authentication.
- A TCP connection does not establish an authenticated GPlatform peer identity.
- Authentication, authorization, authenticated encryption, integrity validation, and replay protection remain in the configured distributed security/protocol path.
- Do not put peer identity, topic authorization, or application trust decisions into a generic transport implementation.
- TLS/mTLS may protect network metadata and endpoint identity where required, but it does not replace the EventBus frame-security contract.
- Do not log proofs, keys, tokens, decrypted payloads, or complete protected frames.

The current `TcpTransport` is an outbound TCP client. It resolves and connects to a configured host/port; it does not bind, listen, accept, or manage server-side sessions. Inbound deployments require a separately owned ingress service. That service must bound connection admission and per-session resources, isolate each accepted socket, apply handshake/frame/idle/shutdown deadlines, and pass only complete frames through the configured security and node-processing path. See [DISTRIBUTED_TRANSPORT.md](../../../../DISTRIBUTED_TRANSPORT.md) and [SECURITY.md](../../../../SECURITY.md).

## Relationship to adjacent distributed components

| Component | Responsibility relative to the transport |
|---|---|
| `DistributedEventProtocol.hpp/.cpp` | Encodes and validates protocol frames, including version, sequence, payload size, and integrity metadata. |
| `DistributedEventEnvelope.hpp` | Encodes event identity, schema, routing metadata, tracing fields, and payload into the protocol body. |
| `DistributedEventSecurity.hpp` | Defines authentication, authorization, frame protection, and verification/decryption. |
| `DistributedEventNode.hpp` | Coordinates transport I/O with security, sequence/replay checks, peer limits, and receive/send semantics. |
| `TcpTransport.hpp/.cpp` | Implements outbound TCP connectivity, length-prefixed framing, socket options, bounded I/O, cancellation, and close coordination. |
| `PeerStateStore.hpp/.cpp` | Persists peer sequence/replay state; it is not a transport concern. |
| `DistributedOutboxSender.hpp` and EventOutbox | Prepare reliable outbound frames and retain events until the acknowledgement workflow completes. |
| ingress/session adapter | Owns accepted inbound sockets and maps each isolated session to the transport contract. |

The transport must not mark an event as processed, persist a peer sequence, acknowledge an event, or remove an outbox item. Those operations belong to the node, consumer, peer-state, and outbox/acknowledgement layers.

## TCP implementation expectations

A conforming TCP client implementation should:

- validate host, port, maximum frame size, and positive timeout settings before use;
- resolve addresses and connect without holding unrelated EventBus locks;
- handle partial socket reads and writes until the complete prefix/frame has transferred;
- encode/decode the four-byte big-endian frame length consistently;
- reject zero-length and oversized inbound frames before body allocation;
- apply one absolute operation deadline across the complete transfer;
- serialize same-direction operations and define full-duplex behavior;
- handle peer disconnects, resets, and timeout errors without leaking handles;
- make cancellation and close interrupt blocked I/O;
- avoid unsafe automatic retries after an ambiguous partial send unless the protocol explicitly makes retransmission safe;
- expose no server/listener behavior unless a distinct server-side type and lifecycle are implemented.

The TCP transport is a transport adapter only. It is not a message broker, durable queue, event processor, acknowledgement engine, or security provider.

## Configuration and resource policy

The abstract interface should not grow a generic bag of transport-specific settings. Concrete configuration types should own their own validation. Every concrete transport must nevertheless document:

- maximum accepted frame size and when it is checked;
- connect, read, write, idle, and shutdown timeout semantics;
- whether it reconnects after a failure and under what conditions;
- whether receive is blocking, polling, or deadline-bound;
- concurrency guarantees;
- ownership and lifetime of native resources;
- cancellation and close behavior;
- whether the transport is client-only, server-side, or in-process.

Resource use must be bounded. A peer must not be able to trigger unbounded frame allocation, unbounded pending operations, unbounded reconnect loops, or unbounded session creation through this abstraction.

## Testing and acceptance criteria

Tests should target the contract independently of any real network and then verify the TCP adapter.

### Interface/fake-transport tests

- A fake transport records exact frame bytes and proves that send/receive do not mutate them.
- A fake transport returns partial/failure conditions without exposing partial data as success.
- Empty and over-limit frames are rejected.
- Cancellation before entry, during an operation, and immediately before completion returns failure.
- An expired absolute deadline is rejected; a slowly progressing operation cannot extend the deadline by resetting a per-chunk timeout.
- `Close()` is idempotent, rejects subsequent calls, and wakes blocked send and receive operations.
- Concurrent sends do not interleave frames; concurrent receives do not consume the same frame twice.
- Full-duplex send/receive behavior matches the documented guarantee.
- Error output is deterministic enough for diagnosis and contains no secrets.

### TCP transport tests

- loopback connect, complete frame send, complete frame receive, and reconnect behavior;
- fragmented prefix and fragmented body reads;
- multiple frames over a connection without boundary loss;
- zero-length and oversized prefixes rejected before allocation;
- peer close/reset during prefix, body, and send;
- stalled peer bounded by the absolute deadline;
- cancellation and `Close()` wake blocked send and receive;
- repeated close and destruction after active operations;
- concurrency races under ThreadSanitizer where supported;
- platform coverage for Windows Winsock and supported POSIX targets.

### Integration tests

- `Node` applies security and protocol validation after transport receive;
- malformed, unauthenticated, unauthorized, corrupted, stale, and replayed frames are rejected;
- a transport failure leaves durable outbox work recoverable;
- duplicate retransmission is handled by the protocol/peer-state layer, not hidden by transport-level event semantics;
- process restart preserves the outbox and peer-state guarantees.

The EventBus test configuration is controlled by `GPLATFORM_EVENTS_BUILD_TESTS`, with optional stress, fuzz, and sanitizer profiles defined by the EventBus CMake project. Tests must be run through the repository's approved manual process; documentation work must not trigger GitHub Actions or any workflow.

## Current-source conformance notes

The following are observations from the source revision reviewed for this document, not desired limitations of the public contract:

1. The current `Transport` declaration exposes the legacy `Send(frame, error)`, the cancellable/deadline `Send` fallback, and `Close()`, but does **not** declare `Receive`.
2. `TcpTransport` currently declares and implements `Receive`, while `Distributed::Node::Receive` calls `transport_->Receive` through a `std::shared_ptr<Transport>`. The base-interface mismatch must be resolved in implementation before the polymorphic receive path can be considered compile-correct.
3. The base fallback for cancellable `Send` can only check cancellation/deadline before and after the legacy call. It cannot interrupt a legacy blocking implementation.
4. The TCP implementation supplies a cancellable send overload and has explicit operation/close coordination. The abstract contract should gain the corresponding receive-side deadline/cancellation contract rather than leave receive cancellation unspecified.
5. `DISTRIBUTED_TRANSPORT.md` correctly describes the TCP implementation as outbound-client-only. Do not document it as a listener or server.

These gaps should be fixed in the header and concrete implementations as a coordinated API change, with fake-transport, TCP, node, and integration tests updated together. This README does not claim those code changes have already been made.

## Include and usage

The public include path is:

```cpp
#include <GPlatform/Events/Distributed/DistributedEventTransport.hpp>
```

A consumer should normally receive a `std::shared_ptr<Distributed::Transport>` through composition and pass it to `Distributed::Node`. It should not construct native sockets or bypass the transport boundary inside the node.

A minimal custom transport used in tests must implement the complete interface, preserve frame boundaries, honor documented error semantics, and provide deterministic close behavior. Production transports must additionally satisfy the resource, security-boundary, deadline, and concurrency requirements above.

## Change-management rules

Changes to this contract require coordinated review of:

- every concrete `Transport` implementation and test fake;
- `DistributedEventNode.hpp` send/receive paths;
- TCP framing and socket lifecycle;
- cancellation/deadline behavior;
- peer-state, replay, and outbox integration tests;
- EventBus CMake/test registration and installed public headers.

Do not silently change wire framing, sequence semantics, or security behavior as part of an interface-only refactor. Any wire-format change requires explicit protocol versioning and compatibility tests.
