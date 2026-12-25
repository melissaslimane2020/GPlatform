# TcpTransport.hpp — Distributed TCP Client Transport Contract

## 1. Purpose

`TcpTransport.hpp` declares the concrete TCP implementation of the distributed EventBus transport abstraction. It is the network byte-stream adapter used to move already-serialized distributed frames between a GPlatform process and a remote TCP endpoint.

The class is deliberately an **outbound TCP client**. It resolves the configured remote host, establishes a client connection when the first send or receive operation needs one, and exchanges bounded length-prefixed frames over that connection. It is not a TCP server, listener, accept loop, connection pool, peer registry, TLS endpoint, or distributed-event protocol implementation.

This document defines the architectural role, public contract, expected invariants, lifecycle, wire framing, security boundary, operational constraints, and verification requirements of this header. It describes the contract that this component must preserve, while explicitly identifying implementation limitations that callers must not mistake for guarantees.

## 2. Ownership and architectural placement

- **Owning module:** Level 1 Foundation / EventBus.
- **Public include:** `<GPlatform/Events/Distributed/TcpTransport.hpp>`.
- **Namespace:** `GPlatform::Events::Distributed`.
- **Concrete abstraction:** `DistributedEventTransport.hpp` / `Distributed::Transport`.
- **Implementation:** `src/Distributed/TcpTransport.cpp`.
- **Build target:** `GPlatformLevel1EventBus`, with public aliases including `GPlatform::Level1::EventBus` and `GPlatform::Events`.
- **Language baseline:** C++20.
- **Platform socket dependencies:** Winsock (`ws2_32`) on Windows; the POSIX socket API on supported non-Windows platforms.
- **Adjacent contracts:** `DistributedEventNode.hpp`, `DistributedEventProtocol.hpp`, `DistributedEventSecurity.hpp`, and `DISTRIBUTED_TRANSPORT.md`.

The transport owns its client socket and its internal synchronization/lifecycle state. It does not own the EventBus, the distributed Node, peer identity policy, event sequencing, durable outbox state, encryption keys, or application callbacks.

The EventBus CMake target compiles `src/Distributed/TcpTransport.cpp` into the EventBus library. Consumers should link the exported EventBus target rather than compiling this implementation source independently.

## 3. Public API

### 3.1 `TcpTransportConfig`

The configuration describes the remote endpoint, maximum accepted frame size, socket I/O timeout, and optional TCP socket tuning.

| Member | Meaning | Contract |
|---|---|---|
| `host` | Remote DNS name or numeric address | Must not be empty. |
| `port` | Remote TCP port | Must be non-zero. |
| `maxFrameBytes` | Maximum complete frame payload accepted by this transport | Must be in the inclusive range 1 byte through 64 MiB. |
| `ioTimeout` | Socket I/O timeout | Must be positive. |
| `keepAlive` | Enables TCP keepalive when the platform accepts the socket option | Defaults to enabled. |
| `noDelay` | Requests TCP_NODELAY | Defaults to enabled. |
| `keepAliveIdleSeconds` | Idle duration before keepalive probes | Must be 1 through 86,400 seconds. |
| `keepAliveIntervalSeconds` | Interval between keepalive probes | Must be 1 through 3,600 seconds. |
| `keepAliveProbeCount` | Probe count before the peer is considered unavailable | Must be 1 through 255. |

`Valid()` is a local structural validation only. It does not resolve DNS, test reachability, verify that a port is listening, prove that the remote endpoint is trusted, or guarantee that the operating system will accept every requested socket option.

The transport constructor takes the configuration by value and stores its own moved copy. Invalid configuration causes `std::invalid_argument`. On Windows, Winsock 2.2 initialization is attempted once for the process and construction fails if that initialization fails.

### 3.2 `TcpTransport`

- `explicit TcpTransport(TcpTransportConfig)`: constructs a client transport. It does not establish a network connection.
- `~TcpTransport()`: invokes `Close()`.
- Copy construction and copy assignment are deleted. The socket and lifecycle state have one owning object.
- `Send(frame, error)`: sends one non-empty frame, subject to the configured maximum.
- `Send(frame, error, stop, deadline)`: provides a cancellable/deadline-aware send entry point.
- `Receive(frame, error)`: receives one complete frame into the caller-provided vector.
- `Close() noexcept`: permanently closes the transport and coordinates with active operations.

The class implements the abstract `Transport` contract. The base interface's deadline-aware overload is a compatibility fallback for legacy transports; this concrete implementation supplies its own cancellation behavior.

## 4. Responsibility boundaries

### 4.1 Responsibilities owned by TcpTransport

The implementation is responsible for:

1. Resolving the configured remote host and port.
2. Trying available stream/TCP addresses returned by the platform resolver.
3. Establishing and publishing one client socket safely.
4. Applying configured socket timeout, keepalive, and no-delay options where supported.
5. Serializing concurrent sends so frame prefixes and bodies cannot interleave.
6. Serializing concurrent receives so two readers cannot consume each other's frame bytes.
7. Encoding and decoding the transport-level four-byte length prefix.
8. Enforcing the configured frame-size limit before allocating an inbound body.
9. Handling partial socket reads and writes until the requested byte count is transferred or an error occurs.
10. Retiring failed sockets and attempting the implementation's bounded reconnect/retry behavior.
11. Waking blocked socket operations during close and delaying native handle destruction until guarded operations have exited.
12. Returning operational failure through `false` and the supplied error string.

### 4.2 Responsibilities explicitly outside TcpTransport

The transport does **not**:

- Listen on a local endpoint, bind a server port, accept inbound sockets, or create server-side sessions.
- Authenticate a peer, authorize a topic, validate a proof, encrypt/decrypt a frame, or manage keys.
- Interpret event IDs, event types, sequence numbers, checksums, acknowledgements, or retry semantics inside the distributed frame.
- Persist events, maintain durable peer sequence state, or acknowledge an outbox item.
- Guarantee exactly-once delivery or application-level delivery.
- Provide TLS, mutual TLS, certificate validation, or confidentiality for TCP metadata.
- Define reconnect backoff, circuit breaking, endpoint failover policy, or a fleet-wide connection quota.
- Own an application's worker pool or dispatch events to application code.

Those responsibilities belong to the distributed Node, security provider, protocol/state components, outbox/retry services, or a separately deployed ingress/network service.

## 5. Connection model and state

### 5.1 Lazy outbound connection

Construction validates configuration and initializes platform socket support. The first `Send` or `Receive` obtains the connection through `EnsureConnected`.

Connection establishment is serialized by `connectMutex_`. If a live socket has already been published, it is reused. Otherwise the implementation:

1. Resolves `host:port` using `getaddrinfo` with `AF_UNSPEC`, `SOCK_STREAM`, and `IPPROTO_TCP`.
2. Iterates the returned addresses.
3. Creates a candidate socket and switches it to non-blocking mode for connection establishment.
4. Calls `connect`; an in-progress connection is waited on for writability and then checked using `SO_ERROR`.
5. Restores blocking mode.
6. Attempts to configure socket send/receive timeouts and the requested TCP options.
7. Publishes the connected native handle atomically, provided the transport has not been closed concurrently.

A failed candidate is closed before the next address is attempted. Resolver storage is released with `freeaddrinfo`.

A successful TCP connect establishes a byte stream only. It does not establish an authenticated distributed peer.

### 5.2 State and synchronization

The header uses the following state:

- `socket_`: atomic published native socket value; `InvalidSocket` denotes no published connection.
- `closed_`: atomic terminal-close flag.
- `connectMutex_`: serializes connection creation and publication.
- `sendMutex_`: serializes complete outbound frames.
- `receiveMutex_`: serializes complete inbound frames.
- `lifecycleMutex_`: protects active-operation accounting and retired socket bookkeeping.
- `lifecycleChanged_`: notifies close waiters when active operations have drained.
- `activeOperations_`: count of operations that successfully entered through `OperationGuard`.
- `retiredSockets_`: native sockets that have been shut down but whose final close is deferred until no guarded operation can still use them.

The intended lock separation is important: connection establishment, outbound framing, inbound framing, and final handle retirement have different synchronization responsibilities. Future changes must not collapse these into one lock without proving that they preserve close progress and prevent frame interleaving.

### 5.3 Operation guard and socket retirement

Each public blocking send/receive path first acquires an `OperationGuard`. A closed transport rejects new operations. A successful guard increments the active-operation count and decrements it on scope exit.

When a socket fails, `Drop` delegates to `Retire`. Retirement atomically removes the expected socket from the published slot and shuts it down to interrupt blocked I/O. Native close is deferred while active operations remain, avoiding premature handle destruction while another operation may still hold the numeric socket value.

`Close()` marks the object terminal, removes and shuts down the published socket, waits until all active operations have exited, then closes the retired native handles. Calling `Close()` more than once is intended to be safe. The destructor uses the same path.

Callers must coordinate object destruction with all threads that might still call a member function. Internal operation accounting protects operations already admitted; it cannot make invoking a member function on an object whose lifetime has ended valid C++.

## 6. Transport wire framing

TCP is a byte stream, not a message protocol. One call to `send` or `recv` is not guaranteed to correspond to one application frame. The implementation therefore adds a transport envelope around each caller-supplied frame:

| Field | Width | Encoding |
|---|---:|---|
| Frame length | 4 bytes | Unsigned 32-bit, network byte order / big-endian |
| Frame body | Declared length | Exact opaque byte sequence supplied by the caller |

The prefix encodes the number of bytes in the frame body only. It does not include the four prefix bytes.

For a body length `N`, the sender writes the four-byte prefix and then exactly `N` body bytes. The receiver reads exactly four prefix bytes, decodes the unsigned length, validates it, allocates the body, and reads exactly that many bytes.

The body is opaque to TcpTransport. It is expected to be a serialized distributed protocol frame produced/consumed by the higher-level distributed protocol and Node.

### 6.1 Frame-size rules

- Empty outbound frames are rejected.
- Outbound frames larger than `maxFrameBytes` are rejected.
- Outbound lengths that cannot fit in the 32-bit prefix are rejected.
- Inbound zero-length frames are rejected.
- Inbound lengths larger than `maxFrameBytes` are rejected before body allocation.
- A malformed or oversized inbound length causes the current socket to be dropped and the receive operation to fail.
- The transport does not silently truncate a frame to fit the configured bound.

The transport maximum is independently configurable up to 64 MiB. The distributed Node's own `Config::maxFrameBytes` has a separate limit (currently at most 16 MiB). A deployment must configure compatible limits across the transport, Node, protocol decoder, and security provider. A larger transport allowance does not override a stricter upper-layer limit.

## 7. Send semantics

The ordinary send path:

1. Enters the operation lifecycle guard.
2. Rejects a closed transport, an empty frame, or a frame outside the configured bounds.
3. Acquires `sendMutex_` for the complete prefix-plus-body transaction.
4. Builds the four-byte big-endian length prefix.
5. Obtains or creates a connected socket.
6. Uses a partial-write loop to send the complete prefix and body.
7. Returns success only after both have been written.
8. On a socket write failure, retires that socket and performs the implementation's bounded retry loop.

The retry loop is limited to two attempts. It is not an unbounded retry policy and does not provide durable delivery. A write failure may occur after some bytes have already reached the remote TCP stack. The transport cannot determine whether the remote application received or processed a complete frame. The caller must use the distributed protocol's sequence/idempotency/acknowledgement mechanisms where delivery semantics require them.

A successful return means that the local socket API accepted all bytes for the frame. It does not prove that the remote application read, authenticated, decoded, persisted, or acted on the frame.

## 8. Receive semantics

The receive path:

1. Enters the operation lifecycle guard.
2. Acquires `receiveMutex_`.
3. Obtains or creates a connected socket.
4. Reads the complete four-byte prefix.
5. Validates the declared length before allocating.
6. Resizes the output vector to the declared frame size.
7. Reads the complete body.
8. Returns success only when the complete body has been received.

A failed header or body read retires the socket. The implementation can make a second receive attempt after reconnecting. If a receive attempt fails after partially filling the output buffer, the buffer is cleared before retry. The method returns failure after its bounded attempts are exhausted.

A successful `Receive` returns exactly one transport frame body. It does not authenticate or decode that body. The caller must pass it through the distributed Node/security/protocol pipeline before treating it as an accepted event.

The current API has no stop-token/deadline overload for `Receive`. Its interruption mechanism is `Close()`, which is terminal for the transport instance.

## 9. Cancellation, deadlines, and timeout distinctions

The deadline-aware send overload accepts a `std::stop_token` and an absolute `std::chrono::steady_clock::time_point`.

The current implementation checks cancellation/deadline before starting, installs a stop callback that begins transport close, and runs a deadline waiter that also begins close when the absolute deadline expires. The ordinary send operation is then performed under that cancellation arrangement.

**Important lifecycle consequence:** cancellation or deadline expiry is implemented by closing the transport. The object is not a reusable per-operation cancellation channel. After cancellation/deadline-triggered close, subsequent operations are rejected. A caller that needs to send again must create and configure a new transport instance.

Do not conflate the following time concepts:

- `ioTimeout` is used for socket connection readiness and is applied as the operating-system send/receive timeout where those options succeed.
- The deadline-aware overload receives an absolute steady-clock deadline for the whole send attempt.
- DNS resolution through `getaddrinfo` is a synchronous resolver call and is not made cancellable by the current implementation.
- The blocking send/receive loops may perform multiple system calls. A socket timeout applied to an individual blocking call is not automatically a strict end-to-end deadline for the entire multi-call frame transfer.
- The ordinary `Receive` call has no caller-supplied absolute deadline or stop token.

Callers requiring strict end-to-end bounds for DNS, connect, send, receive, and shutdown need a stronger resolver/I/O design rather than assuming that the socket timeout alone supplies that guarantee.

## 10. Socket options and platform behavior

### 10.1 TCP keepalive

When enabled, the implementation requests `SO_KEEPALIVE`. It then attempts platform-specific idle/interval/probe tuning:

- Windows uses `WSAIoctl(SIO_KEEPALIVE_VALS)` for idle and interval.
- POSIX platforms use `TCP_KEEPIDLE`, `TCP_KEEPINTVL`, and `TCP_KEEPCNT` when those constants are available.

These are best-effort operating-system settings. The implementation does not currently fail connection establishment merely because an optional tuning call is rejected. The actual probe-count configuration is applied on platforms exposing `TCP_KEEPCNT`; the Windows path shown configures idle and interval through `tcp_keepalive`.

Keepalive is not an application heartbeat, proof of peer identity, or guarantee that a remote EventBus process is healthy.

### 10.2 TCP_NODELAY

When `noDelay` is enabled, the implementation requests `TCP_NODELAY` to disable Nagle coalescing. The option is best effort; failure to set it is not currently surfaced as a connection failure.

This option affects packetization/latency tradeoffs, not message boundaries or reliability.

### 10.3 Blocking mode and timeouts

Connection establishment uses a non-blocking candidate socket and a writability wait followed by `SO_ERROR` inspection. After connection, the socket is restored to blocking mode and send/receive timeouts are requested through the platform socket options.

The current implementation does not propagate failure from every timeout or tuning `setsockopt` call. Applications must not interpret successful construction as proof that every requested operating-system option took effect.

## 11. Security model and trust boundary

TcpTransport is not a security provider.

The TCP connection and its length prefix are not authenticated by this class. The transport itself does not know the remote peer identity or event topic. It does not encrypt bytes, validate a proof, prevent application-level replay, or decide whether a peer may publish to a topic.

The intended distributed flow is:

1. The sender's distributed Node validates outbound peer/topic policy and the supplied proof through its configured `SecurityProvider`.
2. The security provider protects the serialized frame.
3. TcpTransport moves the protected bytes as a bounded TCP frame.
4. The receiving ingress/session adapter passes the protected frame to the receiving distributed Node.
5. The receiving Node/security provider authenticates the sender, authorizes the topic, verifies/decrypts the protected frame, and applies protocol/sequence/replay checks before the application consumes the event.

For production security-provider behavior, key provisioning, proof freshness, replay handling, and authenticated encryption, see `SECURITY.md`.

The EventBus frame protection does not hide TCP connection metadata or frame lengths. Deployments requiring network-layer peer authentication and confidentiality of transport metadata must add TLS 1.3 with mutual TLS at the network boundary. Do not describe TCP keepalive, TCP_NODELAY, or a protocol checksum as cryptographic protection.

### 11.1 Inbound topology is external

This class does not implement inbound TCP listening. A process that needs to accept remote events must deploy a separately owned TCP ingress service. That service owns bind/listen/accept, session limits, per-connection adapters, handshake and frame deadlines, shutdown, and isolation between accepted sockets.

The ingress must adapt each accepted socket to the `Distributed::Transport` contract and pass frames through the receiving Node/security pipeline. It must not dispatch raw frames directly to application handlers.

The supported topology and ingress responsibilities are defined in `DISTRIBUTED_TRANSPORT.md`. No `TcpServerTransport` or listener API should be inferred from this header.

## 12. Error reporting

The boolean return value is the success/failure signal. On failure, the caller should inspect the supplied error string for diagnostic context.

Current errors include invalid configuration at construction, closed transport, empty/oversized frames, DNS resolution failures, connection failures, send/receive system-call failures, and malformed inbound lengths.

The error string is diagnostic text, not a stable machine-readable error code. Callers must not branch on exact wording. The current socket error formatter reports the platform socket error number; it is not a structured `std::error_code` interface.

Production logging should add operation context and a correlation identifier at the caller boundary, while avoiding secrets, authentication proofs, encryption keys, and plaintext event payloads.

## 13. Concurrency and usage rules

- A single transport instance may serialize multiple callers' sends and multiple callers' receives, but sends and receives use distinct serialization mutexes.
- The transport maintains one published client socket, not one socket per peer or per operation.
- A send and a receive may therefore operate concurrently on the same TCP connection.
- Call `Close()` to interrupt active socket operations and prevent new ones.
- Treat close as terminal. Construct a new instance to reconnect after explicit close or cancellation-triggered close.
- Do not destroy the object while external threads may still invoke its methods.
- Do not use multiple `TcpTransport` instances as a substitute for a documented connection pool or load-balancing policy.
- Do not share one transport instance between unrelated remote endpoints; endpoint configuration is immutable after construction.

The caller remains responsible for higher-level ordering, peer/topic routing, sequence management, retry policy, and application-level acknowledgement.

## 14. Resource and failure considerations

The principal per-frame memory cost is the receive vector sized to the validated frame length. The maximum frame limit is therefore a security and resource-control boundary, not merely a protocol preference.

The implementation's one-connection model bounds socket count per instance, but it does not impose a process-wide cap on the number of instances or on the number of remote peers. A host that constructs many transports must impose its own connection and memory quotas.

A remote endpoint can close or reset a connection between any two partial reads/writes. The implementation must treat EOF, reset, timeout, and other socket errors as failed transport operations, retire the affected socket, and avoid returning a partial frame as success.

A failure after a partial send is inherently ambiguous from the sender's perspective. Higher-level event IDs, sequences, idempotency keys, durable outbox retention, and receiver acknowledgements are required where retries must not cause duplicate application effects.

## 15. Verification and test obligations

The transport-specific regression suite is:

`Levels/Level_1_Foundation/EventBus/tests/DistributedTcpTransportTests.cpp`

The distributed process/reliability coverage also lives in the EventBus distributed test suite, including `DistributedProcessIntegrationTests.cpp`, `DistributedReliabilityTests.cpp`, and related Node/security tests. The TCP benchmark is `benchmarks/EventBusTcpBenchmarks.cpp`.

A complete transport verification strategy should cover the following.

### 15.1 Configuration and construction

- Reject empty host, zero port, zero frame limit, frame limit above 64 MiB, non-positive I/O timeout, and out-of-range keepalive tuning.
- Verify that construction is lazy and does not connect before the first I/O operation.
- Verify Windows socket-runtime initialization failure behavior where it can be fault-injected.

### 15.2 Connection and framing

- Resolve and connect to IPv4 and IPv6 loopback endpoints where available.
- Transfer a frame using the exact four-byte big-endian length prefix.
- Handle partial reads and partial writes correctly.
- Reject empty outbound frames and frames larger than the configured limit.
- Reject inbound zero-length and oversized prefixes before body allocation.
- Preserve arbitrary binary frame bytes, including zero bytes.
- Verify multiple sequential frames over one connection.

### 15.3 Reconnection and failure

- Reconnect after the peer closes or resets the connection.
- Exercise a disconnect during prefix transfer and during body transfer.
- Confirm that a partial inbound body is never returned as a successful frame.
- Confirm bounded retry behavior and meaningful failure reporting after attempts are exhausted.
- Verify that callers do not infer remote application delivery from a successful local send.

### 15.4 Concurrency and lifecycle

- Verify that concurrent sends never interleave prefixes and bodies.
- Verify that concurrent receives never split one frame across callers.
- Call `Close()` while a sender is blocked and while a receiver is blocked.
- Verify that shutdown wakes active I/O, waits for operation guards, and closes retired sockets safely.
- Stress close/read/write interleavings under ThreadSanitizer where supported.
- Verify repeated `Close()` and post-close rejection.

### 15.5 Cancellation and timing

- Verify pre-cancelled and already-expired sends fail without transmitting.
- Verify a stop request interrupts an in-flight send.
- Verify an expired absolute deadline interrupts an in-flight send.
- Verify that cancellation/deadline close is terminal and later sends are rejected.
- Test slow DNS, multiple address candidates, stalled peers, partial-frame stalls, and socket-option failures separately. Do not treat a socket-level timeout test as proof of a strict whole-operation deadline.

### 15.6 Security boundary

- Verify that transport framing does not bypass Node authentication, topic authorization, protected-frame verification, or replay checks.
- Verify that malformed or unauthenticated frames are never dispatched directly to application code by an ingress adapter.
- Verify that secrets and plaintext payloads are absent from transport diagnostics.

### 15.7 Platform matrix

The implementation contains Windows and POSIX socket paths. The test source and benchmark must be compiled/run only on platforms for which their own socket setup is supported. A passing POSIX loopback test does not establish Windows correctness. CI or manual verification should include Windows and at least one supported POSIX environment, with sanitizer coverage where available.

The EventBus CMake options expose independent controls for unit/integration tests, stress tests, fuzzers, benchmarks, and sanitizer profiles. Build and test the relevant target explicitly; do not run repository workflows as an incidental side effect of documentation work.

## 16. Performance measurement

`benchmarks/EventBusTcpBenchmarks.cpp` measures loopback TCP request/response behavior for representative payload sizes (64 bytes, 1 KiB, and 16 KiB). It reports completed round trips, throughput, latency percentiles, maximum latency, server status, and process metric deltas.

Benchmark results are environment-specific. They must record platform, compiler, build mode, CPU, OS, and test configuration before being used as a regression baseline. A loopback echo benchmark does not represent WAN latency, packet loss, TLS overhead, congestion, multi-peer contention, or durable outbox throughput.

## 17. Design invariants for future changes

Any change to this header or its implementation must preserve these invariants unless the public contract is deliberately revised and all callers/tests/docs are updated:

1. The component remains outbound-only; server responsibilities stay in a separately specified ingress component.
2. The public class remains a `Transport` implementation and preserves C++20 compatibility.
3. A frame is transmitted as one four-byte big-endian length followed by exactly the declared body bytes.
4. Frame bounds are checked before inbound allocation and before outbound transmission.
5. Send frames and receive frames are serialized independently.
6. A native socket is never closed while an admitted operation can still use it.
7. Close prevents new operations, wakes blocked I/O, drains active operations, and is safe to repeat.
8. A partial transfer is never reported as a complete successful frame.
9. Transport success is never represented as remote application acknowledgement or exactly-once delivery.
10. Authentication, authorization, encryption, replay protection, and durable delivery remain higher-layer responsibilities.
11. Cancellation/deadline semantics must remain explicit about whether they terminate the transport instance.
12. Platform-specific socket options must be treated as best-effort unless failures are explicitly surfaced by a revised contract.

## 18. Known implementation limitations to keep visible

The following are important when assessing the current implementation; this documentation must not conceal them:

- DNS resolution is synchronous and has no stop-token/deadline integration.
- Socket timeout options and TCP tuning calls are best-effort in the current implementation; several return values are not promoted to connection errors.
- The ordinary receive API has no per-call cancellation token or absolute deadline.
- The deadline-aware send implementation interrupts work by beginning terminal transport close; it does not provide a reusable per-send cancellation primitive.
- The configured socket I/O timeout is not, by itself, a strict end-to-end deadline across DNS, all address candidates, and all partial I/O calls.
- The retry loop cannot determine whether a remote application processed bytes written before a connection failure.
- There is no server/listener implementation, connection pool, automatic exponential backoff, circuit breaker, TLS stack, or process-wide connection quota in this class.
- The current error string is not a stable structured error taxonomy.
- Best-effort socket option failures are not fully observable through the public API.

These limitations are not permission to weaken the contract. They are explicit engineering follow-ups and constraints that users of the current API must understand.

## 19. Related source of truth

| Concern | Canonical file |
|---|---|
| Abstract send/receive/close contract | `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` |
| TCP public configuration and class declaration | `include/GPlatform/Events/Distributed/TcpTransport.hpp` |
| TCP socket implementation | `src/Distributed/TcpTransport.cpp` |
| Distributed peer, topic, sequence, and receive/send orchestration | `include/GPlatform/Events/Distributed/DistributedEventNode.hpp` |
| Frame header and binary protocol | `include/GPlatform/Events/Distributed/DistributedEventProtocol.hpp`, `src/Distributed/DistributedEventProtocol.cpp` |
| Protected event envelope | `include/GPlatform/Events/Distributed/DistributedEventEnvelope.hpp` |
| Security-provider interface | `include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp` |
| OpenSSL provider | `include/GPlatform/Events/Distributed/OpenSslSecurityProvider.hpp`, `src/Distributed/OpenSslSecurityProvider.cpp` |
| Supported inbound topology | `DISTRIBUTED_TRANSPORT.md` |
| Distributed security and key lifecycle | `SECURITY.md` |
| TCP transport tests | `tests/DistributedTcpTransportTests.cpp` |
| Process-level distributed tests | `tests/DistributedProcessIntegrationTests.cpp` |
| TCP loopback benchmark | `benchmarks/EventBusTcpBenchmarks.cpp` |
| Target and platform link dependencies | `CMakeLists.txt` |

## 20. Summary

`TcpTransport` is the bounded, synchronized, outbound TCP byte-stream adapter for the distributed EventBus. Its job is to establish a client connection and move complete opaque frames reliably at the local transport API boundary, while managing socket lifetime safely under concurrent send, receive, failure, cancellation, and close operations.

It is not the distributed protocol, the security system, a durable delivery mechanism, or an inbound TCP server. Those boundaries are essential to the correctness and security of GPlatform's distributed-event architecture.
