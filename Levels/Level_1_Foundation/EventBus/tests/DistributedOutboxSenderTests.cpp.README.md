# DistributedOutboxSenderTests.cpp — Normative Test Specification

> **Document type:** Normative test-design and acceptance specification  
> **Product:** GPlatform  
> **Level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Test source:** `tests/DistributedOutboxSenderTests.cpp`  
> **Public API under test:** `GPlatform::Events::Distributed::SendOutboxEvent`  
> **Primary header:** `include/GPlatform/Events/Distributed/DistributedOutboxSender.hpp`  
> **Language baseline:** C++20  
> **Build target:** `DistributedOutboxSenderTests`  
> **CTest name:** `GPlatform.Events.DistributedOutboxSenderTests`

This specification defines what the test translation unit must prove when it is complete. It is a forward-looking contract, not a claim that every scenario described here is already implemented. The test is an executable verification boundary for the Outbox-to-distributed-send adapter. It must test observable behavior and architectural ownership, not reproduce implementation details or merely confirm that one encoded frame can be decoded.

---

## 1. Mission and verification boundary

The test suite must establish that one durable `OutboxEvent` can be transformed into one valid, bounded, retry-capable distributed frame and submitted through an already configured `Distributed::Node`, while preserving the event's immutable identity and metadata.

The suite must prove all of the following:

1. A valid event is mapped to the canonical `EventEnvelope` without losing or changing semantically meaningful fields.
2. The envelope is encoded using the public envelope codec and wrapped in the canonical distributed frame format.
3. The frame carries the Outbox event's stable sequence and the protocol's named reliable-retry flag.
4. The supplied Node remains the only boundary through which peer validation, outbound authentication, topic authorization, frame protection, sequence/replay policy and transport I/O are reached.
5. Invalid input, size violations, security failures, cancellation and deadlines fail closed and do not accidentally become successful sends.
6. A failure result is not misrepresented as proof that the remote peer received nothing; uncertain delivery remains eligible for retry with the original identity.
7. The sender does not mutate or acknowledge the durable Outbox record.
8. Diagnostics are useful but do not disclose payloads, proofs, keys or credentials.
9. The test harness itself is deterministic, isolated, bounded, and reliable in Debug and Release test configurations.

### 1.1 What this test owns

This test owns the direct contract of `SendOutboxEvent`: input validation, Outbox-to-envelope mapping, envelope/frame construction, flag and sequence selection, delegation to `Node::Send`, cancellation/deadline propagation, return/error semantics, and preservation of caller-owned inputs.

### 1.2 What this test does not own

It must not duplicate the complete test responsibility of:

- `DistributedOutboxRetryWorkerTests.cpp`: retry policy, retry scheduling, attempt bookkeeping, worker thread lifecycle, shutdown, quarantine and restart recovery;
- `DistributedEventTests.cpp`: general Node, frame, peer/topic sequence and receive behavior;
- `DistributedReliabilityTests.cpp`: broader distributed reliability and recovery contracts;
- `DistributedProcessIntegrationTests.cpp`: cross-process behavior and end-to-end integration;
- `DistributedSecurityProviderTests.cpp`: cryptographic provider correctness, key lifecycle and proof replay behavior;
- `EventOutboxTests.cpp`: durable Outbox append, replay, acknowledgement, retention and compaction.

These suites may be referenced as integration evidence, but the sender test must independently verify the adapter-specific guarantees that are observable at its boundary.

## 2. Architectural position and ownership

The intended path is:

```text
Producer / transactional publication
              |
              v
       EventOutbox::Append
              |
              v
      Durable OutboxEvent
              |
              v
 DistributedOutboxRetryWorker
     policy / attempt / deadline
              |
              v
       SendOutboxEvent
     validate + map + encode
              |
              v
       Distributed::Node
   peer / topic / security / sequence
              |
              v
      Distributed::Transport
              |
              v
         Remote Node
              |
              v
  Durable consumer processing
              |
              v
 Authoritative processing ACK
              |
              v
     EventOutbox::Acknowledge
```

The test must preserve these ownership boundaries:

| Concern | Authoritative owner | Sender-test obligation |
|---|---|---|
| Durable event identity and pending state | `EventOutbox` | Verify the sender does not mutate the supplied event or acknowledge it |
| Retry count, backoff, retry timing and exhaustion | `DistributedOutboxRetryWorker` | Verify one invocation is one attempt; do not test the worker's scheduler here |
| Mapping and one-attempt frame construction | `DistributedOutboxSender.hpp` | Verify field-for-field mapping and frame construction |
| Envelope schema and binary codec | `DistributedEventEnvelope.hpp` | Verify the sender uses the canonical codec and round-trips the complete envelope |
| Frame header, sequence, flags, checksum and codec | `DistributedEventProtocol.hpp/.cpp` | Verify the resulting frame's observable contract |
| Peer/topic checks and send coordination | `DistributedEventNode.hpp` | Verify delegation and the absence of bypass paths |
| Authentication, authorization and frame protection | Configured `SecurityProvider` | Use controllable fakes to verify success/failure delegation |
| Byte transfer and transport cancellation | Configured `Transport` | Observe exact bytes, calls, cancellation and deadlines |
| Durable peer state and replay tracking | `PeerStateStore` / Node | Do not emulate its persistence algorithm in this unit test |
| Remote side effects and deduplication | Receiving application | Do not claim exactly-once effects from sender success |
| Processing ACK and durable Outbox ACK | ACK integration / `EventOutbox` | Verify local send success is not an ACK |

The sender must remain a stateless synchronous adapter. It must not own a socket, worker, queue, retry loop, persistence operation, ACK operation, event-ID generator or cryptographic key store.

## 3. Public contract to be verified

The public API is in `GPlatform::Events::Distributed`:

- the convenience overload accepts a Node, immutable Outbox event, proof span, error output and optional maximum frame size;
- the cancellation-aware overload additionally accepts a `std::stop_token` and an absolute `std::chrono::steady_clock::time_point` deadline.

The test must exercise both overloads. The convenience overload must behave as a delegation to the cancellation-aware path with no caller-requested cancellation and the documented effectively unbounded deadline. The cancellation-aware overload is the authoritative path for all detailed tests.

### 3.1 Input lifetime and immutability

- The Node must outlive the complete call.
- The event and proof storage must remain valid and unchanged for the complete call.
- The sender must not retain references, spans, pointers or views after return.
- The sender must not mutate the event, payload, proof bytes or caller-owned data.
- The error output is an output parameter; it must be cleared on success and contain a bounded, non-secret diagnostic on failure.

### 3.2 Result semantics

A `true` result means only that the configured Node send path reported successful local transport completion within the observed cancellation/deadline conditions. It does **not** prove remote receipt, successful decryption, dispatch, durable processing, business completion or authoritative acknowledgement.

A `false` result covers invalid input, cancellation, expired deadline, encoding failure, Node validation failure, authentication/authorization rejection, protection failure, frame-bound rejection, transport failure and uncertain send outcomes.

The tests must explicitly preserve the distinction between:

- local frame construction;
- local Node/transport completion;
- remote receipt and validation;
- durable consumer processing;
- authoritative processing acknowledgement;
- durable removal from the Outbox.

No sender test may treat the first or second stage as proof of the later stages.

## 4. Canonical fixture and test-double design

The suite should use purpose-built fakes with observable, controllable behavior. Fakes must be small enough that a failure can be attributed to one boundary.

### 4.1 Capturing transport

The capturing transport must:

- implement the legacy `Transport::Send(frame, error)` operation;
- record every send call and an exact copy of the supplied byte sequence;
- support configured success and failure results;
- support a configured diagnostic;
- optionally block at a deterministic synchronization point for deadline/cancellation tests;
- record whether it was closed;
- avoid sleeps as a synchronization primitive;
- never inspect or alter the logical event payload.

Where the cancellation-aware transport overload is overridden, the fake must record the exact stop-token/deadline behavior and provide deterministic cooperative cancellation. A separate legacy-only fake should exercise the compatibility fallback, whose blocking call cannot be forcibly interrupted by the base implementation.

### 4.2 Recording security provider

The recording security provider must independently control and record:

- outbound authentication result;
- topic authorization result;
- frame-protection result;
- protected output bytes;
- calls and call order;
- peer identity and topic arguments;
- proof bytes received by the provider;
- whether a protection failure supplied a diagnostic.

The fake must be intentionally non-cryptographic. Cryptographic correctness belongs to `DistributedSecurityProviderTests.cpp`. Its purpose is to prove that the sender delegates to Node and that Node invokes the configured security boundary.

The fake must never log or print proof bytes. Assertions may compare in-memory test bytes where needed, but failure output must not dump them.

### 4.3 Canonical event fixture

A reusable fixture must populate every semantically meaningful field with distinct, non-default values so field swaps and omissions are detectable:

- non-zero EventId and sequence;
- non-zero schema version;
- type, source and producer identity;
- tenant, workspace and project scope;
- channel, partition key and idempotency key;
- correlation and causation identifiers;
- creation and publication timestamps;
- trace flags, trace ID, span ID and parent span ID;
- priority and data classification;
- destination peer and destination topic;
- a payload containing multiple non-text bytes, including zero and high-bit values;
- Outbox-only attempt and scheduling metadata with values deliberately different from event timestamps.

The fixture must have a documented valid baseline. Each negative test should change one condition at a time, so the failing contract is unambiguous.

### 4.4 Determinism requirements

- Do not depend on external networks, DNS, real sockets, wall-clock sleeps or live credentials.
- Use unique temporary paths only in tests that genuinely require persistent integration; the direct sender unit suite should not require a journal.
- Use promises, latches, condition variables or equivalent explicit handshakes for blocked operations.
- Bound every wait and fail with a clear diagnostic on timeout.
- Ensure every blocked fake is released during cleanup, including when an assertion fails.
- Do not share mutable fake state between independent test cases.
- Keep tests order-independent and safe under repeated execution.

## 5. Required successful-path verification

### 5.1 Complete field mapping

After a successful send, decode the captured frame with the canonical `DecodeFrame`, then decode its body with `DecodeEventEnvelope`. Compare every mapped field against the original Outbox event.

The comparison must cover:

| Outbox source | Required envelope result |
|---|---|
| `id` | Exact EventId equality |
| `sequence` | Exact sequence equality |
| `schemaVersion` | Exact schema version |
| `correlationId`, `causationId` | Exact identifiers |
| `createdAtUnixMs`, `publishedAtUnixMs` | Exact timestamps |
| `traceFlags`, `traceIdHex`, `spanId`, `parentSpanId` | Exact trace context |
| `priority`, `classification` | Exact metadata |
| `type`, `source`, `producerId` | Exact provenance |
| `tenantId`, `workspaceId`, `projectId` | Exact scope |
| `channel`, `partitionKey` | Exact logical routing metadata |
| `idempotencyKey` | Exact application idempotency metadata |
| `payload` | Byte-for-byte equality |

The destination peer and topic are Node routing arguments, not substitutes for envelope fields. The test must verify they reach the Node/security boundary unchanged.

Outbox bookkeeping such as retry attempts, last-attempt time, ACK deadline, next-attempt time and last error must not be injected into the logical envelope unless a separately versioned envelope contract explicitly introduces those fields.

### 5.2 Frame contract

Verify all of the following:

- exactly one transport send occurs for one successful invocation;
- the captured bytes form one complete frame;
- the canonical frame decoder accepts the frame under the configured maximum;
- the frame sequence equals the original Outbox event sequence;
- the reliable-retry flag is the documented semantic flag (currently represented by bit value `0x02`; tests should use a named protocol constant when available);
- the frame body is exactly one valid encoded event envelope;
- the decoded envelope preserves the full fixture;
- no trailing bytes, second frame, hidden prefix or extra application payload is introduced;
- the checksum/integrity field is accepted by the canonical decoder.

Do not duplicate the codec implementation in the test. The test must use the public decoder to verify the bytes produced by the sender.

### 5.3 Caller-owned state

Snapshot the event and payload before invocation. After both success and failure paths, verify:

- all source fields remain unchanged;
- payload bytes remain unchanged;
- proof bytes remain unchanged;
- no caller-owned storage has been retained or modified;
- the success diagnostic is empty.

### 5.4 Convenience overload

Verify that the convenience overload produces the same semantic envelope and reliable frame contract as the cancellation-aware overload. It must not introduce a different mapping, flag, identity or size policy.

## 6. Validation and rejection matrix

Each validation test must assert the return value, diagnostic, transport call count, and any security call count that is relevant. Invalid input must fail before transport is invoked.

| Area | Required cases |
|---|---|
| Node | Invalid configuration; absent transport; required security provider missing |
| Event identity | Zero EventId; zero sequence |
| Schema | Zero schema version; empty event type |
| Destination | Empty peer; empty topic; peer/topic exceeding Node identity bounds |
| Event metadata | Invalid priority; invalid classification; invalid text/encoding where the canonical contract rejects it |
| Frame limit | Zero maximum; maximum smaller than the minimum valid frame; boundary exactly at limit; one byte over limit |
| Envelope size | Oversized payload; oversized individual metadata field; aggregate envelope overflow |
| Arithmetic | Length and aggregate-size calculations near integer limits; no wraparound acceptance |
| Codec | Envelope encoding failure; frame encoding failure; no partial frame forwarded |
| Protected output | Protected frame exceeding configured maximum; no transport send |
| Input integrity | Event and proof buffers remain unchanged for every rejection |
| Error handling | Failure diagnostic is non-empty, bounded and non-sensitive |

For every rejected case, verify that the sender does not silently:

- create an EventId or sequence;
- replace a destination;
- truncate a field or payload;
- discard metadata to fit the frame;
- rewrite timestamps or retry metadata;
- mark the event acknowledged;
- convert failure into success.

The configured maximum must be treated as the maximum complete frame size, including the frame header and any applicable protected-frame overhead at the Node boundary. The test must distinguish envelope-body size from complete-frame size.

## 7. Security and Node-delegation verification

The sender must not bypass Node to call the transport directly. Use the recording security provider and transport to verify the observable call chain.

Required scenarios:

1. Successful outbound authentication and authorization permit the send to proceed.
2. Authentication rejection returns failure and prevents frame protection and transport transmission.
3. Topic authorization rejection returns failure and prevents frame protection and transport transmission.
4. Frame protection rejection returns failure and prevents transport transmission.
5. The exact destination peer, destination topic and proof span reach the configured security boundary.
6. The frame presented for protection is the canonical encoded frame.
7. The transport receives the protected output, not the unprotected input frame, whenever a security provider is configured.
8. A Node configured without required authentication/security cannot be treated as a valid production send configuration.
9. A provider that returns failure cannot be bypassed by a fallback plaintext send.
10. No proof, key, credential, plaintext payload or sensitive frame material appears in diagnostics.

The fake provider must not be used to claim AES-GCM, HMAC, proof freshness, key rotation or replay-cache correctness. Those guarantees require the real provider's dedicated security tests.

The frame CRC is not authentication. The test must not interpret successful frame decoding or checksum validation as proof of peer identity or authorization.

## 8. Cancellation and deadline verification

The cancellation-aware overload must be tested at each observable checkpoint:

- stop requested before function entry;
- deadline expired before function entry;
- cancellation after envelope encoding but before Node send;
- deadline expiry before Node send;
- cancellation while Node waits for its send serialization gate;
- deadline expiry while Node waits for the send gate;
- cancellation before frame protection;
- deadline expiry before frame protection;
- cancellation before transport write;
- cooperative cancellation during a transport write;
- cooperative transport deadline expiry;
- transport returns after the deadline;
- stop is requested concurrently with a send attempt.

For each case:

- the result must be failure when cancellation/deadline is observed;
- the diagnostic must identify cancellation or deadline expiry without sensitive data;
- no later stage may be invoked after an earlier stage rejects the attempt;
- the event and proof remain unchanged;
- no Outbox acknowledgement is produced;
- the test must not hang.

### 8.1 Legacy transport compatibility

The base `Transport` cancellation-aware overload can only check cancellation before and after a legacy blocking `Send`. It cannot interrupt a legacy implementation while that call is blocked.

Tests must distinguish this compatibility behavior from a transport that genuinely implements cooperative interruption. Documentation and assertions must not claim hard cancellation guarantees for a legacy blocking transport.

### 8.2 Clock discipline

Deadlines use `std::chrono::steady_clock`, not wall-clock time. The tests must not compare the deadline against Unix-millisecond Outbox timestamps or assume that a wall-clock adjustment changes a monotonic deadline.

## 9. Failure, ambiguity and retry identity

A transport failure can occur after a partial write or after the remote endpoint has received enough bytes to process the event. The sender cannot infer the remote outcome from a local false return.

Required assertions:

- transport failure returns false;
- the original EventId and sequence remain unchanged;
- the sender does not create a new identity for a retry;
- the sender does not mark the event acknowledged;
- a subsequent independent invocation with the same event produces the same logical envelope and stable event/frame sequence;
- the retry-capable frame flag remains set;
- a newly supplied proof may differ between attempts, because proof freshness belongs to the security integration and must not alter event identity;
- an uncertain send is surfaced as a failed local attempt, not as proof of non-delivery.

The actual retry schedule, attempt count persistence, backoff, exhaustion, quarantine and restart recovery belong to `DistributedOutboxRetryWorkerTests.cpp`. This test should verify only the sender behavior that makes safe redelivery possible.

## 10. Diagnostics and privacy contract

For every failure category, verify a useful bounded diagnostic is available. Diagnostics should identify the stage or category, for example:

- invalid node or destination;
- invalid event identity or schema;
- envelope size/encoding failure;
- frame size/encoding failure;
- cancellation or deadline expiry;
- peer authentication or topic authorization failure;
- frame protection failure;
- transport failure.

The exact diagnostic wording should not be frozen unless it is a documented public compatibility contract. Prefer assertions on non-empty output, bounded length, stable error category where available, and absence of sensitive values.

Never include:

- payload bytes or serialized payload text;
- authentication proof bytes;
- private or pairwise keys;
- encryption nonces/tags where policy classifies them as sensitive;
- credentials or secret configuration;
- unbounded peer-controlled strings.

If structured diagnostics are introduced by the EventBus, test their stable category and redaction behavior rather than parsing incidental prose.

## 11. Concurrency and lifetime verification

The sender is synchronous and must not retain caller-owned state. Node serializes its send path; the sender must not add hidden global mutable state.

Required tests:

- concurrent calls using independent events and independent proof buffers;
- concurrent calls sharing one Node, with deterministic transport serialization;
- each captured frame decodes to exactly one of the submitted event identities;
- no event metadata or payload bytes cross between calls;
- each call receives its own result and diagnostic;
- cancellation of one call does not mutate another call's event or proof;
- caller-owned event/proof objects can be destroyed immediately after the call returns without later access by the sender;
- repeated invocation does not accumulate sender-owned state or retain prior events.

Do not use a timing-only race test. Use barriers/promises and bounded waits to force the intended interleavings. ThreadSanitizer should be used for the Node/concurrent-send profile where supported; the unit test must remain deterministic even without a sanitizer.

## 12. Test organization and recommended structure

Keep the test translation unit readable by grouping scenarios by contract rather than placing every assertion in one monolithic `main`.

A suitable organization is:

1. **Test doubles:** capturing transport, recording security provider and optional cooperative/legacy transport variants.
2. **Fixture builders:** valid canonical event, boundary event, and helpers to snapshot/compare all event fields.
3. **Frame inspection helper:** decode the captured frame and envelope using the public codecs.
4. **Success contract tests:** convenience overload, cancellation-aware overload, complete field mapping and frame metadata.
5. **Validation tests:** invalid identity/destination/schema and size boundaries.
6. **Security tests:** authentication, authorization and protection rejection.
7. **Cancellation tests:** pre-cancelled, expired deadline and deterministic in-flight cancellation.
8. **Transport failure tests:** false return, diagnostic propagation and ambiguous outcome semantics.
9. **Immutability/lifetime tests:** source buffers and event snapshots.
10. **Concurrency tests:** independent events sharing one Node.
11. **Test entry point:** invoke all named cases and report a useful failure location.

Prefer small helpers such as `MakeValidOutboxEvent()`, `DecodeCapturedEnvelope()`, `AssertEventUnchanged()` and `AssertNoSensitiveDiagnostic()`. These are illustrative names, not mandatory public APIs.

Use the repository's existing assertion/test conventions. If the suite continues to use standard `assert`, preserve the CMake `-UNDEBUG` / `/UNDEBUG` configuration so assertions remain active in Release builds. Do not silently depend on debug-only assertions.

## 13. Build-system and test registration contract

The EventBus test CMake file registers `DistributedOutboxSenderTests` as a normal EventBus test executable linked to `GPlatform::Events`, compiled as C++20, instrumented through the EventBus sanitizer helper and registered with CTest as:

```text
GPlatform.Events.DistributedOutboxSenderTests
```

The test must remain independent of Level 2–10 targets. It must not require a live network, an external service, a production secret, a real peer or an installed application.

Representative local commands from the repository root:

```powershell
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --config Debug --target DistributedOutboxSenderTests
ctest --test-dir build -C Debug -R GPlatform.Events.DistributedOutboxSenderTests --output-on-failure
```

For a Release configuration, keep assertions enabled through the existing EventBus test target options. Use the generator-appropriate configuration argument where required.

The EventBus module exposes sanitizer profiles through `GPLATFORM_EVENTS_SANITIZER`:

- `ADDRESS`: memory safety and lifetime errors;
- `UNDEFINED`: undefined behavior;
- `THREAD`: data races in supported GCC/Clang environments.

Run sanitizer profiles in separate build directories/configurations. Do not combine incompatible profiles or claim sanitizer coverage when the toolchain does not support it. Fuzzing the binary codec belongs to the existing fuzz target; this sender test should concentrate on adapter-level contracts and boundary integration.

No test command in this document authorizes or requires GitHub Actions or any workflow execution.

## 14. Acceptance matrix

The test is complete only when the following evidence exists:

| ID | Acceptance requirement | Expected evidence |
|---|---|---|
| SND-001 | Valid event sends once | One transport call and successful decode |
| SND-002 | Complete metadata mapping | Every mapped field compared |
| SND-003 | Payload preserved | Byte-for-byte comparison |
| SND-004 | Stable identity | EventId and sequence unchanged |
| SND-005 | Reliable frame semantics | Named retry flag and expected frame sequence |
| SND-006 | Canonical codecs used | Public frame/envelope decoders accept output |
| SND-007 | Destination delegated | Exact peer/topic observed at Node boundary |
| SND-008 | Security delegated | Authentication, authorization and protection calls observed |
| SND-009 | Security rejection fails closed | No transport call after rejection |
| SND-010 | Invalid input rejected | No frame sent |
| SND-011 | Size limits enforced | Exact-boundary and over-boundary cases |
| SND-012 | No silent truncation | Full input preserved or complete rejection |
| SND-013 | Cancellation honored | Pre-entry and in-flight cases |
| SND-014 | Deadline honored | Expired and transport deadline cases |
| SND-015 | Legacy transport caveat represented | No false hard-cancellation claim |
| SND-016 | Transport failure surfaced | False result and useful diagnostic |
| SND-017 | Ambiguous outcome handled safely | No ACK; stable identity on retry |
| SND-018 | Source immutability | Full before/after comparison |
| SND-019 | Proof privacy | No proof material in diagnostics |
| SND-020 | Concurrent isolation | No cross-event contamination |
| SND-021 | Lifetime safety | No post-return access to caller buffers |
| SND-022 | Release assertions active | CMake keeps assertions enabled |
| SND-023 | CTest registration | Exact test name is discoverable |
| SND-024 | Sanitizer compatibility | Supported profiles complete without findings |

A round-trip happy-path assertion is necessary but not sufficient. Every acceptance row must have an identifiable test case or an explicitly documented dependency on a neighboring integration suite.

## 15. Non-goals and prohibited claims

This test must not:

- implement a second envelope or frame codec;
- duplicate Node's security, replay or peer-state algorithms;
- test real cryptographic strength with a permissive fake provider;
- start a background retry worker;
- append, compact or acknowledge a durable Outbox record;
- simulate remote business processing as if it were part of the sender;
- claim exactly-once delivery or exactly-once business effects;
- interpret a successful local transport write as a processing ACK;
- claim that the legacy transport fallback can interrupt a blocking write;
- rely on nondeterministic sleeps, live network access or developer machine state;
- assert private implementation details that are not observable API contracts.

## 16. Related source-of-truth files

The implementation and tests must remain consistent with these contracts:

- `include/GPlatform/Events/Distributed/DistributedOutboxSender.hpp` — public overloads and one-attempt adapter behavior.
- `include/GPlatform/Events/Distributed/DistributedOutboxSender.hpp.md` — normative sender contract, mapping, cancellation, security, size bounds and acceptance requirements.
- `include/GPlatform/Events/Distributed/DistributedEventEnvelope.hpp` — canonical logical envelope and codec.
- `include/GPlatform/Events/Distributed/DistributedEventProtocol.hpp` and `src/Distributed/DistributedEventProtocol.cpp` — frame structure and codec.
- `include/GPlatform/Events/Distributed/DistributedEventNode.hpp` — Node send/security/sequence boundary.
- `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` — transport contract and legacy cancellation fallback.
- `include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp` — provider interface.
- `include/GPlatform/Events/EventOutbox.hpp` and `src/EventOutbox.cpp` — durable outgoing event and acknowledgement ownership.
- `include/GPlatform/Events/DistributedOutboxRetryWorker.hpp` and `src/DistributedOutboxRetryWorker.cpp` — retry orchestration and cancellation lifecycle.
- `tests/DistributedOutboxRetryWorkerTests.cpp` — worker retry, shutdown and restart behavior.
- `tests/DistributedEventTests.cpp`, `tests/DistributedReliabilityTests.cpp` and `tests/DistributedProcessIntegrationTests.cpp` — neighboring distributed integration coverage.
- `tests/CMakeLists.txt` and the EventBus `CMakeLists.txt` — target, CTest and sanitizer registration.
- `DISTRIBUTED_TRANSPORT.md` and `SECURITY.md` — deployment and security boundaries.

If any source contract changes, update this specification and the relevant tests in the same change. A README is not evidence of implementation; every claimed guarantee must be backed by executable assertions or explicitly assigned to the owning integration suite.

## 17. Final engineering rule

`DistributedOutboxSenderTests.cpp` must prove that the sender performs exactly one bounded, correctly encoded, security-delegated transport attempt for one immutable Outbox event. It must prove what the sender can know, reject what it cannot safely send, preserve the identity needed for redelivery, and never confuse local send completion with remote durable processing or acknowledgement.
