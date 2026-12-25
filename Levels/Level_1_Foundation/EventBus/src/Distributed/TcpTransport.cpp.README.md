# TcpTransport.cpp — Outbound TCP Transport Implementation Contract

## 1. Document purpose

This document defines the engineering contract that `src/Distributed/TcpTransport.cpp` must satisfy as the native socket implementation of the distributed EventBus transport. It is a normative design and maintenance reference: it describes the behavior, invariants, failure semantics, security boundaries, and verification evidence required of this implementation.

The source file is an implementation unit, not an independent public API. Its behavior must remain consistent with the declarations in `include/GPlatform/Events/Distributed/TcpTransport.hpp`, the abstract interface in `DistributedEventTransport.hpp`, the distributed Node/protocol/security contracts, and the module's build and test configuration.

This document intentionally describes the required engineering result rather than treating incidental implementation details as the specification. If the implementation, header, tests, or this document disagree, resolve the contract explicitly and update all affected artifacts in the same change. Do not silently redefine externally observable behavior in a source-only edit.

## 2. Architectural identity and ownership

| Attribute | Contract |
|---|---|
| Owning level | Level 1 — Foundation |
| Owning system | EventBus |
| Implementation | `Levels/Level_1_Foundation/EventBus/src/Distributed/TcpTransport.cpp` |
| Public declaration | `include/GPlatform/Events/Distributed/TcpTransport.hpp` |
| Namespace | `GPlatform::Events::Distributed` |
| Abstraction | `Distributed::Transport` |
| Language | C++20 |
| Build target | `GPlatformLevel1EventBus` |
| Windows socket API | Winsock 2 |
| POSIX socket API | Supported platform socket interfaces |

The implementation owns only the outbound TCP client socket(s) and the private synchronization/lifecycle machinery required to operate them safely. The configured endpoint is immutable for the lifetime of an instance.

It must not become an alternate owner of:

- Event creation, event schema, event identity, or application-level serialization.
- Distributed peer identity, topic policy, authentication proofs, key material, authorization, encryption, or replay policy.
- Durable outbox records, acknowledgements, sequence checkpoints, retry scheduling, or exactly-once claims.
- Application callbacks, event dispatch, worker scheduling, or domain state.
- TCP listener/accept services, server-side sessions, or process-wide network admission policy.

The transport is a byte-stream adapter. It must not know the semantic meaning of bytes in a frame.

## 3. Role in the distributed-event pipeline

The intended outbound path is:

1. The distributed Node validates the destination, topic, event/protocol data, and applicable security policy.
2. The security provider authenticates/protects the protocol frame according to the configured peer and topic.
3. The Node passes the resulting opaque frame to `Transport::Send`.
4. `TcpTransport` establishes or reuses the configured outbound TCP connection.
5. The transport adds its own length prefix and transfers the complete opaque frame.
6. The caller receives a local transport result. Higher layers decide whether that result is sufficient to advance an outbox or await an application-level acknowledgement.

The inbound side of this class is the receive half of that same outbound-established client connection. It is not a listener. A deployment that must accept unsolicited inbound TCP connections requires the separately owned ingress topology documented in `DISTRIBUTED_TRANSPORT.md`.

A successful socket connection proves only that a TCP connection was established. A successful local send proves only that the local socket API accepted the bytes; neither result proves remote authentication, event acceptance, durable storage, handler execution, or application acknowledgement.

## 4. Public contract that the implementation must preserve

The implementation must conform to the current public declaration:

- Construction accepts a `TcpTransportConfig` by value and retains an owned configuration.
- Invalid structural configuration is rejected deterministically with `std::invalid_argument`.
- Construction is lazy with respect to remote connection establishment. It must not perform a network connect merely because the object was constructed.
- Copy construction and copy assignment remain disabled because the socket and lifecycle state have unique ownership.
- `Send(frame, error)` transmits one complete non-empty frame whose size is within the configured maximum.
- The stop-token/deadline overload observes pre-cancellation and an already-expired deadline before starting work, and applies the cancellation/deadline behavior defined by the transport contract.
- `Receive(frame, error)` returns one complete frame or failure. It must never expose a partial frame as a successful result.
- `Close()` is noexcept, terminal, safe to repeat, and coordinates shutdown with admitted operations.
- Destruction performs the same resource cleanup as explicit close.

The boolean result is authoritative for success or failure. The error string is diagnostic context, not a stable machine-readable protocol. Callers must not parse exact error wording to make control-flow decisions.

## 5. Configuration validation and resource limits

`TcpTransportConfig::Valid()` is the first local admission gate. The implementation must rely on a validated, immutable configuration and must not weaken its bounds.

The configuration contract includes:

| Setting | Required meaning |
|---|---|
| `host` | Non-empty DNS name or numeric address supplied by trusted application configuration |
| `port` | Non-zero remote TCP port |
| `maxFrameBytes` | Positive upper bound for one complete transport frame; never above the public 64 MiB ceiling |
| `ioTimeout` | Positive socket I/O timeout |
| `keepAlive` | Whether to request TCP keepalive |
| `noDelay` | Whether to request TCP_NODELAY |
| `keepAliveIdleSeconds` | Bounded idle interval before keepalive probes |
| `keepAliveIntervalSeconds` | Bounded interval between probes |
| `keepAliveProbeCount` | Bounded probe count |

Validation must be deterministic and must not depend on DNS, remote reachability, or the current network state. A syntactically valid endpoint may still be unreachable or untrusted.

All conversions from configuration values to native API types must be range-safe. Do not narrow a duration, byte count, port, or keepalive value before proving that it fits the destination type. Avoid integer overflow in timeout conversion, frame-length conversion, pointer arithmetic, and allocation calculations.

The inbound length must be checked against both the configured limit and the representable size of the destination container before allocation. The frame prefix is untrusted network input and must never be used directly as an unchecked allocation request.

## 6. Connection establishment

### 6.1 Lazy, serialized connection creation

The implementation must create a connection only when an admitted send or receive operation needs one. Concurrent attempts to establish the shared connection must be serialized so that only one successfully published socket becomes the instance's active connection.

If a valid connection already exists, callers reuse it. If no connection exists, the implementation resolves the configured endpoint, attempts supported address candidates, and publishes one connected socket only after connection establishment and required setup have succeeded.

A candidate socket that fails at any stage must be closed exactly once and must never become visible as the active socket.

### 6.2 Address resolution and connection attempts

The resolver must be called with stream/TCP hints and an address-family policy that supports the platform's configured IPv4/IPv6 environment. The implementation must:

- Handle resolver failure without dereferencing an absent result.
- Release resolver-owned address data on every exit path.
- Iterate candidates without leaking failed native sockets.
- Distinguish an immediate connect failure from a non-blocking connection still in progress.
- For an in-progress connection, wait only within the applicable connection timeout/deadline and verify the final socket error using the platform API.
- Never interpret writability alone as proof that connect succeeded.
- Restore the intended socket mode before publishing the connection.
- Re-check terminal-close state before and after publishing a newly connected handle.

A timeout must not be silently extended by iterating an unbounded number of address candidates. Where the public API does not expose a per-call connection deadline, the configured timeout must still bound each documented blocking network phase as closely as the platform permits, and the limitation must be explicit in the public contract.

### 6.3 Socket configuration

Apply the configured send/receive timeout, keepalive, and no-delay options using the correct native option types and platform-specific API signatures.

Socket options that are part of the required safety contract must have their return values checked. Optional performance tuning may be best-effort only when that behavior is explicitly documented. A failure to apply an option must never be described as though the option was successfully enabled.

Keepalive is a liveness aid, not an application heartbeat and not a delivery guarantee. TCP_NODELAY is a latency/packetization choice, not a correctness or security feature.

On Windows, Winsock initialization must be performed safely and consistently with process lifetime requirements. Startup failure must prevent use of native sockets. Cleanup must not call `WSACleanup` while another instance or operation may still depend on the process-wide Winsock runtime.

## 7. Wire framing

TCP provides an ordered byte stream, not message boundaries. The transport must therefore preserve the module's explicit framing format:

| Segment | Size | Encoding |
|---|---:|---|
| Body length | 4 bytes | Unsigned 32-bit big-endian |
| Body | Exactly the declared length | Opaque caller-supplied bytes |

The four-byte prefix counts only the body. It does not include itself.

For every outbound frame:

1. Reject an empty frame.
2. Reject a frame larger than `maxFrameBytes`.
3. Reject a size that cannot be represented by the 32-bit wire length.
4. Encode the length in network byte order.
5. Transfer the complete prefix and body in order.
6. Do not allow bytes from concurrent sends to interleave.

For every inbound frame:

1. Read exactly four prefix bytes, allowing for short reads.
2. Decode the prefix as an unsigned big-endian value.
3. Reject zero and oversized lengths before allocating the body.
4. Allocate only after all bounds checks pass.
5. Read exactly the declared body length, allowing for short reads.
6. Publish the completed frame to the caller only after the full body has arrived.

A peer may split a prefix or body across arbitrary TCP packets. The implementation must not assume that one `send` or `recv` call transfers the requested number of bytes.

The transport must preserve every body byte exactly, including embedded zero bytes. It must not add text encoding, terminators, compression, protocol headers, checksums, or event-level transformations.

## 8. Complete-transfer primitives

The internal send/receive helpers must implement complete-transfer loops with explicit progress tracking.

For each native call:

- Positive byte counts advance the offset by exactly the number of bytes transferred.
- Interrupted system calls are handled according to platform semantics without losing progress.
- Would-block/in-progress states are waited on only within the configured timeout/deadline policy.
- Peer orderly shutdown, reset, fatal socket errors, and timeout become failures.
- A zero-byte result must not cause an infinite loop.
- The implementation must not retry forever on a permanent error.
- Error reporting must preserve the operation context and native error code captured at the point of failure.

On POSIX systems, sending must not terminate the process through SIGPIPE. Use a supported no-SIGPIPE mechanism or a carefully selected socket configuration appropriate to the target platform. On Windows, use Winsock-compatible buffer types and bound each call's length to the native integer width.

A helper must not silently convert a partial transfer into success. The caller may report success only after the complete prefix and complete body have been transferred.

## 9. Send serialization and partial-send ambiguity

One transport instance has one configured remote endpoint and one active connection. Complete outbound frames must be serialized with a dedicated send-side synchronization mechanism.

The serialization boundary includes both the length prefix and the entire body. Locking only the prefix or only an individual native `send` call is insufficient because two callers could otherwise interleave frame bytes.

A failed send may occur after some or all bytes have reached the remote TCP stack. The sender cannot infer whether the remote application processed the frame. The transport must report failure and retire a damaged connection, but it must not claim that retrying the same frame is exactly-once safe.

The distributed Node, event identity/sequence, receiver replay protection, outbox, and acknowledgement path are responsible for resolving delivery ambiguity. A transport retry must not invent a new event identity or mutate the event payload.

## 10. Receive serialization and publication

One receive-side synchronization mechanism must protect the complete prefix-plus-body read sequence. Two concurrent receivers must never divide one frame between their output vectors.

The caller's output vector must have a defined failure state. On failure, clear or leave it unchanged according to one documented policy; never leave a partially received body looking like a valid completed frame. The policy must be consistent across all failure paths and covered by tests.

Inbound length validation must happen before body allocation. If a body read fails after allocation, release its storage and ensure that the failed connection cannot be reused as though its stream position were still synchronized.

## 11. Socket ownership and lifecycle state machine

Socket handles are operating-system resources, not ordinary integer values. Their ownership and lifetime must be explicit.

The implementation must maintain a lifecycle model equivalent to:

- **Open / Disconnected:** the instance accepts operations but has no active socket.
- **Open / Connected:** one socket is published and may be used by admitted operations.
- **Closing:** new operations are rejected; the active socket is shut down to wake blocked I/O; active operations are allowed to leave their guarded regions.
- **Closed:** all owned native sockets are closed and no new operation can begin.

Close is terminal. Reconnection after terminal close requires a new `TcpTransport` instance.

### 11.1 Operation admission

Every public blocking operation must enter through a guard that atomically coordinates with close. The guard must ensure:

- No operation is admitted after terminal close begins.
- Every admitted operation contributes exactly one active-operation reference.
- Every successful admission is paired with exactly one release on all normal and exceptional exits.
- The active-operation count cannot underflow or overflow silently.
- The transition to zero wakes close waiters.

Use RAII for operation accounting. Manual decrement paths are fragile and are not acceptable for a resource-lifetime invariant.

### 11.2 Socket retirement

A failed or replaced socket must be removed from the published active slot using an identity-checked operation. A stale operation must not retire a newer connection that has already replaced the socket it used.

Shutdown and close have distinct roles:

- **Shutdown** interrupts or wakes blocked I/O while preserving the native handle until no admitted operation can still use it.
- **Close** releases the native handle and must occur only after the implementation has established that no operation can still use that handle.

Retired handles must have one clear owner and one close path. No handle may be leaked, closed twice, or reused while a thread still holds its old numeric value.

### 11.3 Close and destruction

`Close()` must:

1. Publish terminal-close state before admitting any new work.
2. Atomically detach the active socket.
3. Shutdown the detached socket and all relevant retired sockets to interrupt blocked I/O.
4. Wait for admitted operations to leave their guards.
5. Close each retired native handle exactly once.
6. Leave the instance in a stable terminal state.
7. Remain safe when called repeatedly or concurrently by multiple callers.

The destructor must call the same lifecycle path. External callers must nevertheless ensure that no thread invokes a member function after object lifetime ends; internal guards cannot legalize use-after-destruction.

Do not hold a mutex while waiting for an operation that requires that same mutex to finish. Lock ordering must be documented and consistent across connect, send, receive, retirement, and close paths.

## 12. Concurrency contract

The implementation must make these guarantees explicit:

- Multiple sends on one instance are serialized as whole frames.
- Multiple receives on one instance are serialized as whole frames.
- A send and a receive may progress concurrently when the platform and shared socket permit it.
- Connection publication is serialized.
- Close prevents new work and wakes operations blocked on the socket.
- A stale operation cannot close a replacement socket.
- No native handle is destroyed while an admitted operation may still use it.
- No callback into application code is invoked while an internal transport mutex is held.

The implementation must not rely on sleeps, timing luck, or unsynchronized reads of lifecycle state. Atomics are appropriate for simple publication/terminal flags; compound state and counters require the mutex or another rigorously proven synchronization scheme that owns them.

## 13. Cancellation and deadlines

The deadline-aware `Send` overload accepts a `std::stop_token` and an absolute `std::chrono::steady_clock::time_point`. It must check cancellation and deadline expiry before doing network work and must not treat a relative timeout restarted at each phase as equivalent to an absolute deadline.

A deadline is measured with `steady_clock`, not wall-clock time. Wall-clock adjustments must not extend or shorten an in-flight operation's deadline.

Cancellation must wake the blocking operation promptly and must produce a failure result. The implementation and public contract must state whether cancellation is terminal for the shared transport instance. With a shared socket, shutting it down to interrupt one send can also interrupt a concurrent receive; this cross-operation consequence must not be hidden.

The current `Receive` signature has no per-call stop token or absolute deadline. Its bounded blocking behavior therefore comes from the configured socket timeout and explicit `Close()` interruption. Do not imply that receive has independent caller-driven cancellation unless the public interface is deliberately extended.

DNS resolution may block outside ordinary socket I/O. If a future contract requires a strict end-to-end deadline that includes name resolution and all candidate addresses, the resolver strategy and API must be changed deliberately; a socket timeout alone cannot prove that property.

## 14. Reconnect and retry semantics

A connection failure may justify retiring the affected socket and making a bounded new connection attempt. Retry behavior must be finite, deterministic, and documented.

The implementation must:

- Never retry an invalid frame.
- Never retry after terminal close.
- Avoid unbounded retry loops and retry storms.
- Ensure that a retry uses a newly established valid socket.
- Never reuse a socket whose stream framing may be desynchronized.
- Preserve the original failure context when all attempts fail.
- Avoid claiming that a successful retry means the remote application processed exactly one copy.

If a failure occurs after a partial write, remote receipt is ambiguous. Higher-level idempotency and replay controls must handle duplicate possibilities. Backoff, circuit breaking, endpoint failover, and fleet-wide retry coordination belong to a higher-level connection manager unless their ownership is explicitly reassigned.

## 15. Security and trust boundaries

The TCP transport is not an authentication or encryption provider. It must preserve the following separation:

- Host and port are routing configuration, not authenticated peer identity.
- A successful TCP handshake does not authenticate a GPlatform node.
- A valid length prefix does not validate an event or protocol frame.
- TCP checksums, keepalive, and TCP_NODELAY are not cryptographic protections.
- The transport must not parse or log authentication proofs, key material, plaintext payloads, or protected-frame secrets.
- Authentication, topic authorization, authenticated encryption, key rotation, revocation, and replay checks remain the responsibility of the distributed security provider and Node.
- Application dispatch must occur only after the higher-level receive/security/protocol pipeline has accepted the frame.

The frame body may already be cryptographically protected before it reaches this class. The transport must treat it as opaque bytes and preserve it without transformation.

TCP does not conceal destination addresses, connection timing, traffic volume, or frame lengths. Deployments requiring network-level identity and confidentiality of transport metadata must use TLS 1.3 with mutual TLS at the network boundary, in addition to the EventBus frame-security provider where required. The inbound listener/ingress service owns its own authentication and session-admission responsibilities.

## 16. Error model and diagnostics

Expected failures include:

- Invalid configuration at construction.
- DNS/name-resolution failure.
- No usable address candidate.
- Socket creation, non-blocking setup, connect, or socket-option failure.
- Connection timeout or I/O timeout.
- Peer orderly shutdown, reset, or unreachable endpoint.
- Partial prefix or body transfer.
- Empty outbound frame or oversized outbound frame.
- Zero-length or oversized inbound frame.
- Explicit close or cancellation.
- Resource exhaustion, including allocation failure.

Errors must be returned through the established API without terminating the process. If allocation can throw under the API's exception contract, document that behavior and ensure socket/lifecycle RAII still runs correctly.

Diagnostic messages should identify the operation and native error category/code where available. They must not expose secrets or payload bytes. Exact strings are not stable identifiers; if callers need machine-readable categories, introduce a deliberate typed error contract rather than asking consumers to parse text.

Never log raw event bodies, proofs, cryptographic keys, authentication tags, or sensitive endpoint credentials. Diagnostics may include safe operational context such as operation kind, configured peer alias supplied by the caller, frame size, elapsed duration, and a correlation identifier, subject to the host's privacy policy.

## 17. Resource management and denial-of-service resistance

The implementation must bound resource use at the instance boundary:

- One active client connection per instance.
- One configured maximum frame size.
- No allocation from an unvalidated inbound length.
- No unbounded retry or wait loop.
- No unbounded accumulation of retired socket handles.
- No per-frame background thread that can outlive the operation or transport.
- No detached worker that can access the object after destruction.
- No unbounded diagnostic buffering.

The host/application remains responsible for process-wide limits on the number of transport instances, aggregate memory, outbound peer count, and total connection attempts. This class must not pretend that a per-instance frame limit is a process-wide quota.

## 18. Platform portability

All platform-specific behavior must be isolated behind small, auditable native-socket helpers.

### Windows

- Use Winsock types and error retrieval consistently.
- Use `INVALID_SOCKET` and `SOCKET_ERROR` semantics rather than assuming a socket is a POSIX integer.
- Pass the correct pointer and length types to `setsockopt`, `getsockopt`, `send`, and `recv`.
- Bound buffer lengths to the native API's integer parameter range.
- Use the appropriate shutdown direction constants.
- Keep Winsock runtime initialization valid for every live transport instance.

### POSIX

- Use file-descriptor semantics and the correct `socklen_t`/native argument types.
- Handle `errno` immediately after a failed call.
- Avoid SIGPIPE termination on send.
- Handle interrupted and would-block operations correctly.
- Use `shutdown` to interrupt I/O before the final `close` when other admitted operations may still reference the descriptor.

Do not assume that a behavior tested on one operating system automatically proves the other branch. Platform-specific code must compile with the platform's warnings enabled and be exercised by native tests.

## 19. Build and dependency integration

`TcpTransport.cpp` belongs to the existing EventBus library target and must be compiled through the module's CMake source list. It must not introduce a second independently linked EventBus implementation or require consumers to compile this file directly.

The implementation must:

- Use the module's C++20 compile feature.
- Keep platform socket dependencies attached to the EventBus target through the existing target-level CMake configuration.
- Avoid leaking private native socket headers into public headers.
- Avoid adding a dependency on higher GPlatform levels.
- Preserve exported target aliases and install behavior.
- Keep platform-specific link dependencies conditional and correctly scoped.
- Remain compatible with the repository's supported compiler warning and sanitizer profiles.

A documentation-only change must not trigger or enable CI workflows. Build and test commands, when intentionally run by the repository owner, should target the relevant EventBus configuration and must not be confused with GitHub Actions execution.

## 20. Required verification strategy

The transport must be validated at several layers. A test that merely observes a successful local send is insufficient.

### 20.1 Configuration and initialization

- Empty host and zero port are rejected.
- Zero, excessive, or non-representable frame limits are rejected.
- Non-positive timeout and invalid keepalive settings are rejected.
- Construction does not connect eagerly.
- Windows runtime initialization failure is handled without using invalid socket state.
- Every candidate socket is closed when setup fails.

### 20.2 Wire format and frame boundaries

- Verify the exact four-byte big-endian prefix.
- Verify that the prefix excludes its own four bytes.
- Verify binary payload preservation, including zero bytes.
- Verify short reads and short writes across prefix and body boundaries.
- Verify multiple frames on one connection.
- Verify zero-length and oversized inbound prefixes are rejected before allocation.
- Verify empty and oversized outbound frames are rejected before network writes.
- Verify a truncated frame is never returned as success.

### 20.3 Connection behavior

- Exercise IPv4 loopback and IPv6 loopback where supported.
- Exercise DNS names and numeric addresses.
- Exercise refusal, timeout, reset, orderly peer close, and unreachable endpoints.
- Exercise multiple resolver candidates and candidate cleanup.
- Exercise reconnect after a dropped connection.
- Verify that a failed candidate cannot overwrite a newer published socket.
- Verify that resolver and socket errors remain diagnosable.

### 20.4 Concurrency and lifecycle

- Concurrent sends preserve whole-frame boundaries.
- Concurrent receives return complete independent frames.
- Concurrent send and receive do not corrupt framing.
- Close while send is blocked wakes the sender.
- Close while receive is blocked wakes the receiver.
- Close races with connect/publication safely.
- Repeated and concurrent close calls do not double-close handles.
- Retired handles are eventually closed after the final operation exits.
- Post-close operations fail deterministically.
- Destruction is tested only after external callers have stopped invoking the object.

### 20.5 Cancellation and deadlines

- A pre-requested stop token prevents transmission.
- An already-expired deadline prevents transmission.
- A stop request interrupts an in-flight send within a bounded test tolerance.
- An expired deadline interrupts an in-flight send within a bounded test tolerance.
- The shared-transport effect of cancellation is tested and documented.
- Slow resolution and multiple address candidates are tested separately from socket I/O timeout.
- Socket timeout tests do not claim to prove a strict whole-operation deadline.

### 20.6 Failure injection and robustness

- Disconnect during the length prefix.
- Disconnect during the frame body.
- Peer sends a valid prefix then stalls.
- Peer sends a zero or oversized length.
- Peer accepts but does not read.
- Socket setup and option calls fail.
- Allocation failure does not leak the socket or corrupt lifecycle counters.
- Close/read/write interleavings are repeated under stress.
- AddressSanitizer, UndefinedBehaviorSanitizer, and ThreadSanitizer are used where supported and meaningful.

### 20.7 Platform matrix

The test source must be built only on platforms supported by its native test harness. POSIX-only loopback test code does not validate the Windows implementation. A production verification record should identify the OS, compiler, build configuration, test target, sanitizer profile, and result for each platform.

The relevant module test is `tests/DistributedTcpTransportTests.cpp`. It should be supplemented by distributed Node/security tests and process-level integration tests; those higher-level tests prove the boundaries between transport, protocol, and security rather than replacing transport-specific tests.

## 21. Performance and operational measurement

Performance must be measured with the dedicated TCP benchmark and representative payload distributions. Record at least:

- Operating system and version.
- CPU and network environment.
- Compiler and version.
- Debug/Release and optimization settings.
- Payload sizes and frame limits.
- Number of concurrent senders/receivers.
- Throughput and latency percentiles.
- Connection establishment cost separately from steady-state transfer.
- Failure/reconnect behavior under controlled network faults.

Loopback measurements are useful for regression detection but are not representative of WAN latency, packet loss, congestion, TLS overhead, or multi-peer deployment. Never turn one benchmark run into a universal performance guarantee.

## 22. Change-control rules

Any change to this source file must be reviewed against the following invariants:

1. The class remains an outbound TCP client unless a separately reviewed public architecture change says otherwise.
2. The wire framing remains four-byte big-endian length plus exactly the declared opaque body.
3. Frame bounds are enforced before allocation and before transmission.
4. Whole frames remain serialized independently on send and receive paths.
5. A partial transfer is never reported as a complete frame.
6. Socket ownership remains unique and native handles are closed exactly once.
7. Close remains terminal, repeatable, and able to wake admitted I/O.
8. New operations cannot enter after close begins.
9. A stale operation cannot retire a replacement socket.
10. Cancellation/deadline semantics remain explicit and tested.
11. TCP success is never conflated with authenticated event delivery or durable acknowledgement.
12. Security, protocol, persistence, and application dispatch remain higher-layer responsibilities.
13. Windows and POSIX branches remain independently buildable and testable.
14. No secret or payload data is added to logs or error strings.
15. Build integration remains within the owning EventBus target and Level 1 dependency direction.

A change that modifies a public guarantee must update the header, this implementation contract, relevant module documentation, tests, and any affected consumers in one coherent change.

## 23. Related source of truth

| Concern | Canonical artifact |
|---|---|
| TCP implementation | `src/Distributed/TcpTransport.cpp` |
| TCP configuration, API, and lifecycle declaration | `include/GPlatform/Events/Distributed/TcpTransport.hpp` |
| Abstract transport contract | `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` |
| Distributed Node send/receive orchestration | `include/GPlatform/Events/Distributed/DistributedEventNode.hpp` |
| Distributed frame format | `include/GPlatform/Events/Distributed/DistributedEventProtocol.hpp`, `src/Distributed/DistributedEventProtocol.cpp` |
| Security-provider interface | `include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp` |
| OpenSSL security implementation | `include/GPlatform/Events/Distributed/OpenSslSecurityProvider.hpp`, `src/Distributed/OpenSslSecurityProvider.cpp` |
| Inbound deployment topology | `DISTRIBUTED_TRANSPORT.md` |
| Key provisioning and frame security | `SECURITY.md` |
| TCP transport regression tests | `tests/DistributedTcpTransportTests.cpp` |
| Distributed process integration | `tests/DistributedProcessIntegrationTests.cpp` |
| TCP performance benchmark | `benchmarks/EventBusTcpBenchmarks.cpp` |
| EventBus build integration | `CMakeLists.txt` |
| Foundation ownership and engineering rules | `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` |

## 24. Definition of done

The implementation is ready for production use only when all of the following are demonstrated, not merely documented:

- The public API and implementation agree on configuration, framing, error, timeout, cancellation, and close semantics.
- Connection establishment is lazy, bounded, and safe under concurrent callers.
- Every frame is transferred intact or reported as failed.
- Malformed and oversized inbound frames are rejected before body allocation.
- Socket ownership is race-safe across send, receive, reconnect, cancellation, close, and destruction.
- No admitted operation can use a native handle after it has been closed.
- Platform-specific code builds and passes native tests on every supported platform.
- Failure injection and sanitizer runs provide evidence for lifecycle and concurrency claims.
- Higher-level authentication, authorization, encryption, replay protection, and durable delivery remain enforced by their owning components.
- Diagnostics are useful without exposing secrets or event payloads.
- Performance claims are tied to reproducible benchmark conditions.
- The module remains buildable, installable, and consumable through its exported CMake target.

**Core principle:** `TcpTransport.cpp` must be a small, rigorously bounded owner of outbound TCP byte movement and socket lifetime. It must not absorb distributed-event semantics, security policy, durable delivery, or server responsibilities. Its quality is measured by exact framing, explicit failure behavior, race-safe resource ownership, bounded resource use, and verifiable behavior across supported operating systems.
