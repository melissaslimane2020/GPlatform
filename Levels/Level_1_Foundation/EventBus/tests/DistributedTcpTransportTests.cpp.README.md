# DistributedTcpTransportTests.cpp — TCP Transport Verification Specification

## 1. Purpose and normative status

This document defines the target-state verification contract for:

`Levels/Level_1_Foundation/EventBus/tests/DistributedTcpTransportTests.cpp`.

It specifies what this test suite must prove about the outbound TCP transport, its framing behavior, socket lifecycle, cancellation, deadlines, concurrency, resource ownership, and failure recovery. It is a normative test-design document, not a report of the current test file and not a list of current implementation shortcomings.

The test suite must verify externally observable guarantees. It must not encode private implementation details as public requirements unless those details are necessary to establish a safety invariant. Tests must remain useful when internal synchronization, helper functions, or socket-management strategies are refactored.

The words **MUST**, **MUST NOT**, **SHOULD**, and **MAY** are used as normative requirements:

- **MUST / MUST NOT**: mandatory for correctness, safety, or acceptance.
- **SHOULD / SHOULD NOT**: expected unless a documented technical reason justifies an alternative.
- **MAY**: optional behavior that must not weaken mandatory guarantees.

The document describes the required end state. A test that currently exists is not automatically sufficient evidence for every requirement listed here.

## 2. Ownership, location, and architectural identity

| Attribute | Contract |
|---|---|
| Owning level | Level 1 — Foundation |
| Owning system | EventBus |
| Test source | `tests/DistributedTcpTransportTests.cpp` |
| Test specification | `tests/DistributedTcpTransportTests.cpp.README.md` |
| Production declaration | `include/GPlatform/Events/Distributed/TcpTransport.hpp` |
| Production implementation | `src/Distributed/TcpTransport.cpp` |
| Transport abstraction | `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` |
| Namespace under test | `GPlatform::Events::Distributed` |
| Language standard | C++20 |
| Production target | `GPlatformLevel1EventBus` |
| Test executable | `DistributedTcpTransportTests` |
| CTest name | `GPlatform.Events.DistributedTcpTransportTests` |

The test owns its fixtures, loopback endpoints, synchronization primitives, temporary data, and assertions. It does not own production networking behavior or duplicate the production transport implementation.

The production transport owns its outbound socket and private lifecycle coordination. The distributed Node owns event/protocol semantics. The security provider owns peer authentication, authorization, and cryptographic frame protection. The durable Outbox and peer-state components own delivery recovery and replay/deduplication state.

## 3. Architectural boundary and responsibilities

### 3.1 What the transport is

`TcpTransport` is an outbound TCP client transport. It resolves and connects to the configured remote host and port, then transfers opaque frames over the established connection.

It MUST NOT be tested or documented as a listening server. It does not own:

- Local bind/listen/accept behavior.
- Inbound connection admission or server-side session management.
- Distributed peer identity or topic authorization.
- Authentication proofs, key provisioning, encryption, or decryption.
- Event serialization, event IDs, event sequencing, or business semantics.
- Durable acknowledgements, Outbox deletion, retries, or exactly-once processing.
- Application callbacks or EventBus dispatch.

An inbound deployment requires the separately owned ingress topology defined in `../DISTRIBUTED_TRANSPORT.md`. Tests in this file MUST NOT imply that a client transport instance accepts unsolicited inbound connections.

### 3.2 What this test owns

This test MUST establish that the transport:

1. Validates local configuration and frame boundaries.
2. Connects lazily to the configured endpoint.
3. Encodes and decodes the transport length prefix correctly.
4. Handles TCP stream fragmentation and coalescing.
5. Transfers complete frames without byte interleaving.
6. Rejects invalid, empty, truncated, or oversized frames safely.
7. Handles disconnects and failed connections without leaking native resources.
8. Implements the documented timeout, cancellation, and absolute-deadline contract.
9. Coordinates `Send`, `Receive`, and `Close` without deadlock or use-after-close.
10. Preserves socket ownership across concurrent operations and connection retirement.
11. Behaves consistently on every platform for which the target is enabled.
12. Reports failures without exposing secrets or treating a partial transfer as success.

The suite MUST NOT claim that successful TCP transfer proves remote event processing or durable delivery. Those properties belong to distributed protocol, acknowledgement, Outbox, and process-integration tests.

## 4. Public contract and testable guarantees

The suite must remain aligned with the public declarations in `TcpTransport.hpp` and `DistributedEventTransport.hpp`.

### 4.1 Configuration

The configuration contract includes:

| Field | Required behavior |
|---|---|
| `host` | Must not be empty. |
| `port` | Must be non-zero. |
| `maxFrameBytes` | Must be positive and within the public maximum of 64 MiB. |
| `ioTimeout` | Must be positive. |
| `keepAlive` | Controls whether TCP keepalive is requested. |
| `noDelay` | Controls whether TCP_NODELAY is requested. |
| `keepAliveIdleSeconds` | Must remain within the declared valid range. |
| `keepAliveIntervalSeconds` | Must remain within the declared valid range. |
| `keepAliveProbeCount` | Must remain within the declared valid range. |

Construction MUST reject structurally invalid configurations deterministically with the documented exception type. Validation MUST NOT depend on DNS availability, remote reachability, or a live network.

Construction SHOULD be lazy: creating a valid transport object must not itself establish a remote connection. A test MUST distinguish constructor success from connection success.

Configuration boundary tests MUST cover zero, minimum, maximum, and just-outside-maximum values where applicable. Integer narrowing and duration conversion MUST be checked for overflow and truncation.

### 4.2 Frame contract

TCP is an ordered byte stream and does not preserve application message boundaries. The transport frame format is:

| Segment | Width | Encoding |
|---|---:|---|
| Payload length | 4 bytes | Unsigned 32-bit big-endian |
| Payload | Exactly the declared length | Opaque bytes |

The length prefix describes the payload only and excludes the four-byte prefix itself.

For outbound frames, the transport MUST:

- Reject empty frames.
- Reject frames larger than the configured maximum.
- Reject lengths that cannot be represented by the wire format.
- Encode the prefix in big-endian order.
- Transfer the entire prefix and payload in order.
- Prevent concurrent sends from interleaving bytes.
- Preserve all payload bytes, including zero bytes and arbitrary binary values.

For inbound frames, the transport MUST:

- Read exactly four prefix bytes, even when delivered in smaller chunks.
- Decode the prefix as unsigned big-endian.
- Reject zero and oversized lengths before allocating the payload.
- Read exactly the declared payload length.
- Publish a frame only after its entire payload has arrived.
- Never return a partial payload as a successful frame.

The test suite MUST validate the wire bytes independently. It MUST NOT use the production encoder to generate every expected value, because doing so could reproduce the same defect in both the implementation and the test oracle.

### 4.3 Boolean and error semantics

The boolean result is authoritative:

- `true` means the complete operation defined by the method succeeded.
- `false` means it did not.

The error string is diagnostic context, not a stable machine-readable protocol. Tests SHOULD assert that a useful error is supplied for meaningful failure cases, but MUST NOT couple themselves to exact wording unless wording is explicitly promoted to a public contract.

No failed operation may be reported as successful merely because some bytes were transferred.

## 5. Connection establishment and reuse

### 5.1 Lazy connection and endpoint selection

Tests MUST prove that the transport connects to the configured endpoint and does not accidentally connect to a different listener.

The suite SHOULD cover:

- IPv4 loopback.
- IPv6 loopback when available and supported by the test environment.
- Hostname resolution where deterministic local infrastructure is available.
- A refused connection.
- An unresolvable host.
- A listener that becomes available only after transport construction.
- Repeated operations over a reusable connection.
- Recovery after a connection has been retired, where the public contract permits reconnection.

Tests MUST use ephemeral ports selected by the operating system. They MUST NOT assume a fixed port is free.

A connection attempt MUST be considered successful only after the native connection result has been validated. Socket writability alone is not proof that a non-blocking connection succeeded.

### 5.2 Connection reuse and retirement

When the connection is healthy, sequential sends and receives SHOULD reuse the established connection according to the documented transport contract.

When a connection becomes unusable, the transport MUST retire the failed socket safely. A stale operation MUST NOT retire a newer socket that has already replaced the one it used.

A reconnect test MUST distinguish:

1. A failure before any bytes are sent.
2. A failure after part of the frame prefix.
3. A failure after the complete prefix but before the complete body.
4. A failure after some body bytes.
5. A peer close after a complete frame.

The transport MUST NOT claim that an ambiguous partial send is safe to replay at the application level. Event identity, sequence, deduplication, and acknowledgement remain higher-layer responsibilities.

## 6. Exact-transfer and stream-boundary verification

The suite MUST deliberately control how bytes are delivered rather than relying on the operating system to fragment packets in a particular way.

### 6.1 Fragmented prefix

The peer MUST be able to send the four-byte prefix as four individual writes, as two writes, and as other partial combinations. The receiver MUST reconstruct the same length in every case.

### 6.2 Fragmented payload

The peer MUST be able to send the payload in arbitrary chunks, including one-byte chunks. The receiver MUST return exactly one complete payload with no missing, duplicated, or reordered bytes.

### 6.3 Coalesced frames

Where the framing contract allows multiple frames on one connection, the peer SHOULD send multiple complete frames in a single write or in tightly coalesced writes. The receiver MUST return the frames independently and preserve their boundaries.

### 6.4 Binary transparency

Payload fixtures MUST include:

- Leading and trailing zero bytes.
- Embedded zero bytes.
- All-byte values such as `0x00` and `0xFF`.
- Non-text byte sequences.
- Small payloads and payloads near configured boundaries.

The test MUST compare the complete byte sequence, not only selected positions or total size.

### 6.5 Short native transfers

The production implementation MUST correctly loop when native `send` or `recv` transfers fewer bytes than requested. Tests SHOULD use constrained socket buffers and controlled peer behavior to make partial transfers likely, but deterministic fragmentation tests MUST remain the primary correctness proof.

## 7. Input validation and hostile-peer behavior

The peer is not trusted. The test suite MUST exercise malformed network input before any large allocation occurs.

Required inbound cases include:

| Input | Required result |
|---|---|
| Zero length | Reject; do not publish an empty frame. |
| Length above configured maximum | Reject before payload allocation. |
| Length above 64 MiB public ceiling | Reject. |
| Prefix truncated before four bytes | Fail without publishing a frame. |
| Body truncated after a valid prefix | Fail without publishing a partial frame. |
| Peer closes before any prefix byte | Fail cleanly. |
| Peer closes during prefix | Fail cleanly. |
| Peer closes during body | Fail cleanly and retire the unusable connection. |
| Arbitrary binary payload within bounds | Preserve exactly. |
| Multiple malformed frames | Fail safely without unbounded retries or allocations. |

The test harness SHOULD use an allocation-observation mechanism or a narrowly scoped test seam where necessary to prove that oversized input is rejected before body allocation. It MUST NOT introduce production-only branches merely to make this test observable.

Malformed input MUST NOT cause:

- Unbounded allocation.
- Integer overflow.
- Buffer overrun or out-of-bounds access.
- Infinite loops on zero-byte reads or writes.
- Unbounded retry loops.
- Publication of partial data.
- Use of a stream whose framing position is no longer trustworthy.

After a framing or I/O failure that makes stream position ambiguous, the affected connection MUST NOT be reused as though it were synchronized.

## 8. Send and receive concurrency

A transport instance may be used by multiple callers. The suite MUST verify the synchronization contract, not merely that concurrent calls do not crash.

### 8.1 Concurrent sends

The entire prefix-plus-payload transfer for one frame MUST be serialized against other sends on the same transport instance.

A concurrent-send test SHOULD:

1. Start multiple producer threads.
2. Give each producer a distinct, recognizable binary frame.
3. Synchronize their start using a barrier or latch.
4. Receive frames on the peer.
5. Verify that every frame appears exactly once at the transport layer, in some valid serialization order.
6. Verify that no frame contains bytes from another producer.

The test MUST NOT require a particular thread scheduling order unless the API explicitly promises one.

### 8.2 Concurrent receives

Concurrent receive operations MUST NOT divide a single frame between multiple caller output vectors.

The peer SHOULD send a known sequence of uniquely identifiable frames. Multiple receiver threads may race to call `Receive`, but each successful result must be one complete frame and every received frame must be accounted for exactly once.

### 8.3 Full-duplex operation

A send and a receive SHOULD be able to progress concurrently on the same connection if the public contract and platform socket semantics permit it.

The suite MUST verify that send-side serialization does not accidentally serialize or deadlock the receive side, and vice versa.

### 8.4 Connection publication races

Concurrent first-use operations MUST NOT publish multiple active sockets or leak losing candidate sockets.

A deterministic test SHOULD synchronize several callers before their first operation and use a controlled listener to observe the resulting connections. The expected connection count MUST follow the documented single-connection reuse policy.

## 9. Close, shutdown, and native-handle lifetime

This is a critical safety area. The suite MUST prove the observable lifecycle contract under adversarial timing.

### 9.1 Terminal close

`Close()` MUST be terminal and idempotent:

- The first call prevents new operations from being admitted.
- Later calls remain safe.
- Operations attempted after close fail promptly.
- No implicit reconnect occurs after terminal close.
- Destruction releases all owned native resources.

The test MUST exercise close before the first connection, after connection establishment, during send, during receive, and after a previous close.

### 9.2 Wake blocked I/O

If a peer accepts a connection but stops reading or sending, an in-flight operation may block. Calling `Close()` MUST shutdown the socket in a way that wakes blocked operations within a bounded interval.

Tests MUST use synchronization events to prove that the peer has reached the intended blocked state before invoking close. Fixed sleeps alone are not a reliable synchronization strategy.

### 9.3 Shutdown versus close

The implementation must preserve the native handle until no admitted operation can still use it.

- Shutdown is used to interrupt or wake blocked I/O.
- Native close releases the handle only when no active operation can still access it.

Tests SHOULD use repeated close/read/write races and sanitizer-enabled runs to detect premature close, double close, stale-handle reuse, and use-after-close.

### 9.4 Concurrent close callers

Two or more callers may invoke `Close()` concurrently. All calls MUST complete safely. Each native socket MUST be closed exactly once, and no caller may wait forever for a lock held by an operation that itself requires that lock to finish.

### 9.5 Object lifetime boundary

Internal operation guards do not make it valid for external code to call a member function after the C++ object has been destroyed. Tests MUST join or otherwise synchronize all users before object destruction. They MUST NOT encode undefined behavior as an expected supported use case.

## 10. Cancellation and absolute deadlines

The deadline-aware overload is:

`Send(frame, error, stopToken, deadline)`.

It accepts a stop token and an absolute `std::chrono::steady_clock::time_point`.

### 10.1 Pre-cancelled operation

If the token is already stopped before the call, the method MUST fail without starting network work.

### 10.2 Expired deadline

If the deadline has already expired, the method MUST fail promptly without starting network work.

### 10.3 Cancellation during blocked send

A controlled peer MUST accept a connection and stop reading. The test then requests cancellation while a sufficiently large send is in progress.

The operation MUST return failure promptly within a documented scheduling tolerance. The test MUST prove that cancellation was requested after the send reached the intended blocked state.

### 10.4 Deadline during blocked send

The same controlled peer scenario MUST verify that an absolute deadline bounds the operation. The deadline MUST NOT restart for each partial write or network phase.

Elapsed time MUST be measured with `steady_clock`. Tests MUST allow a reasonable platform scheduling tolerance and MUST avoid unrealistically tight wall-clock assertions.

### 10.5 Cancellation and shared-connection effects

If cancellation is implemented by shutting down the shared socket, a concurrent receive may also fail. That consequence MUST be explicitly documented and tested rather than hidden.

The test suite MUST establish the actual public contract for whether cancellation is terminal for the transport instance. It MUST NOT assume that a cancelled send can always be followed by successful operations on the same socket.

### 10.6 Legacy transport overload

The base `Transport` fallback can only check cancellation before and after a legacy blocking send. It cannot promise interruption of that send.

Tests MUST distinguish the stronger TCP implementation guarantee from the compatibility fallback. They MUST NOT use a fallback-only transport to claim that TCP cancellation is interruptible.

## 11. Timeout semantics

The suite MUST distinguish connection timeout, socket I/O timeout, operation deadline, and explicit close.

- A connection timeout bounds the documented connection-establishment phase.
- An I/O timeout bounds a blocked socket transfer according to the configured policy.
- An absolute deadline bounds the deadline-aware send as a whole.
- Explicit close interrupts admitted socket operations and is terminal.

Tests SHOULD cover a peer that sends a prefix but stalls before the body, a peer that stops reading during a large send, and an unreachable endpoint.

The test must not assume that DNS resolution is necessarily bounded by a socket I/O timeout. If strict end-to-end deadline behavior including name resolution is required, that requirement must be explicit in the API and implementation contract.

Timeout assertions MUST use monotonic time and bounded tolerances. They MUST avoid depending on a single exact scheduler wake-up time.

## 12. Socket options and platform behavior

The test suite MUST verify externally observable behavior where possible and avoid asserting platform-specific tuning values that the API does not guarantee.

### 12.1 Keepalive

When enabled, the transport SHOULD request TCP keepalive and apply the configured idle, interval, and probe-count settings where the operating system exposes them.

When disabled, it MUST NOT claim that keepalive is active.

Keepalive is not an application heartbeat and does not prove peer health or delivery.

### 12.2 TCP_NODELAY

When enabled, the transport SHOULD request TCP_NODELAY. When disabled, it MUST not claim that the option was enabled.

The test MUST NOT infer message boundaries, correctness, or security from TCP_NODELAY.

### 12.3 Native API differences

Windows uses Winsock; POSIX systems use their supported socket interfaces. Tests MUST respect native type widths, error models, and close semantics.

Platform-specific behavior MUST be isolated behind fixtures or conditional compilation. Shared behavioral assertions SHOULD remain common across platforms.

### 12.4 SIGPIPE and process survival

On POSIX systems, a peer closing during send MUST NOT terminate the test process through SIGPIPE. The expected result is a controlled send failure.

### 12.5 Winsock runtime

Windows test fixtures MUST initialize Winsock before creating sockets and release their resources in a well-defined order. They MUST NOT race process-wide Winsock cleanup against active transports.

## 13. Test fixture and harness design

### 13.1 Loopback-only infrastructure

Tests MUST use local loopback listeners and ephemeral ports. They MUST NOT depend on public DNS, internet connectivity, public services, or external infrastructure.

Every listener and accepted socket MUST have clear ownership. Every thread MUST be joined. Every promise, future, pipe, event, and synchronization object MUST have a bounded completion path.

### 13.2 RAII resource management

The test harness SHOULD provide small RAII wrappers for native sockets, listeners, accepted clients, platform runtime initialization, and temporary resources.

Cleanup MUST occur on assertion failure where the test framework permits it. Where plain `assert` is retained, fixture destructors and scope guards SHOULD still protect native resources and worker threads from accidental leaks.

### 13.3 Deterministic synchronization

Use promises/futures, barriers, latches, condition variables, or explicit peer protocol messages to coordinate test phases.

A sleep MAY be used to simulate a peer delay after the test has already established the relevant state, but a sleep MUST NOT be the sole proof that an operation is blocked or that a race has occurred.

### 13.4 Bounded waits

Every wait for a peer, worker, future, child process, or close completion MUST have a timeout. A timeout failure must produce enough context to identify the stalled phase.

The test executable MUST NOT hang indefinitely when the transport regresses.

### 13.5 Temporary resources

If a scenario needs files or durable state, it MUST use a unique temporary directory and clean it on all exit paths. TCP transport tests should otherwise remain independent of the EventBus persistence layer.

### 13.6 Assertions and diagnostics

Assertions MUST remain enabled in the test target, including Release configurations where the project intentionally uses `-UNDEBUG` or the compiler equivalent.

Failure messages SHOULD identify the scenario, operation, expected state, actual state, and relevant elapsed time or byte count. Tests MUST NOT print secrets, authentication proofs, key material, or application payloads that may contain sensitive data.

## 14. Required scenario matrix

The following matrix defines the minimum behavioral coverage expected of a complete suite. Scenarios may be split into named helper tests or separate platform-specific executables, provided the CTest registration and coverage remain clear.

| ID | Scenario | Required proof |
|---|---|---|
| CFG-01 | Empty host | Construction rejects invalid configuration. |
| CFG-02 | Zero port | Construction rejects invalid configuration. |
| CFG-03 | Zero frame limit | Construction rejects invalid configuration. |
| CFG-04 | Frame limit above public ceiling | Construction rejects invalid configuration. |
| CFG-05 | Non-positive I/O timeout | Construction rejects invalid configuration. |
| CON-01 | Lazy construction | No connection is required merely to construct the object. |
| CON-02 | Loopback connect | A valid operation connects to the configured endpoint. |
| CON-03 | Connection refusal | Failure is bounded and diagnostic. |
| CON-04 | Resolution failure | Failure is controlled and does not leak resources. |
| CON-05 | Reuse | Sequential operations use the documented connection policy. |
| FRM-01 | Prefix encoding | Four-byte big-endian length is exact. |
| FRM-02 | Prefix fragmentation | Partial prefix delivery is reconstructed correctly. |
| FRM-03 | Body fragmentation | Partial body delivery is reconstructed correctly. |
| FRM-04 | Binary transparency | All payload bytes are preserved. |
| FRM-05 | Multiple frames | Frame boundaries are preserved on one stream. |
| FRM-06 | Empty outbound frame | Send fails without emitting a valid frame. |
| FRM-07 | Oversized outbound frame | Send fails before network transfer. |
| FRM-08 | Zero inbound length | Receive fails before publishing a frame. |
| FRM-09 | Oversized inbound length | Receive rejects before body allocation. |
| FRM-10 | Truncated prefix | Receive fails without publishing data. |
| FRM-11 | Truncated body | Receive fails without publishing partial data. |
| IO-01 | Peer closes before send | Send returns failure without process termination. |
| IO-02 | Peer reset during send | Failure is controlled; damaged socket is retired. |
| IO-03 | Peer closes during receive | Receive returns failure and does not expose a partial frame. |
| IO-04 | Stalled peer | I/O timeout or explicit close bounds the wait. |
| IO-05 | Reconnect after recoverable failure | Behavior follows the documented retry/connection contract. |
| CONC-01 | Concurrent sends | Frames remain whole and non-interleaved. |
| CONC-02 | Concurrent receives | Each result is one complete frame. |
| CONC-03 | Full duplex | Send and receive progress without accidental cross-lock deadlock. |
| CONC-04 | Simultaneous first use | Connection publication is serialized and losing sockets are released. |
| CLS-01 | Close before connect | Close is safe and terminal. |
| CLS-02 | Close during blocked send | Send wakes and fails within a bounded interval. |
| CLS-03 | Close during blocked receive | Receive wakes and fails within a bounded interval. |
| CLS-04 | Concurrent close calls | Calls complete safely and idempotently. |
| CLS-05 | Operation after close | New operations fail promptly. |
| CLS-06 | Repeated lifecycle race | No stale-handle use, double close, leak, or deadlock. |
| CAN-01 | Pre-cancelled send | No network work begins. |
| CAN-02 | Expired deadline | No network work begins. |
| CAN-03 | Cancellation during blocked send | Operation is interrupted within tolerance. |
| CAN-04 | Deadline during blocked send | Absolute deadline is enforced. |
| CAN-05 | Cancellation with concurrent receive | Cross-operation effects match the documented contract. |
| OPT-01 | Keepalive enabled | Requested option behavior is applied where supported. |
| OPT-02 | Keepalive disabled | Transport does not claim keepalive is active. |
| OPT-03 | TCP_NODELAY configuration | Requested option behavior is applied where supported. |
| PLT-01 | POSIX peer close during send | Process survives; send reports failure. |
| PLT-02 | Windows socket lifecycle | Winsock resources and handles are released safely. |
| PLT-03 | IPv6 loopback | Supported address-family behavior is verified when available. |
| RES-01 | Repeated create/use/close | No resource growth or handle leak across repetitions. |
| RES-02 | Worker cleanup | No test-owned thread is left running after a scenario. |

A scenario may be marked unsupported only when the platform genuinely lacks the capability or the API explicitly excludes it. Unsupported coverage MUST be reported as skipped or not applicable, never as a passing assertion.

## 15. Property, stress, and sanitizer coverage

Beyond the deterministic matrix, the suite SHOULD include repeatable stress profiles.

### 15.1 Payload property coverage

Generate payload sizes around important boundaries:

- 1 byte.
- 2, 3, and 4 bytes.
- Values around typical socket buffer sizes.
- Values immediately below, at, and above configured limits.
- Several deterministic pseudo-random sizes.
- Large payloads within the configured maximum.

For every successful round trip, compare the full payload byte-for-byte.

Randomized tests MUST use a recorded seed so failures can be reproduced. The default test suite MUST remain bounded and reasonably fast.

### 15.2 Lifecycle stress

Repeat controlled send/receive/close interleavings sufficiently to exercise lifecycle transitions. Each iteration MUST have bounded waits and complete cleanup.

Stress tests MUST not rely on a race occurring by chance. Use synchronization to force the intended overlap.

### 15.3 Sanitizers

The test target SHOULD run under the EventBus sanitizer profiles where supported:

- AddressSanitizer for memory errors and use-after-free.
- ThreadSanitizer for data races and synchronization errors.
- UndefinedBehaviorSanitizer for undefined behavior.

Sanitizer incompatibilities MUST be documented rather than hidden by silently disabling instrumentation.

A clean sanitizer run is useful evidence, but it does not replace deterministic assertions for protocol and lifecycle guarantees.

## 16. CMake integration and execution contract

The EventBus test target is owned by `tests/CMakeLists.txt` and is enabled through the EventBus test configuration.

The target MUST:

- Compile as C++20.
- Link against `GPlatform::Events`.
- Inherit the module's warning and sanitizer policy.
- Keep assertions active.
- Register a stable CTest name.
- Have a bounded execution timeout appropriate to its largest deterministic scenario.
- Avoid requiring public network access.

The current source fixture uses POSIX socket headers and is conditionally registered for non-Windows builds. The target-state test architecture SHOULD separate portable transport behavior from native-platform fixtures so that Windows receives meaningful TCP transport coverage as well. A POSIX-only test MUST NOT be presented as cross-platform verification.

A suitable organization is:

1. Shared behavioral scenarios expressed against portable fixture abstractions.
2. POSIX-specific socket fault-injection cases.
3. Winsock-specific lifecycle and error cases.
4. Optional stress scenarios behind the existing EventBus stress configuration.

Do not register two tests with the same CTest name. Do not make the regular suite depend on stress-only targets. Any CMake change must preserve the repository's existing module options and target-scoped sanitizer behavior.

The test MUST be runnable directly through its executable and through CTest. Test registration must not trigger or depend on GitHub Actions or any workflow.

## 17. Security and trust boundaries

The TCP transport is not the cryptographic security provider.

Tests in this file MUST NOT confuse:

- TCP connection establishment with peer authentication.
- TCP checksums with cryptographic integrity.
- TCP keepalive with authenticated liveness.
- A valid length prefix with a valid distributed event.
- Successful local send with remote event acceptance.
- Transport retry with durable delivery.

The distributed EventBus security provider owns authenticated frame protection and topic authorization. The protocol and Node own frame semantics and replay checks. The transport owns only byte-stream framing and socket transfer.

The transport MUST reject malformed lengths and incomplete frames regardless of whether higher layers use encryption. It MUST NOT log keys, proofs, plaintext payloads, or other secrets.

TLS/mTLS requirements for network metadata confidentiality and certificate-based endpoint identity belong to the deployment/network boundary described in `../SECURITY.md` and `../DISTRIBUTED_TRANSPORT.md`.

## 18. Failure semantics and recovery boundaries

A failed operation MUST leave the transport in a well-defined state.

- A configuration error is a local rejection.
- A connection error means no usable connection was established.
- A send error may be ambiguous if some bytes reached the peer.
- A receive error after partial framing means the stream may no longer be synchronized.
- A timeout is a failed operation, not a successful partial transfer.
- Cancellation is a failed operation and follows the documented socket-lifecycle consequence.
- Terminal close prevents future operations.

The test MUST NOT infer whether the remote application processed a frame from the local TCP result.

Recovery of distributed event delivery belongs to the durable Outbox, retry worker, peer-state store, and acknowledgement protocol. Those systems have their own dedicated tests. This suite may use a fake peer to control transport behavior, but MUST NOT duplicate or weaken their delivery guarantees.

## 19. Non-goals

The following are intentionally outside this test's responsibility:

- TCP server/listener implementation.
- Connection pools or multi-endpoint routing.
- Server-side admission control and per-peer quotas.
- TLS certificate issuance, validation, or mTLS termination.
- OpenSSL key generation, rotation, revocation, or proof replay cache.
- Event schema validation and serialization.
- Event ordering across multiple independent connections.
- Durable event persistence and crash recovery.
- Processing acknowledgements and Outbox retirement.
- Exactly-once business effects.
- Application-level retries and backoff policy.
- Benchmark claims or throughput targets.

These concerns MUST be verified by their owning components and integration suites. This file MUST remain focused on the TCP transport boundary.

## 20. Acceptance criteria

The test suite is acceptable only when all mandatory requirements below are met:

1. The public configuration and frame bounds are tested at meaningful boundaries.
2. The test independently verifies the four-byte big-endian length prefix.
3. Fragmented prefixes and payloads are handled correctly.
4. Binary payloads are preserved byte-for-byte.
5. Multiple frames cannot interleave or lose their boundaries.
6. Empty, oversized, malformed, and truncated input is rejected safely.
7. Oversized input is rejected before payload allocation.
8. Connection failures and peer disconnects produce bounded, controlled failures.
9. Concurrent sends and receives preserve whole-frame semantics.
10. Close wakes blocked operations and prevents new operation admission.
11. Concurrent close calls are safe and idempotent.
12. Native socket handles are not closed while admitted operations can still use them.
13. Cancellation and absolute deadlines are tested under controlled blocked-I/O conditions.
14. The cancellation contract and its effect on a shared connection are explicit.
15. POSIX and Windows behavior are covered by appropriate platform-specific fixtures.
16. Every thread and native resource has deterministic cleanup.
17. No test relies on public network services or fixed ports.
18. Every wait is bounded and produces useful failure diagnostics.
19. Assertions remain active in all supported test configurations.
20. Sanitizer profiles can exercise the target where supported.
21. CTest reports the stable test name and the target has an appropriate timeout.
22. No test claims remote durable delivery from a local TCP send result.
23. The suite can be run independently and repeatedly without depending on CI workflow execution.

A passing test executable is evidence only for the scenarios it actually executes. It MUST NOT be described as proof of untested platforms, unsupported capabilities, or higher-level distributed delivery guarantees.

## 21. Maintenance and change control

When changing this test:

1. Preserve the single responsibility: verification of the outbound TCP transport contract.
2. Keep scenarios named after the invariant they protect.
3. Update this specification when the public API, framing contract, lifecycle behavior, timeout semantics, or platform support changes.
4. Keep the test aligned with `TcpTransport.hpp`, `TcpTransport.cpp`, and `DistributedEventTransport.hpp`.
5. Keep framing expectations aligned with `DistributedEventProtocol.hpp` without confusing transport framing with protocol framing.
6. Keep deployment assumptions aligned with `DISTRIBUTED_TRANSPORT.md`.
7. Keep security boundaries aligned with `SECURITY.md`.
8. Do not weaken assertions to accommodate a production defect.
9. Do not introduce test-only production branches to simulate a passing result.
10. Do not replace real loopback socket behavior with an in-memory mock for scenarios whose purpose is to verify TCP.
11. Do not use sleeps as a substitute for synchronization.
12. Do not claim a platform passed when its test was not built or executed.
13. Record intentional limitations and platform exclusions explicitly.
14. Keep all changes on the repository's authorized `main` branch.
15. Do not trigger GitHub Actions or other workflows as part of test verification.

If a requirement cannot be verified through the public interface, first consider a deterministic loopback fixture or a narrowly scoped test seam. Any new seam must preserve production behavior and must not expose private implementation state as a permanent public API without architectural justification.

## 22. Related files and contracts

- `../README.md` — EventBus system overview, ownership, and module responsibilities.
- `../CMakeLists.txt` — production target, module options, dependency declarations, and sanitizer policy.
- `CMakeLists.txt` — test executable definitions and CTest registration.
- `../include/GPlatform/Events/Distributed/TcpTransport.hpp` — public TCP configuration and transport API.
- `../src/Distributed/TcpTransport.cpp` — native socket implementation and lifecycle behavior.
- `../include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` — abstract transport and cancellation compatibility contract.
- `../include/GPlatform/Events/Distributed/DistributedEventProtocol.hpp` — distributed frame protocol declaration.
- `../src/Distributed/DistributedEventProtocol.cpp` — protocol encoding and decoding implementation.
- `../include/GPlatform/Events/Distributed/DistributedEventNode.hpp` — distributed Node send/receive boundary.
- `../include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp` — security-provider abstraction.
- `../include/GPlatform/Events/Distributed/OpenSslSecurityProvider.hpp` and `../src/Distributed/OpenSslSecurityProvider.cpp` — production cryptographic provider.
- `../include/GPlatform/Events/Distributed/PeerStateStore.hpp` and `../src/Distributed/PeerStateStore.cpp` — durable peer sequence and duplicate state.
- `../DISTRIBUTED_TRANSPORT.md` — supported outbound topology and separate inbound-ingress responsibility.
- `../SECURITY.md` — authentication, authorization, frame protection, and TLS/mTLS boundaries.
- `DistributedEventTests.cpp` — distributed event behavior.
- `DistributedReliabilityTests.cpp` — delivery reliability, deduplication, and acknowledgement behavior.
- `DistributedSecurityProviderTests.cpp` — cryptographic provider behavior.
- `DistributedProcessIntegrationTests.cpp` — process-level persistence and recovery integration.

This document is the target-state verification contract for `DistributedTcpTransportTests.cpp`. It must remain explicit about the distinction between transport behavior, distributed protocol behavior, cryptographic security, and durable event delivery.
