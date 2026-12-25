# DistributedOutboxSender.hpp — Normative Distributed Outbox Sending Contract

> **Document type:** Normative public-API, serialization, transport-boundary, reliability, security, and failure-handling specification  
> **Product:** GPlatform  
> **Level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Public header:** `include/GPlatform/Events/Distributed/DistributedOutboxSender.hpp`  
> **Primary API:** `GPlatform::Events::Distributed::SendOutboxEvent`  
> **Implementation form:** Header-only inline adapter  
> **Primary test:** `tests/DistributedOutboxSenderTests.cpp`  
> **Related coordinator:** `DistributedOutboxRetryWorker.hpp`  
> **Durable owner:** `EventOutbox.hpp`  
> **Language baseline:** C++20

This document defines the production contract that `DistributedOutboxSender.hpp` must satisfy. It describes the intended architecture, invariants, observable behavior, and integration requirements, not merely the behavior of one repository snapshot. A requirement in this document is a target to implement and verify; it is not evidence that the current implementation already conforms.

---

## 1. Purpose and architectural position

`DistributedOutboxSender.hpp` is the narrow, synchronous adapter between one durable outgoing `OutboxEvent` and the distributed EventBus node. It converts the persisted logical event into the transport-independent distributed envelope, encodes that envelope into the distributed frame format, and delegates authenticated, bounded transmission to an already-configured `Distributed::Node`.

Its job is to send one attempt. It does not own scheduling, persistence, retry policy, remote processing, acknowledgement, or the lifecycle of the node.

The sender is deliberately stateless: it must not retain an event after the call, maintain its own queue, create a background thread, open a socket, create a node, or invent an event identity. Durable retry and repeated invocation belong to `DistributedOutboxRetryWorker`; durable event state belongs to `EventOutbox`.

### 1.1 Position in the end-to-end path

```text
Producer / transactional publication boundary
                 |
                 v
        EventOutbox::Append
                 |
                 v
       Durable pending OutboxEvent
                 |
                 v
   DistributedOutboxRetryWorker
       | policy / attempt state
       | cancellation / deadline
       v
       SendOutboxEvent  <--- this header
       | validate source record
       | map OutboxEvent -> EventEnvelope
       | encode envelope
       | encode reliable frame
       v
       Distributed::Node::Send
       | peer/topic validation
       | outbound authentication / authorization
       | frame validation and replay/sequence policy
       | protected-frame construction
       | durable outbound sequence reservation
       | bounded transport write
       v
        Remote distributed node
                 |
                 v
       envelope validation / dispatch
                 |
                 v
      durable consumer processing boundary
                 |
                 v
       authoritative application ACK
                 |
                 v
          EventOutbox::Acknowledge
```

A successful return from `SendOutboxEvent` is a local sender/transport result only. It is not proof that the remote process received, decoded, authorized, dispatched, or durably processed the event. The event remains pending until the authoritative acknowledgement path validates the remote processing acknowledgement and durably acknowledges the original Outbox identity.

### 1.2 Responsibilities owned here

The sender owns:

- validating the minimum identity and routing prerequisites required to form a distributed delivery;
- preserving the logical event identity and all defined event metadata;
- mapping the Outbox representation into the canonical distributed envelope;
- applying the configured envelope and frame size bound;
- encoding exactly one complete envelope and exactly one reliable frame;
- selecting the documented reliable-retry frame flag for this Outbox path;
- forwarding the caller-supplied proof, frame, cancellation token, and absolute deadline to the existing node;
- returning a truthful success/failure result and a bounded, non-secret diagnostic.

### 1.3 Responsibilities explicitly outside this header

It must not own or duplicate:

- durable event admission, journal replay, retry counters, retry scheduling, expiry, retention, or compaction;
- retry budget, exponential backoff, jitter, polling, worker threads, or shutdown coordination;
- network discovery, socket creation, connection pools, reconnection, or transport lifecycle;
- peer credentials, proof generation, key storage, cryptographic policy, or authorization policy;
- event schema registration, payload interpretation, application routing, business logic, or consumer execution;
- application ACK creation, ACK validation, remote processing state, or Outbox acknowledgement;
- dead-letter/quarantine storage or administrative redrive;
- global event ordering, cross-peer ordering, or a guarantee of exactly-once side effects.

The sender must not depend on Levels 2–10 or on project, asset, scene, editor, rendering, or application-specific types. Its dependencies remain within Level 1 EventBus and the C++20 standard library.

## 2. Public API contract

The public namespace is `GPlatform::Events::Distributed`. The header exposes two inline overloads of the same free function:

```cpp
bool SendOutboxEvent(
    Node& node,
    const OutboxEvent& event,
    std::span<const std::byte> proof,
    std::string& error,
    std::size_t maxFrameBytes = 1024u * 1024u);

bool SendOutboxEvent(
    Node& node,
    const OutboxEvent& event,
    std::span<const std::byte> proof,
    std::string& error,
    std::stop_token stop,
    std::chrono::steady_clock::time_point deadline,
    std::size_t maxFrameBytes = 1024u * 1024u);
```

### 2.1 Basic overload

The basic overload is a compatibility/convenience entry point. It delegates to the cancellation-aware overload using an empty stop token and an effectively unbounded steady-clock deadline.

New retry-worker integrations should use the cancellation-aware overload through the worker's `Sender` callback. The convenience overload must not be presented as providing a caller-controlled timeout or cancellation guarantee.

### 2.2 Cancellation-aware overload

The cancellation-aware overload is the authoritative implementation path. It receives:

- a reference to an already-constructed `Node`, whose lifetime must cover the complete call;
- a const `OutboxEvent`, which must remain unchanged;
- a proof byte span whose backing storage must remain valid and unchanged for the complete call;
- an error output string;
- a cooperative stop token;
- an absolute `steady_clock` deadline;
- a positive maximum complete-frame size.

The sender must not retain any reference, span, pointer, or view beyond the call. It must not mutate the source event or the proof buffer.

The deadline is absolute and monotonic. It must not be serialized, converted to Unix time, or compared with wall-clock timestamps. Persisted Outbox scheduling timestamps use Unix milliseconds and are a separate clock domain.

### 2.3 Return and error semantics

- Return `true` only when the configured `Node::Send` path reports successful transport completion within the supplied deadline and without observed cancellation.
- Return `false` for invalid input, cancellation, expired deadline, envelope encoding failure, frame encoding failure, node validation/security rejection, sequence reservation failure, transport failure, or an uncertain send outcome.
- Clear `error` on success.
- On failure, provide a useful bounded diagnostic that identifies the failing stage without embedding payload data, credentials, proofs, cryptographic material, or unrestricted peer-controlled text.
- Never throw an exception as part of the normal error-reporting contract. Allocation failures and other exceptional conditions must be handled according to the repository's exception policy; if they can escape, that behavior must be explicit and tested rather than silently claimed to be non-throwing.

A false result does not necessarily prove that no bytes reached the remote peer. If the transport reports failure after a partial write, connection loss, or deadline expiry, the remote outcome may be unknown. The retry path must preserve the original event identity and assume redelivery may be necessary.

## 3. Source event validation

Before encoding, the sender must reject an event that cannot be routed or identified safely.

At minimum, the contract requires:

- `node.Valid()` must be true;
- `destinationPeer` and `destinationTopic` must be non-empty;
- `EventId` must be non-zero;
- `sequence` must be non-zero;
- `schemaVersion` must be non-zero;
- `type` must be non-empty;
- event priority and classification must be within the EventBus-defined ranges;
- all event fields must satisfy the envelope's field-size, encoding, and aggregate-size limits;
- the complete envelope and resulting frame must fit within `maxFrameBytes`;
- the stop token must not already be requested and the deadline must not already have expired.

The sender must not silently repair invalid identity, synthesize a sequence, replace an empty destination, truncate metadata, discard optional fields to fit, or change payload bytes. Invalid input is a failed attempt and must be observable as such.

Validation must be consistent with the canonical `DistributedEventEnvelope` codec and `DistributedEventConfig` limits. The sender must not create a second, divergent set of string or payload limits.

## 4. Exact Outbox-to-envelope mapping

The mapping is semantic, not best-effort. The sender must preserve every field whose meaning is defined by the source Outbox contract.

| `OutboxEvent` field | `EventEnvelope` field / requirement |
|---|---|
| `id` | `id`, unchanged |
| `sequence` | `sequence`, unchanged |
| `schemaVersion` | `schemaVersion`, unchanged |
| `correlationId`, `causationId` | Same fields, unchanged |
| `createdAtUnixMs`, `publishedAtUnixMs` | Same timestamps, unchanged |
| `traceFlags`, `traceIdHex`, `spanId`, `parentSpanId` | Same tracing context, unchanged |
| `priority`, `classification` | Same delivery and classification metadata |
| `type`, `source`, `producerId` | Same event identity/provenance fields |
| `tenantId`, `workspaceId`, `projectId` | Same scope metadata |
| `channel`, `partitionKey` | Same logical routing/partition metadata |
| `idempotencyKey` | Same application idempotency metadata |
| `payload` | Exact byte-for-byte payload |
| `destinationPeer`, `destinationTopic` | Used as the Node peer and topic arguments; they are not substituted for envelope fields |

The sender must preserve the original logical event ID and sequence across every retry. It must not use the current time, retry count, transport sequence, or a newly generated random value as a replacement identity.

The following are Outbox delivery bookkeeping and must not be smuggled into the logical envelope unless a separately versioned envelope contract explicitly adds them: `retryAttempts`, `lastAttemptAtUnixMs`, `ackDeadlineUnixMs`, `nextAttemptAtUnixMs`, and `lastError`.

The payload is opaque. This sender must not deserialize it, inspect application-specific fields, rewrite it, compress it implicitly, or apply business transformations.

## 5. Envelope and frame construction

The canonical pipeline is:

1. Construct one `EventEnvelope` from the immutable Outbox event.
2. Encode it with `EncodeEventEnvelope`, using the same complete-message bound supplied to the sender.
3. Check cancellation and the deadline after envelope encoding.
4. Construct a `FrameHeader` whose sequence equals the Outbox event's stable sequence.
5. Set the documented reliable-retry flag for this Outbox delivery path.
6. Encode one complete frame with `EncodeFrame`, enforcing the same maximum complete-frame bound.
7. Check cancellation/deadline before delegating to the node.
8. Call `Node::Send(destinationPeer, destinationTopic, proof, frame, error, stop, deadline)`.

### 5.1 Reliable retry flag

The Outbox sender's frame must be marked as an explicit retry-capable/reliable delivery according to the frame protocol's documented flag registry. The currently integrated path uses flag value `0x02`; the contract must refer to the named semantic constant once the protocol publishes one.

This flag allows the same sequence to be retransmitted under the Node's same-peer/same-topic retry rules. It is not an acknowledgement, a duplicate-processing guarantee, or permission to send an older event out of order. Unknown or reserved flags must be rejected by the protocol/Node boundary.

The sender must not invent a meaning for other flag bits. Frame flags belong to `DistributedEventProtocol`, not to Outbox policy.

### 5.2 Distinct identity and sequence domains

The following values are not interchangeable:

- `EventId`: identity of the logical event;
- `OutboxEvent::sequence`: stable event/stream ordering metadata supplied by the owning publication path;
- `FrameHeader::sequence`: transport sequence used by the peer/topic replay and retry policy;
- journal record sequence: physical ordering within the durable journal;
- retry attempt count: number of local send attempts.

The current Outbox sender deliberately places the event sequence in the frame sequence. This mapping is an integration contract and must be tested. It does not establish a universal total order across peers, topics, partitions, or independent producers.

## 6. Node and transport boundary

`Node` is the owner of distributed peer/topic policy and transport interaction. The sender must delegate to the supplied Node and must not bypass it by invoking `Transport` directly.

The Node is responsible for:

- validating the node configuration and destination bounds;
- serializing outbound sends through its send gate;
- authenticating the outbound peer/proof according to the configured security provider;
- authorizing the peer/topic pair;
- validating the encoded frame and supported flags;
- enforcing per-peer/per-topic sequence and retry rules;
- applying the configured protected-frame operation;
- enforcing the protected-frame size bound;
- durably reserving the outbound sequence through `PeerStateStore` when configured;
- invoking the configured transport with the same stop token and deadline;
- updating in-memory send sequence state only after successful transport completion.

The sender must not treat frame CRC as authentication. The frame checksum detects accidental corruption under the protocol's checksum contract; it is not a cryptographic integrity tag, proof of sender identity, authorization decision, or replay defense.

### 6.1 Sequence reservation and ambiguous transport results

The Node may durably reserve the outbound sequence before the transport write. Therefore, a transport failure can occur after the sequence has been reserved. A subsequent retry must use the same logical event sequence and the explicit retry flag so the Node can recognize the attempt as a retry of that sequence.

The sender must never respond to an uncertain failure by inventing a larger sequence for the same logical event. That would turn one logical event into a different transport-order position and could violate receiver replay and deduplication semantics.

A successful transport write updates only local send state. It does not advance the remote consumer's durable processing watermark.

### 6.2 Transport compatibility caveat

The preferred transport implementation must interrupt an in-flight send when cancellation is requested and enforce the absolute deadline. A legacy transport implementation that only implements the older blocking `Send(frame, error)` operation can only be checked before and after that call. It cannot guarantee prompt cancellation or a hard upper bound on send duration.

The sender and its documentation must not claim stronger cancellation guarantees than the concrete Node, security provider, and Transport implementation provide.

## 7. Reliability and acknowledgement semantics

The supported end-to-end reliability model is **durable at-least-once delivery**, conditional on durable Outbox storage, a functioning retry coordinator, an authoritative acknowledgement path, and receiver-side idempotency/deduplication.

The sender itself guarantees neither at-least-once delivery nor eventual delivery. It performs one attempt. The larger system obtains at-least-once behavior by retaining the Outbox record after any non-authoritative outcome and retrying with the same event identity.

### 7.1 What success means

A successful return means only that the configured Node/Transport path completed its documented local send operation. It does not mean:

- the remote peer has durably received the frame;
- the remote peer has accepted the event schema;
- the remote consumer has run;
- the consumer's business transaction has committed;
- a processing acknowledgement has been generated or received;
- the Outbox record may be deleted or acknowledged.

### 7.2 Authoritative acknowledgement

Only the distributed acknowledgement integration may decide that an event has crossed the remote processing boundary. It must validate at least the authenticated peer, destination/topic, event identity, and the relevant sequence/consumer scope before acknowledging the matching Outbox record.

The acknowledgement must be durable in `EventOutbox` before the pending event is considered complete. The sender must never call `EventOutbox::Acknowledge`, and a retry worker must never infer acknowledgement from the sender's boolean result.

A lost acknowledgement, process crash, timeout after remote acceptance, or uncertain transport result may cause a duplicate send. The receiver must deduplicate by stable event identity in the correct consumer/partition scope and commit its deduplication state atomically with the business effect when exactly-once effects are required.

### 7.3 No unconditional exactly-once claim

Neither the event ID, idempotency key, frame sequence, transport checksum, nor successful socket write establishes exactly-once processing. Exactly-once business effects require an explicit transaction boundary, durable receiver deduplication, and an acknowledgement protocol whose commit semantics are proven together.

## 8. Cancellation, deadlines, and bounded work

The cancellation-aware overload must treat cancellation and deadline expiry as first-class failure outcomes.

Required checkpoints:

- before inspecting/encoding the event;
- before expensive envelope/frame work where practical;
- immediately after envelope encoding;
- immediately before frame encoding or node delegation;
- before security work and transport write, as enforced by Node;
- throughout any blocking operation whose dependency supports cooperative interruption.

The sender must pass the original stop token and absolute deadline unchanged to `Node::Send`. It must not replace the caller's token with a fresh token, extend the deadline, reset the clock, or silently retry inside the call.

Encoding is synchronous and may not be interruptible in the middle of a single codec invocation. The contract must therefore require size bounds that make encoding work finite and predictable, plus cancellation checks immediately before and after encoding. If strict hard real-time cancellation during encoding becomes necessary, it requires a separately designed incremental/cancellable codec, not an undocumented promise.

If the stop token is requested or the deadline is reached at any point before confirmed transport completion, the sender returns false. A failure diagnostic should distinguish cancellation, deadline expiry, validation/encoding failure, security rejection, sequence-state failure, and transport failure without exposing secrets.

## 9. Security and privacy requirements

The proof is caller-supplied authentication material. This header does not generate it, persist it, refresh it, or define its cryptographic format. The caller must supply proof material valid for the intended peer and attempt, and its lifetime must cover the call.

The sender must:

- pass proof only to the configured Node/security boundary;
- never log, stringify, copy into event metadata, persist, or include proof bytes in an error;
- avoid retaining proof memory after return;
- preserve the intended destination peer and topic exactly;
- rely on Node's configured authentication and authorization path;
- rely on the configured security provider to protect the complete frame, including security-relevant header context;
- reject oversized input before unbounded allocation;
- keep diagnostics bounded and free of payload contents, keys, credentials, tokens, and proof material.

A non-empty proof span alone is not proof of authenticity. The configured provider must validate it cryptographically and bind it to the expected peer and protocol context. If authentication is required by Node configuration, missing security dependencies must cause the send to fail closed.

Event metadata such as tenant, workspace, project, channel, and classification is untrusted remote input after receipt. The sender must preserve it, but authorization of those values belongs to the receiving application boundary. A sender must not assume that placing an allowed tenant/project string in an envelope grants access.

## 10. Resource bounds and defensive behavior

The maximum frame size applies to the complete encoded frame, not only to the payload. The envelope metadata, frame header, and protected-frame overhead must all fit within the applicable configured limits.

The sender must:

- reject zero or otherwise invalid maximum sizes;
- enforce the codec's per-field and aggregate metadata bounds;
- avoid integer overflow when calculating encoded lengths;
- avoid narrowing conversions before verifying representability;
- reject rather than truncate;
- avoid publishing a partial frame as a successful output;
- avoid unbounded diagnostic strings;
- avoid retaining large temporary buffers after the call;
- avoid a second full-size copy where the codec/API can safely avoid it without weakening ownership guarantees.

The default maximum of 1 MiB is a convenience default, not a universal protocol maximum. The configured Node may impose its own bound. The sender's bound must not exceed the Node's accepted bound, and the effective bound is the strictest limit across envelope codec, frame codec, protected frame, and transport.

## 11. Error taxonomy and operational observability

Failures should be distinguishable at the stage where they occur. The sender's string error is a compact diagnostic, not a metrics system or a machine-readable error taxonomy.

Recommended failure categories:

| Category | Examples | Required behavior |
|---|---|---|
| Cancellation | Stop requested before or during the attempt | Return false; retain event for retry/recovery |
| Deadline | Deadline expired during validation, encoding, security, or transport | Return false; treat remote outcome as potentially uncertain if transport began |
| Invalid source event | Missing ID, sequence, peer, topic, or event type | Return false; do not invoke transport |
| Envelope encoding | Invalid metadata, unsupported schema representation, envelope too large | Return false; do not invoke transport |
| Frame encoding | Invalid frame sequence/flags or frame exceeds bound | Return false; do not invoke transport |
| Node/security | Invalid node, failed authentication, denied topic, invalid frame, peer-state limit | Return false; do not bypass security or replay policy |
| Sequence persistence | Durable outbound sequence reservation failed | Return false; do not claim a send |
| Transport | Rejected write, connection loss, partial write, timeout, or unknown completion | Return false; preserve event identity for retry |
| Internal exception | Allocation or unexpected dependency exception | Follow the documented exception policy; never convert an unknown outcome into success |

The retry worker owns aggregate counters and latency snapshots. The sender must not create global counters or duplicate worker metrics. Diagnostics must be suitable for controlled logs, but callers must still sanitize or classify them according to the platform logging policy.

The sender should not log at a high-volume level on every retry. The retry coordinator and operational diagnostics own rate limiting, aggregation, and escalation.

## 12. Concurrency and lifetime

The sender is synchronous and has no internal mutable state. Concurrent calls may be made only when the referenced Node, proof buffers, source events, security provider, and transport are valid for the relevant concurrent usage.

The current Node serializes outbound sends with its send gate. The sender must not add a second global mutex or assume that multiple calls to the same Node can bypass Node's sequence policy.

Rules:

- the caller owns the Node and must keep it alive until the call returns;
- the caller owns the event and proof backing memory for the complete call;
- the sender must not retain borrowed data;
- the sender must not invoke application callbacks;
- the sender must not call back into EventOutbox or the retry worker;
- the sender must not hold a lock while calling unrelated application code;
- any shared security/transport implementation must document its own thread-safety and cancellation guarantees.

The retry worker's sender-lifetime owner must keep the complete object graph captured by the callback alive until the worker has stopped and joined. A non-null lifetime token that does not own the captured dependencies is insufficient.

## 13. Integration with EventOutbox and DistributedOutboxRetryWorker

The sender is invoked by `DistributedOutboxRetryWorker`, which owns:

- querying pending Outbox records;
- selecting records eligible for another attempt;
- sorting/selection policy and polling;
- validating and applying `EventRetryPolicy`;
- durably recording an attempt before calling the sender;
- constructing an absolute steady-clock attempt deadline;
- propagating cancellation;
- persisting retry state after a failed or uncertain send;
- handling exhausted retry budgets and invoking the terminal quarantine callback;
- exposing retry and storage metrics;
- deterministic worker shutdown.

The sender must be a thin adapter suitable for injection as the worker's cancellation-aware `Sender` callback. A typical integration has the following shape:

```cpp
DistributedOutboxRetryWorker::Sender sender =
    [&node, proofProvider](const OutboxEvent& event,
                           std::string& error,
                           std::stop_token stop,
                           std::chrono::steady_clock::time_point deadline) {
        const auto proof = proofProvider->ProofFor(event.destinationPeer);
        return Distributed::SendOutboxEvent(
            node, event, proof, error, stop, deadline);
    };
```

This is illustrative only. A production integration must define the proof provider's ownership, proof freshness, credential rotation, and thread-safety. It must not capture a stack-owned Node or proof provider whose lifetime ends before the worker.

The worker records the attempt durably before invoking the sender. If that persistence transition fails, it must not invoke the sender. If the sender returns false, the worker persists a retry schedule and keeps the event pending. If the sender returns true, the worker increments its local-send metric but still leaves the event pending until the authoritative ACK handler calls `EventOutbox::Acknowledge`.

The sender must not duplicate any of these worker responsibilities.

## 14. Lifecycle and shutdown

There is no sender-specific start/stop lifecycle. The sender must not spawn threads or retain resources beyond the call. The Node/Transport lifecycle is owned by the host and distributed integration.

The host must stop retry workers before destroying the Node, security provider, transport, proof provider, Outbox, or any dependency captured by the sender. Cancellation must propagate to an in-flight send. If the concrete transport uses a legacy blocking operation, shutdown may remain blocked until that operation returns; this limitation must be documented and surfaced rather than hidden.

The sender must not call `Node::Stop` or `Transport::Close` as a side effect of an ordinary send failure. Closing shared transport is a lifecycle decision owned by the host.

## 15. Compatibility and evolution

The header is a public C++20 include and must remain self-contained. It may include only the EventBus contracts and standard-library facilities required by its public signatures.

Changes to the following are compatibility-sensitive:

- namespace and function name;
- overload parameter order and types;
- default frame-size behavior;
- event-to-envelope field mapping;
- reliable retry flag semantics;
- maximum frame interpretation;
- cancellation/deadline propagation;
- error and exception behavior.

Any incompatible wire or flag change requires a separately versioned protocol decision and compatibility tests. Do not silently change the meaning of an existing flag, sequence field, envelope field, or maximum-size parameter.

The sender must not become a public class merely to hold transient local variables. A stateful sender abstraction would require a concrete ownership/lifecycle need and a separate API design.

## 16. Required verification and test matrix

The primary test is `tests/DistributedOutboxSenderTests.cpp`. It must verify the sender's contract through a capturing transport and deterministic test security provider, without depending on live network services.

At minimum, tests must cover:

### 16.1 Mapping and successful frame construction

- all Outbox fields are mapped to the correct envelope fields;
- event ID, event sequence, schema version, correlation/causation, timestamps, trace context, scope, routing metadata, priority, classification, and payload are preserved;
- destination peer/topic are passed unchanged to Node;
- the frame carries the expected sequence and the documented reliable retry flag;
- decoding the produced frame and envelope yields the original logical event values;
- output contains exactly one complete frame.

### 16.2 Invalid input and bounds

- invalid Node;
- zero EventId;
- zero sequence;
- empty destination peer or topic;
- invalid schema version or empty event type;
- invalid priority/classification;
- empty or invalid proof when the configured security policy requires it;
- zero, too-small, and over-configured maximum frame sizes;
- oversized metadata, payload, envelope, complete frame, and protected frame;
- integer/length overflow boundaries;
- rejection without transport invocation;
- no silent truncation or payload mutation.

### 16.3 Cancellation and deadlines

- stop already requested before entry;
- deadline already expired before entry;
- cancellation after envelope encoding but before frame/node send;
- deadline expiry while waiting for Node's send gate;
- cancellation before protection;
- cancellation during a cooperative transport write;
- deadline expiry during a cooperative transport write;
- legacy blocking transport limitation is explicitly tested/documented;
- false result after cancellation never becomes an Outbox ACK.

### 16.4 Security and transport behavior

- outbound authentication failure;
- topic authorization failure;
- frame protection failure;
- protected frame over the configured bound;
- durable outbound sequence reservation failure;
- transport rejection;
- transport exception if exceptions are part of the supported dependency model;
- no proof, key, credential, or payload leakage in diagnostics;
- no transport call after an earlier validation/security failure.

### 16.5 Retry and failure recovery integration

These belong primarily to `DistributedOutboxRetryWorkerTests.cpp` and distributed integration tests, but must verify the sender's role in the complete path:

- retry preserves event ID, sequence, and immutable envelope fields;
- local send success does not remove the Outbox event;
- timeout/uncertain send remains pending;
- a retry uses the same sequence and the explicit retry flag;
- process restart recovers the pending event and its retry metadata;
- only a validated authoritative ACK removes the pending event;
- duplicate remote processing is prevented at the receiver's durable idempotency boundary;
- exhausted retry quarantine is durable before Outbox acknowledgement;
- worker shutdown propagates cancellation and preserves dependency lifetime.

### 16.6 Build and API checks

- direct include from an independent C++20 translation unit;
- build with the EventBus production target;
- test target registration in EventBus CMake;
- warning-clean build under the repository's supported warning profile;
- AddressSanitizer and UndefinedBehaviorSanitizer coverage where supported;
- ThreadSanitizer coverage for the surrounding Node/worker integration where supported;
- no accidental dependency on Level 2–10 targets;
- installed-header/package consumer can include the public header.

A passing round-trip test alone is insufficient. The test suite must also prove rejection paths, size boundaries, security delegation, cancellation, and the distinction between local send completion and remote processing acknowledgement.

## 17. Acceptance criteria

The component is ready for production use only when all of the following are true:

1. It remains a small, stateless, synchronous adapter.
2. It validates the minimum event identity and destination prerequisites before transport work.
3. It preserves the complete immutable event contract without truncation or semantic rewriting.
4. It uses the canonical envelope and frame codecs.
5. It uses the documented retry flag and stable event sequence.
6. It delegates all peer security, sequence persistence, and transport I/O to the configured Node.
7. It propagates cancellation and the absolute monotonic deadline unchanged.
8. It applies a complete-frame size bound across encoding and protection.
9. It reports failures without leaking sensitive material.
10. It never acknowledges, deletes, or mutates the durable Outbox record.
11. It makes no claim that local send success means remote processing success.
12. It is covered by deterministic unit tests and integrated retry/recovery tests.
13. It compiles as a standalone public C++20 header and is installed with the EventBus package.
14. Its implementation and tests demonstrate the documented guarantees; documentation alone is not accepted as proof.

## 18. Ownership summary

| Concern | Owner |
|---|---|
| Durable outgoing event and retry metadata | `EventOutbox` |
| Retry policy, attempt scheduling, polling and cancellation lifecycle | `DistributedOutboxRetryWorker` |
| Outbox-to-envelope mapping and one-attempt frame construction | `DistributedOutboxSender.hpp` |
| Envelope fields and envelope codec | `DistributedEventEnvelope.hpp` |
| Frame layout, flags, sequence field and frame codec | `DistributedEventProtocol.hpp/.cpp` |
| Peer/topic validation, authentication/authorization orchestration, replay checks and send coordination | `DistributedEventNode.hpp` |
| Cryptographic proof validation and protected-frame operations | `DistributedEventSecurity.hpp` and configured provider |
| Byte transfer and transport lifecycle | `DistributedEventTransport.hpp` and transport implementation |
| Durable peer/topic sequence and processed-event state | `PeerStateStore.hpp` |
| Remote business processing and idempotency | Receiving application / consumer |
| Processing acknowledgement validation and Outbox ACK | Distributed acknowledgement integration |
| Terminal quarantine | `EventDeadLetterStore` or the explicitly configured durable terminal owner |

**Final contract:** `DistributedOutboxSender.hpp` converts one already-durable logical event into one bounded, authenticated, retry-capable distributed transport attempt. It preserves identity, delegates trust and I/O to the configured Node, honors cooperative cancellation/deadlines, and reports only what it can actually know. Durable retry, remote processing, acknowledgement, and business effects remain with their explicit owners.
