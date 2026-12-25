# DistributedEventNode Public Contract

> **Document type:** Normative API and architecture specification  
> **Public compatibility header:** `include/GPlatform/Events/DistributedEventNode.hpp`  
> **Canonical implementation header:** `include/GPlatform/Events/Distributed/DistributedEventNode.hpp`  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Namespace:** `GPlatform::Events::Distributed`  
> **Primary public type:** `GPlatform::Events::Distributed::Node`

## 1. Purpose and authority

`DistributedEventNode.hpp` is the stable, top-level include entry point for the distributed-event node contract. It must remain a small compatibility/publication header that forwards to the canonical distributed implementation. It must not define a second `Node`, duplicate transport/security state, or introduce a parallel distributed-event API.

The canonical `Distributed/DistributedEventNode.hpp` owns the `Node` declaration and its coordination behavior. This document specifies the behavior that the public contract is expected to guarantee, including requirements that go beyond any particular implementation snapshot. A statement in this specification is not proof that the corresponding behavior has already been implemented or verified.

The node is the boundary between the local EventBus/application and a configured remote peer transport. It coordinates:

- outbound and inbound frame exchange;
- peer/topic identity and authorization decisions;
- frame protection and integrity validation;
- protocol validation and bounded resource use;
- per-peer, per-topic sequence/replay state;
- durable receive progress and application processing commits;
- cancellation, deadlines, shutdown and failure reporting.

It is not a message broker, a TCP listener, a cluster membership service, an event-schema registry, or a replacement for the local EventBus.

## 2. Ownership and dependency boundaries

The node belongs exclusively to Level 1 EventBus. It may depend on the distributed protocol, configuration, transport, security-provider and peer-state-store contracts owned by EventBus. It may use the EventBus event identity contract where the processed-event commit API requires it.

The node must not depend on Level 2 project/asset services, Level 3 scene/world services, Level 6 game-runtime services, Level 10 Studio/UI code, or application-specific domain models. Higher levels may consume the node through the EventBus public contract; Level 1 must not call upward into those levels.

Responsibilities must remain singular:

| Concern | Authoritative owner | Node's responsibility |
|---|---|---|
| Event identity | EventBus `EventId` contract | Carry/commit identity without redefining it |
| Event schema and payload serialization | EventBus schema/serializer contracts and caller | Transport opaque, already-encoded payload bytes |
| Frame format and validation | Distributed protocol | Encode/decode and enforce protocol limits through its contract |
| Network I/O | Injected `Transport` | Coordinate calls; never own an unrelated socket implementation |
| Authentication, authorization and cryptographic protection | Injected `SecurityProvider` | Enforce provider decisions before accepting or sending data |
| Durable peer cursors and deduplication | Injected `PeerStateStore` | Coordinate durable sequence and processing commits |
| Local event dispatch | EventBus | Hand validated data to the established distributed EventBus integration path |
| TCP listening and accepted-session lifecycle | Separate ingress service | Do not imply listener/server behavior from a client transport |

Dependencies are injected. The node must not silently construct global transports, global security providers, hidden registries, or process-wide mutable state.

## 3. Public surface and compatibility

The compatibility header must:

1. Be self-contained as a forwarding include and contain no duplicate type declarations.
2. Preserve the established include spelling for existing consumers.
3. Forward to the canonical implementation header using a stable repository-relative include.
4. Avoid adding unrelated transitive dependencies or implementation details.
5. Remain safe to include from multiple translation units.
6. Be covered by a compile-only public-header compatibility test.

The canonical public type is `Distributed::Node`. Its construction contract receives a validated configuration and explicit shared dependencies for transport and security, with optional durable peer state only where the selected operating mode permits it. Shared dependencies must outlive every operation using them. The API must document whether null dependencies are rejected at construction or reported by an explicit validation/factory result; it must not leave this behavior ambiguous.

The public API should remain narrow. New features should be introduced through cohesive owner-defined contracts rather than exposing internal maps, mutexes, sockets, journal records, or provider implementation details.

## 4. Configuration invariants

Configuration is validated before the node is allowed to perform I/O. At minimum, it must define:

- maximum complete frame size;
- maximum retained peer-state cardinality;
- operation timeout/deadline policy;
- whether authentication is mandatory;
- any protocol compatibility policy required by supported peers.

Validation must reject zero, negative, overflow-prone, internally inconsistent, or operationally unsafe values. Limits must be applied before allocation and before inserting new peer/topic state. Defaults must be conservative and documented, not silently interpreted as unlimited.

A configuration object is immutable for the lifetime of an active node, or changes must be applied through an explicit synchronized reconfiguration operation with defined effects on in-flight work. The implementation must not expose unsynchronized mutable configuration.

## 5. Peer and topic identity

Peer identity and topic are security-relevant routing inputs, not decorative labels.

- Both must be non-empty, bounded, and validated before state lookup, provider calls, or transport activity.
- The caller must obtain peer identity from trusted configuration or an authenticated application context. A remote self-asserted identity is not sufficient.
- Topic authorization must be evaluated for the specific peer and topic on every relevant operation, including retries.
- State keys must include every dimension that defines an independent sequence stream. At minimum, sequence cursors are scoped by peer and topic; processed-event deduplication is scoped by peer, partition and consumer as defined by the peer-state contract.
- Identity normalization, case sensitivity, encoding and comparison rules must be explicit and consistent across authorization, in-memory state and durable storage.
- State quotas must be enforced before accepting a previously unseen peer, topic or processing scope.

The node must not merge sequence streams belonging to different topics or consumers. It must not allow one peer's state to be confused with another peer's state.

## 6. Outbound send contract

A successful send means the configured transport accepted the complete protected frame according to its contract. It does **not** mean the remote application processed the event. Remote processing requires an explicit acknowledgement/commit protocol at the appropriate integration layer.

The outbound operation must follow this logical order:

1. Validate node readiness, peer, topic, frame size and operation parameters.
2. Acquire the outbound serialization/admission mechanism using a bounded wait that observes cancellation and deadline.
3. Authenticate the outbound peer context and authorize the topic.
4. Decode and validate the supplied frame, including protocol version, flags, sequence and declared payload bounds.
5. Compare the sequence against both in-memory and durable high-watermarks for the exact peer/topic stream. Permit a duplicate only when it is an explicitly supported retry of the same logical operation.
6. Enforce peer/topic quotas without unbounded temporary allocations.
7. Protect the frame through the configured provider. When authentication is required, absence of a provider or a provider unable to provide the required guarantees is a hard failure.
8. Re-check cancellation/deadline before irreversible work.
9. Durably reserve the outbound sequence before transport transmission whenever the durability contract promises that a sequence is never reused after restart.
10. Transmit the complete protected frame through the injected transport.
11. Publish the successful in-memory high-watermark only after the corresponding durable and transport steps have succeeded, according to the explicitly documented retry/recovery model.

Every failure must return a failure result and useful bounded diagnostic information. A failed send must never be reported as successful merely because a sequence was reserved or a socket connection was established.

The contract must explicitly address the crash window between durable sequence reservation and transport completion. A reservation that survives a failed write may create a gap; it must never cause unsafe sequence reuse. If exactly-once remote delivery is required, it must be implemented above this transport send contract with durable outbox identity, receiver deduplication and acknowledgement, not inferred from `Send` returning true.

## 7. Inbound receive contract

A successful receive means a frame has passed the node's configured transport, security, protocol and replay checks and its decoded payload is safe to hand to the caller. It does not, by itself, prove that application processing has been durably committed.

The inbound operation must:

1. Validate node readiness and bounded peer/topic identity before reading.
2. Serialize access to a transport receive stream unless the transport explicitly guarantees independent concurrent streams.
3. Read one complete bounded frame. Reject empty, truncated, oversized and malformed frames before exposing payload bytes.
4. Apply the configured authentication policy. A provider that authenticates inside the protected frame must verify that authentication during unprotection; otherwise the external proof must be validated before acceptance.
5. Authorize the peer/topic pair.
6. Unprotect/decrypt and authenticate the frame before parsing trusted protocol fields.
7. Validate protocol magic, supported version, flags, payload length, integrity/authentication result and all structural invariants.
8. Validate the sequence against the in-memory and durable receive cursor for that peer/topic. Reject stale, replayed and out-of-order frames unless an explicit protocol rule permits them.
9. Enforce peer/topic quotas before creating retained state.
10. Return payload bytes and the validated frame metadata only after every required check succeeds.

On failure, caller-visible payload and metadata must not contain partially decoded or unauthenticated data. The output contract must specify whether output buffers are cleared or left unchanged on failure; the implementation and tests must follow one rule consistently.

A received frame must not automatically advance the durable application-processing cursor. The application may crash after receive and before processing; in an at-least-once design, the frame must be eligible for redelivery after restart.

## 8. Processing commit and acknowledgement boundary

The node must distinguish three different facts:

- **Observed:** a frame was received and passed transport/protocol/security/replay validation.
- **Processed:** the application durably committed the corresponding event effect.
- **Acknowledged:** the sender has received a valid acknowledgement for that committed processing result.

These states must never be conflated.

The processing-commit operation must bind the authenticated peer, topic, partition, consumer, event identity and transport sequence into one durable state transition when the store supports an atomic combined operation. The operation must reject:

- a sequence that was never observed for the peer/topic;
- a sequence beyond the highest observed sequence;
- an empty or oversized identity;
- an invalid event identity or zero sequence;
- a conflicting reuse of an event identity with a different sequence;
- stale progress that would move a durable cursor backwards.

The durable store's result is authoritative. The node must not claim that processing was committed if the persistence operation failed, was interrupted, or returned an ambiguous result.

Where the API exposes a separate receive-sequence commit, its semantics must be explicitly documented: it is a lower-level cursor operation and must only be called after the application has durably committed processing. The preferred application-facing path is an atomic processed-event-plus-received-sequence commit to avoid a crash gap between deduplication and cursor advancement.

Acknowledgement encoding, validation, correlation and delivery are protocol responsibilities shared with the distributed EventBus integration. An acknowledgement must identify the event, sequence, peer, partition, consumer and outcome sufficiently to reject forged, stale, mismatched or cross-stream acknowledgements. A transport-level write is not an application acknowledgement.

## 9. Retry, duplicate and ordering semantics

The system must publish one coherent delivery guarantee. The expected baseline for durable distributed event processing is **at-least-once delivery with idempotent processing**, not an unsupported exactly-once claim.

- Event identity is stable across retry attempts. Attempt number, connection identity and transport metadata must not replace event identity.
- A retry must preserve the original logical event and sequence identity when the protocol requires it.
- Retry eligibility, maximum attempts, backoff, jitter, retry budget and terminal failure behavior belong to the outbox/retry owner, not an unbounded loop inside the node.
- A duplicate is accepted only when it is recognized by the durable deduplication contract and cannot repeat the committed application effect.
- Ordering is scoped and documented per peer/topic (and per partition/consumer where applicable); global ordering across peers or topics must not be implied.
- Reordering must be rejected or handled by an explicit bounded reorder policy. It must never silently advance a cursor past missing events.
- Lost acknowledgements, duplicate sends, process restart, partial writes and transport reconnection must have deterministic recovery behavior.

## 10. Security requirements

The node is a security boundary and must fail closed whenever the configured policy requires a guarantee that is unavailable.

Required properties:

- Authentication of the remote peer, not merely trust in a caller-provided string.
- Authorization for each peer/topic operation.
- Integrity and authenticity of protected frames.
- Confidentiality when required by the deployment policy.
- Replay resistance through authenticated sequence state and durable replay protection.
- Bounded frame and identity sizes before allocation.
- No downgrade from required authentication to unauthenticated operation after provider or network failure.
- No logging of proofs, keys, decrypted payloads, raw credentials or sensitive event content.
- Constant-time cryptographic comparison and nonce/key lifecycle are responsibilities of the concrete cryptographic provider.
- Key rotation, revocation, trust-root changes and provider failure must have explicit operational behavior.

The node must not invent its own cryptographic primitives. It delegates cryptography to a reviewed `SecurityProvider`. The provider's contract must clearly distinguish authentication, authorization, frame protection, frame verification and unprotection/decryption. A compatibility default that copies bytes is not a substitute for encryption or authenticated protection.

Frame-level protection does not automatically protect TCP metadata, DNS resolution, endpoint identity or the whole network channel. Deployments that require transport confidentiality and authenticated endpoint identity must use a suitable secure transport such as mutually authenticated TLS, in addition to the EventBus frame contract where appropriate.

## 11. Concurrency and synchronization

Thread-safety must be documented per public operation, not described by a vague class-level claim.

- Concurrent outbound operations must not race sequence reservation or reorder frames on a single ordered transport stream.
- Concurrent inbound operations must not interleave reads from one stream.
- Send and receive may proceed concurrently only when the injected transport supports independent full-duplex operation and shutdown semantics.
- Peer-state store operations must be thread-safe according to its own contract.
- Internal locks protect only internal state. Do not call arbitrary application callbacks, user observers or extensible plugin code while holding internal locks.
- Lock ordering must be fixed and documented. No path may acquire the same set of locks in a conflicting order.
- Waiting for a lock, provider or transport must respect cancellation and deadlines where the API promises those guarantees.
- Avoid unbounded thread creation, busy waiting, unbounded queues and unbounded retained maps.
- Shutdown must wake blocked I/O and waiting operations, prevent new work, and avoid use-after-free of injected dependencies.

If a transport call cannot be interrupted, the node must document that limitation and must not advertise a hard deadline that it cannot enforce.

## 12. Cancellation, deadlines and shutdown

Cancellation and deadline semantics must apply to the whole operation, not only to the first lock acquisition.

The contract must define:

- whether the deadline is absolute and which monotonic clock it uses;
- whether timeout includes lock wait, authentication, protection, transport connect, write/read and persistence;
- how stop requests interrupt blocked transport operations;
- which state changes may already have committed when cancellation is reported;
- whether a partially transmitted frame causes the transport to be closed;
- whether shutdown waits for active operations and how long it may wait.

Shutdown is idempotent. It must stop admission of new operations, interrupt or cancel active transport work, wait for operations that still reference dependencies, and close the transport exactly according to its ownership contract. The node must not destroy or reset injected shared dependencies that are also owned by the caller. Operations begun after shutdown must fail deterministically.

A destructor may perform best-effort non-throwing cleanup, but callers must have an explicit shutdown operation when they need to observe completion or errors.

## 13. Transport boundary and topology

The node consumes the abstract `Transport` contract. It must not assume that every transport is TCP, that every transport has a listener, or that one transport instance represents a cluster.

The current `TcpTransport` topology is client-only: it connects outward and sends/receives framed data on that connection. It does not bind, listen, accept, or manage inbound server sessions. A deployment requiring inbound connections must provide a separately owned ingress/listener service that creates an isolated transport adapter per accepted connection and supplies trusted peer identity and topic context.

The node must remain transport-agnostic. Transport-specific reconnect, socket framing, connection timeout, TLS and accepted-session lifecycle belong to the transport or ingress owner. The node remains responsible for the distributed frame and peer-state contract above the transport abstraction.

## 14. Resource limits and denial-of-service resistance

All externally influenced state must be bounded:

- maximum frame bytes before allocation;
- maximum peer count;
- maximum topics per peer;
- maximum processing scopes and remembered event identities;
- maximum identity bytes;
- bounded temporary protection/decryption buffers;
- bounded lock waits and I/O deadlines;
- bounded diagnostic/error strings;
- bounded retry and acknowledgement state in their owning components.

Quota exhaustion must be an explicit failure with a stable error category. It must not evict security-critical replay high-watermarks in a way that reopens old frames. Retention/compaction must preserve the high-watermark and deduplication guarantees across restart. Any administrative peer-state deletion must be explicit, auditable and understood to weaken replay protection for that peer.

## 15. Error and diagnostic contract

Public operations should expose structured failure categories (or a stable result type) for at least:

- invalid configuration or destination;
- unavailable/stopped node;
- authentication failure;
- authorization failure;
- malformed, unsupported or oversized frame;
- integrity/decryption failure;
- replay, stale sequence or out-of-order frame;
- peer/topic quota exhaustion;
- persistence/reservation/commit failure;
- transport connection/read/write failure;
- cancellation and deadline expiry.

Human-readable messages are diagnostic context, not machine-readable control flow. They must not contain secrets or raw payloads. Errors must preserve the distinction between a permanent validation/security failure and a transient transport/persistence failure so the retry owner can make a safe decision.

Metrics should make operational health observable without exposing event contents: send/receive successes and failures, bytes/frames, latency, authentication/authorization failures, replay rejects, quota rejects, cancellation/timeouts, active operations, reconnects and durable commit failures. Metric labels must be cardinality-bounded; peer and topic identifiers must not be emitted as unbounded labels by default.

## 16. Lifecycle and ownership

The node owns its coordination state and its internal synchronization primitives. It does not own the lifetime of dependencies merely because it holds shared references to them. The exact shared/unique ownership model must be explicit.

- No raw owning pointers.
- No references to temporary configuration, peer strings or frame buffers may escape an operation.
- No asynchronous work may retain caller-owned spans or string views beyond the call unless the API explicitly transfers ownership.
- Stop/close behavior must be safe under concurrent send, receive and destruction.
- Repeated shutdown must be harmless.
- Partial initialization must not leave a transport active with missing security or state dependencies.

## 17. Testing and acceptance criteria

Tests belong to Level 1 EventBus and must link the owning EventBus target. The public facade and canonical implementation both require coverage. The suite should include:

### API and compatibility
- Include the top-level `GPlatform/Events/DistributedEventNode.hpp` from an otherwise minimal translation unit.
- Verify it exposes the same canonical `Distributed::Node` and does not define a duplicate type.
- Verify all public headers compile independently with supported C++ standard/compiler settings.

### Functional behavior
- Valid send/receive and payload preservation.
- Invalid peer/topic/configuration and malformed frame rejection.
- Per-peer/per-topic independent sequence streams.
- Duplicate retry acceptance only under the documented retry rule.
- Durable sequence reservation and recovery after restart.
- Processing commit and combined processed-plus-received atomicity.
- Peer deletion and state reset semantics.

### Security
- Authentication required but provider absent.
- Authentication, authorization, protection, verification and decryption failures.
- Forged proof, tampered frame, unknown flags/version, replay and stale sequence.
- Oversized frames and identities rejected before large allocations.
- No downgrade when a security operation fails.

### Reliability and lifecycle
- Lost acknowledgement, duplicate delivery and process restart.
- Transport partial write/read, disconnect and reconnect.
- Cancellation while waiting for send admission and during I/O.
- Deadline expiry at each blocking stage.
- Stop during concurrent send/receive and repeated stop.
- Persistence failure before/after reservation and commit.
- Quota exhaustion, compaction, backup/restore and recovery.

### Concurrency and stress
- Concurrent sends on one peer/topic preserve the sequence contract.
- Concurrent independent topics do not block or corrupt one another beyond the documented serialization boundary.
- Receive stream reads do not interleave.
- Shutdown races, contention, reentrancy and long-running soak tests.
- Sanitizer/race-detector coverage where supported.

A test source existing is not evidence that it ran. Report compile, unit, integration, stress, sanitizer and platform/device results separately, with exact commands and environment.

## 18. Build, packaging and integration

The EventBus CMake target must compile the canonical implementation exactly once, export the public include root that contains the facade, and publish only the required transitive dependencies. Consumers must link the owning target rather than copying headers or source into another level.

The facade must not require a second library or a second registration path. Any change to the public API must be reflected in the EventBus build/export configuration and compatibility tests. The owner README and Level 1 architecture documentation should be updated when the ownership or supported capability boundary changes.

## 19. Explicit non-goals

The node does not itself provide:

- a TCP server/listener or inbound connection manager;
- cluster discovery, membership, leader election or consensus;
- a distributed transaction coordinator;
- exactly-once side effects without durable application cooperation;
- schema evolution or payload serialization policy;
- a retry scheduler/outbox policy owner;
- local EventBus subscription lifecycle;
- project, scene, game-session or Studio state;
- a general-purpose message broker.

These capabilities must remain with their established owners or be introduced as separately specified systems.

## 20. Current repository mapping and documentation discipline

The current public forwarding header is:

`include/GPlatform/Events/DistributedEventNode.hpp`

The canonical node implementation is:

`include/GPlatform/Events/Distributed/DistributedEventNode.hpp`

Related contracts include `DistributedEventConfig.hpp`, `DistributedEventProtocol.hpp`, `DistributedEventSecurity.hpp`, `DistributedEventTransport.hpp`, `PeerStateStore.hpp`, the distributed envelope/acknowledgement contracts, the EventBus distributed publish/receive integration, and the outbox/retry components.

The repository's distributed transport documentation explicitly treats `TcpTransport` as client-only and assigns listening/accepted-session lifecycle to a separate ingress service. This boundary must be preserved.

This document is the normative target contract. Where the implementation, tests or operational deployment do not yet satisfy a requirement, record the gap as **not implemented**, **not integrated**, **not tested** or **not verified**. Never weaken the target contract merely to make current code appear complete.
