# DistributedEventNode.hpp — Distributed Event Node Contract

## 1. Purpose and status of this document

This document defines the intended architectural, behavioral, security, lifecycle, and integration contract for the public header:

`include/GPlatform/Events/Distributed/DistributedEventNode.hpp`

It is a normative design specification for the distributed-node boundary in the Level 1 EventBus. It describes what this component must guarantee and what its collaborators must guarantee. It is not a claim that every requirement below is already implemented or verified by the current source. An implementation is conformant only when the behavior is present in the real execution path and covered by the acceptance tests in this document.

The public class currently declared by this header is `GPlatform::Events::Distributed::Node`. The filename identifies the component; the C++ type remains `Node` unless a separately reviewed API migration explicitly changes it. Do not introduce a second class or duplicate implementation merely to make the type name resemble the filename.

## 2. Architectural position and ownership

**Canonical owner:** Level 1 — Foundation  
**Owning system:** EventBus  
**Public include:** `<GPlatform/Events/Distributed/DistributedEventNode.hpp>`  
**Namespace:** `GPlatform::Events::Distributed`  
**Language baseline:** C++20  
**Implementation ownership:** the EventBus distributed transport/security/persistence collaborators and their source files under the same EventBus system.

The node is the boundary that coordinates one logical distributed send or receive operation. It applies destination/source validation, transport-frame validation, security policy, replay/sequence checks, bounded peer-state admission, and the durable peer-state commit hooks required by the caller's processing transaction.

It is not a broker, cluster manager, subscription registry, application EventBus, event schema registry, outbox, retry scheduler, TCP listener, or business-event processor. Those responsibilities remain with their owning components.

### 2.1 Responsibility matrix

| Responsibility | Node contract | Canonical collaborator / owner |
|---|---|---|
| Validate peer and topic identifiers and frame bounds | Enforce before untrusted work or state mutation | Node + Config |
| Coordinate outbound frame protection and transport write | Yes | SecurityProvider + Transport |
| Coordinate inbound transport read, unprotection and frame validation | Yes | Transport + SecurityProvider + protocol codec |
| Enforce in-memory per-peer/topic sequence high-water marks | Yes, as a fast process-local guard | Node |
| Persist outbound and inbound transport sequence high-water marks | Through explicit store operations | PeerStateStore |
| Persist processed event identity and receive sequence atomically | Expose the commit boundary; do not invent another journal | PeerStateStore + application transaction owner |
| Encode/decode event envelopes | No | DistributedEventEnvelope.hpp |
| Encode/decode transport frames | No | DistributedEventProtocol.hpp / .cpp |
| Authenticate peers, authorize topics, protect frames | No cryptographic implementation in Node | SecurityProvider implementation |
| Open/listen/accept network connections | No | Separately owned ingress/host service |
| Retry durable outbox events and apply backoff | No | DistributedOutboxRetryWorker |
| Translate an Outbox event into a distributed frame | No | DistributedOutboxSender |
| Process application business effects | No | Receiving application / consumer |
| Produce processing acknowledgements | Not part of the Node transport primitive | Acknowledgement protocol and ACK handler |
| Own the EventBus-wide start/stop lifecycle | No | EventBus/runtime owner |

### 2.2 Dependency direction

The dependency direction is strictly within Level 1:

```text
EventBus producer / durable Outbox
          |
          v
DistributedOutboxRetryWorker
          |
          v
DistributedOutboxSender
          |
          v
Distributed::Node
     |       |        |
     v       v        v
 Config  Security  Transport
             |
             v
       Protocol codec
             |
             v
        PeerStateStore
             |
             v
 EventJournal-backed durable peer state

Remote ingress/session host
          |
          v
Distributed::Node::Receive
          |
          v
Application consumer transaction
          |
          v
CommitProcessedFrame / CommitReceivedSequence
          |
          v
Processing acknowledgement path
```

The diagram shows collaboration, not permission to move ownership. Node must not include or depend on Level 2–11 types. Higher levels may consume the EventBus contract through its exported target; Level 1 must remain independent of Studio, project UI, scene, rendering, game runtime, and other higher-level systems.

## 3. Public surface and construction contract

The public header is a C++20 interface. Its includes must remain sufficient for every type used in declarations. It must be directly includable by a minimal consumer translation unit without relying on accidental include order.

The current public surface consists of:

- `Node(Config, std::shared_ptr<Transport>, std::shared_ptr<SecurityProvider>, std::shared_ptr<PeerStateStore> = {})`
- `Valid() const noexcept`
- `Send(peer, topic, proof, frame, error)`
- `Send(peer, topic, proof, frame, error, stopToken, absoluteDeadline)`
- `Receive(peer, topic, proof, payload, error, optionalReceivedHeader)`
- `ForgetPeerState(peer)`
- `CommitProcessedFrame(peer, topic, partition, consumer, eventId, sequence)`
- `CommitReceivedSequence(peer, topic, sequence)`
- `Stop() noexcept`

The node owns shared references to its injected collaborators. The host must keep the underlying services operational for at least as long as any operation can access them. The shared pointer is a lifetime mechanism, not proof that a collaborator is internally thread-safe or safe to shut down concurrently.

### 3.1 Constructor invariants

Construction must be cheap, deterministic, and free of network I/O or hidden worker-thread creation.

- Store the supplied Config by value.
- Retain the injected Transport and SecurityProvider shared ownership.
- Retain the optional PeerStateStore shared ownership.
- Do not create a second journal or private persistence format.
- Do not silently substitute a fake transport, permissive security provider, or in-memory durable-store replacement.
- Do not start background activity in the constructor.
- An invalid configuration or missing required collaborator must be observable through `Valid()`; operational methods must fail closed and provide a useful bounded error.
- A configuration requiring authentication must not be considered valid without a SecurityProvider.
- Destruction must not race with an operation that still references the node. The owner must stop operations and establish quiescence before releasing the object.

### 3.2 Config contract

`Config` is the policy input for a node instance. Its validity rules and defaults are defined by `DistributedEventConfig.hpp`, not duplicated here.

The contract must preserve these meanings:

- `maxFrameBytes`: maximum accepted encoded/protected frame size at the node boundary. It must be finite and consistently applied before and after protection/unprotection.
- `maxPeerStates`: maximum number of distinct peer identities for which this node may retain sequence/replay state. It must be finite and enforced before admitting a new peer.
- `timeout`: configured transport-operation budget where the collaborator supports it. An absolute steady-clock deadline supplied by a caller takes precedence for that individual operation.
- `requireAuthentication`: fail-closed policy switch. Production configurations should require authentication. Disabling it is an explicit deployment decision, not an automatic fallback after a provider failure.

Configuration validation must reject impossible, zero, negative, or excessive values as applicable. Bounds must be documented once in Config and referenced here rather than drifting between components.

## 4. Identifier and input contract

Peer and topic identifiers are routing/security inputs, not trusted display strings.

Before acquiring long-lived state or invoking transport/security collaborators, Node must reject:

- an invalid node configuration;
- a missing transport;
- a missing required security provider;
- an empty peer identity;
- an empty topic;
- a peer or topic longer than the shared identity bound;
- a frame larger than the configured maximum;
- malformed protocol frames;
- invalid sequence numbers;
- unsupported frame flags or protocol versions;
- any request whose stop token is already requested or whose absolute deadline has expired.

The maximum identity size must come from the shared distributed-state contract, currently exposed by `PeerStateStore::MaxIdentityBytes`. Do not invent a second limit in Node.

Validation errors must be deterministic, actionable, bounded, and must not contain payloads, proofs, key material, decrypted data, or attacker-controlled unbounded strings.

Input spans are borrowed only for the duration of the call. Node, Transport, and SecurityProvider must not retain a caller's span or string_view after the operation returns unless the API is explicitly redesigned to transfer ownership.

## 5. Outbound send contract

### 5.1 Required operation order

A successful send follows this logical sequence:

1. Validate Node, peer, topic, proof/frame inputs, and configured bounds.
2. Acquire the per-node outbound serialization gate using cancellation-aware bounded waiting.
3. Re-check cancellation and the absolute steady-clock deadline after acquiring the gate.
4. Authenticate the outbound peer proof and authorize the destination topic when a SecurityProvider is present.
5. Decode and validate the supplied protocol frame, including version, magic, declared payload length, checksum, sequence, and supported flags.
6. Compare the sequence against both process-local state and the durable `PeerStateStore` high-water mark.
7. Enforce the configured distinct-peer limit before admitting new peer state.
8. Protect the complete frame through SecurityProvider, or copy it unchanged only when the configured deployment explicitly permits unauthenticated transport.
9. Re-check cancellation/deadline and validate the protected frame size.
10. Persist the outbound sequence reservation before handing bytes to the transport when durable sequence reservation is configured.
11. Invoke the cancellation/deadline-aware Transport send operation.
12. On transport acceptance, update the process-local high-water mark and return success.

No success may be returned when any required step fails.

### 5.2 Sequence and retry semantics

Sequence numbers are monotonically increasing within a peer/topic stream. The Node must reject stale values and duplicate values unless the protocol explicitly marks the frame as a permitted retry.

A retry is the same logical event/frame identity and sequence, not a newly created event. The retry marker is transport metadata; it must not change EventId, payload, schema version, or other immutable event fields.

The Node must distinguish:

- **sequence reservation:** the durable sender high-water mark was advanced;
- **transport acceptance:** the local Transport reported that it accepted/wrote the frame;
- **remote receipt:** the remote endpoint obtained a frame;
- **remote processing:** the consumer committed the event effect;
- **processing acknowledgement:** a valid ACK proves the remote processing contract was met.

These are different states. A successful `Transport::Send` proves neither remote receipt nor remote processing. The Outbox must remain pending until a valid processing acknowledgement or an explicitly durable terminal handling operation completes.

If the durable outbound sequence is reserved and the transport subsequently fails, a retry with the same sequence must remain possible under the explicit retry rule. A later different event must not reuse that sequence. Sequence persistence must not be rolled back merely because the network write failed.

### 5.3 Cancellation and deadlines

The cancellation-aware overload must use one absolute `std::chrono::steady_clock::time_point` deadline for lock acquisition, pre-transport checks, and the Transport operation.

- Stop must be checked before waiting, during bounded lock acquisition, after acquiring the gate, before protection, and before transport write.
- Deadline expiry must be checked at the same boundaries.
- The node must not restart a fresh full timeout at each phase.
- A cooperative Transport must interrupt an in-flight write when stop is requested and enforce the absolute deadline.
- A legacy Transport implementation that only implements the older blocking overload may provide weaker interruption guarantees. The Node must not describe such a call as strongly cancellable.
- Cancellation is a failed send result, not a successful partial send.
- Error reporting must distinguish cancellation, deadline expiry, validation/security rejection, durable-state failure, and transport failure.

No detached helper thread may be created to simulate cancellation around an uncooperative transport. Such a workaround can outlive the Node or its dependencies.

## 6. Inbound receive contract

### 6.1 Required operation order

A receive operation follows this logical sequence:

1. Validate Node, remote peer identity, topic, and configured limits.
2. Acquire the per-node receive serialization gate.
3. Read one complete frame from the injected Transport.
4. Reject a frame that exceeds the configured maximum before decoding or allocating unbounded derived state.
5. Enforce the configured authentication policy.
6. Authorize the remote peer for the requested topic.
7. Unprotect/decrypt and authenticate the complete protected frame.
8. Reject decrypted content that exceeds the configured maximum.
9. Decode the protocol frame and validate its integrity, version, magic, payload length, sequence, and flags.
10. Compare the sequence against process-local and durable receive high-water marks.
11. Enforce the peer-state admission limit.
12. Publish the validated payload and optional header to the caller only after every preceding check succeeds.

The caller must never receive partially authenticated or partially decoded payload bytes.

### 6.2 Authentication and confidentiality

When authentication is required, an unauthenticated frame must fail closed. If the selected SecurityProvider advertises embedded authentication, Node must rely on its documented `UnprotectFrame` verification contract rather than accidentally requiring a second incompatible proof channel. Otherwise, the explicit peer proof must be authenticated before the frame is accepted.

When a provider is supplied, authorization must be applied to the peer/topic pair. Authentication alone does not grant topic access.

The OpenSSL provider's documented frame protection binds source identity, destination identity, topic, and envelope header as authenticated associated data. Node must preserve those values exactly through the call and must not rewrite authenticated bytes between protection and verification.

No plaintext payload may escape before successful integrity/authentication verification.

### 6.3 Receive sequence is not application commit

A successful `Receive` means that a frame passed the node's transport, security, protocol, and replay checks and was exposed to the caller. It does **not** mean the application transaction has committed.

The in-memory observed receive sequence is a process-local observation. Durable application progress is advanced only through the explicit commit API after the consumer has durably committed the corresponding application effect.

The delivery contract is at-least-once. If the process stops after exposing a frame but before the application commit, the frame may be delivered again after restart. The consumer must use the durable event identity and idempotency contract to avoid repeating an already committed effect.

## 7. Durable peer state and processing commit

`PeerStateStore` is the only durable owner of distributed peer sequence and processed-event deduplication state. It uses the EventBus journal contract. Node must not add a parallel journal, private checkpoint file, or independent event identity database.

### 7.1 CommitProcessedFrame

`CommitProcessedFrame(peer, topic, partition, consumer, eventId, sequence)` is the preferred receiver commit hook when the consumer's durable transaction boundary is represented by the PeerStateStore operation.

It must:

- reject absent store, invalid identifiers, empty required fields, and out-of-bound identifiers;
- verify that the sequence was actually observed by this Node for the specified peer/topic;
- serialize against concurrent receive/commit operations for the same Node;
- atomically persist the processed event identity and corresponding received transport sequence through `PeerStateStore::CommitProcessedAndReceived`;
- return false when the durable transaction fails;
- never claim that the application effect was committed if only the peer-state write succeeded.

The consumer must arrange the business effect and deduplication commit so they share a real atomic transaction where the application storage supports it. If the application effect and peer-state journal cannot participate in one transaction, the integration must document the crash window and use an idempotent/reconciliation strategy. A Node method cannot manufacture cross-database atomicity.

### 7.2 CommitReceivedSequence

`CommitReceivedSequence` advances the durable receive sequence only after the application has durably processed the corresponding event. It is not a substitute for event-identity deduplication when the consumer needs duplicate protection.

A sequence greater than the highest frame observed by this Node must be rejected. The method must not allow a caller to skip unseen frames or acknowledge work that this Node did not validate.

### 7.3 ForgetPeerState

Peer-state deletion is administrative and security-sensitive.

- Reject an empty or oversized peer identity.
- Serialize against concurrent send and receive operations.
- Require a configured PeerStateStore.
- Delegate durable removal to `PeerStateStore::ForgetPeer`.
- Clear all process-local sent/received entries for that peer only after durable removal succeeds.
- Document that credentials/sessions must be revoked before forgetting the peer, otherwise old identities may be reintroduced without their former replay history.
- Never use peer forgetting as automatic eviction to make room for a new peer.

The maximum peer count is a security/resource bound, not a license to discard replay protection silently.

## 8. Concurrency and thread-safety contract

The implementation must document the concurrency guarantee for every public operation. The intended baseline is:

| Operation | Required behavior |
|---|---|
| `Valid` | Safe for concurrent read-only use after construction |
| `Send` | One serialized outbound operation per Node; cancellation-aware gate acquisition |
| `Receive` | One serialized inbound operation per Node |
| `CommitProcessedFrame` | Serialized with receive observation and durable receive commit |
| `CommitReceivedSequence` | Serialized with receive observation and durable receive commit |
| `ForgetPeerState` | Excludes send, receive, and commit state transitions while removing a peer |
| `Stop` | Safe to request while operations are active; transport closure must wake supported blocked I/O |

The lock hierarchy must be explicit and stable. All code paths must follow the same ordering. A method must not hold the general state mutex while performing network I/O, cryptographic work, disk I/O, or invoking application callbacks.

Specific requirements:

- Keep the general state lock narrow and use it only to inspect/update in-memory maps.
- Do not call arbitrary application code from Node.
- Do not hold Node's state mutex while calling a potentially blocking Transport operation.
- Do not hold Node's state mutex while calling a SecurityProvider that may perform nontrivial cryptographic work.
- Do not create a lock-order cycle between Node mutexes and PeerStateStore's journal mutex.
- Avoid unbounded polling. If timed lock acquisition is used, use a bounded wait interval and check cancellation/deadline on every iteration.
- Ensure a failed operation does not leave a half-updated in-memory map.
- Do not publish references or iterators into mutable internal maps.
- Test reentrancy and simultaneous Stop/Send/Receive/Forget/Commit calls explicitly.

The Node is not a general-purpose multi-stream parallel sender. Its serialization gates intentionally provide simple ordering guarantees. If future throughput requirements demand parallel peer/topic streams, introduce an explicit per-key concurrency design with ordering, fairness, bounded gate cardinality, state-map eviction policy, and race tests. Do not remove serialization as an unreviewed optimization.

## 9. Stop, shutdown, and object lifetime

`Stop()` is a non-throwing request to close the underlying transport and interrupt supported in-flight operations. It is not a guarantee that every external operation has completed or that the peer has processed previously sent data.

The host must:

1. stop scheduling new Node operations;
2. request Node/transport stop;
3. wait for its own in-flight callers to leave the Node;
4. retain the Node and collaborator dependencies until those callers have completed;
5. shut down the durable PeerStateStore only after no Node operation can access it;
6. release the Node and its collaborators in a deterministic order.

Transport::Close must be idempotent and safe under concurrent send/receive according to the Transport contract. A transport implementation must not free a native handle while an active operation can still use it. It should first interrupt/shutdown the handle, then retire/close it after active operations release their guards.

Node destruction must not be used as a substitute for coordinated shutdown. No detached operation may retain a raw pointer to Node or access a destroyed collaborator.

If bounded shutdown is required, the owner must use a transport/lifecycle API that can report completion or timeout. Node::Stop returning void must not be represented as proof that all operations joined.

## 10. Error and diagnostics contract

Every public operation returning bool must return false on failure and populate an error description where the API provides an error output.

Errors should identify the failing stage without exposing sensitive content. At minimum, distinguish:

- invalid node/configuration or destination/source;
- unsupported frame flags/version or malformed frame;
- authentication failure;
- authorization failure;
- frame protection/unprotection failure;
- replay, stale, or out-of-order sequence;
- peer-state capacity reached;
- durable sequence reservation/commit failure;
- cancellation while waiting or before transport;
- deadline expiry;
- transport read/write/closed failure.

Error strings must be bounded before they cross a logging or persistence boundary. Avoid including raw peer proofs, cryptographic keys, encrypted frame bytes, decrypted payloads, or full untrusted identifiers. Diagnostics must not turn a remote input into log injection or high-cardinality metrics.

The Node should expose structured error codes/diagnostic events in a future compatible API evolution if callers need machine-readable recovery decisions. Do not make callers parse English error strings as a stable protocol.

## 11. Security contract and threat model

The Node is a security-policy enforcement point, not a cryptographic primitive library.

### 11.1 Threats it must withstand

- unauthenticated remote peers;
- unauthorized peer/topic combinations;
- tampered, truncated, malformed, oversized, or version-confused frames;
- replayed, stale, duplicated, and out-of-order transport sequences;
- cross-peer, cross-destination, and cross-topic frame substitution;
- peer-state exhaustion attempts;
- invalid identity lengths and allocation amplification;
- cancellation/shutdown races that could expose partial data or use freed resources;
- accidental logging of proofs, keys, payloads, or decrypted content.

### 11.2 Required defenses

- fail closed when authentication is required but unavailable or unsuccessful;
- authenticate and authorize before exposing payload;
- enforce frame and identifier limits before expensive allocation;
- validate protocol framing and integrity independently of transport delivery;
- bind authenticated frame context to source, destination, and topic through the SecurityProvider;
- enforce replay state in memory and durable storage;
- bound peer-state cardinality;
- use constant-time cryptographic comparisons inside the cryptographic provider;
- keep secrets in host-managed protected storage and never in repository configuration;
- keep security failures observable without disclosing sensitive material.

### 11.3 Security boundaries and non-claims

A CRC/checksum detects accidental corruption; it is not cryptographic authentication. TCP connectivity is not identity. A proof is not authorization. An authenticated frame is not necessarily a valid application event. A valid frame is not a committed business effect.

Node does not issue certificates, provision keys, rotate credentials, maintain a PKI, implement TLS, or define the host's secret store. Those remain explicit host/security-provider responsibilities. The OpenSSL provider's key rotation, expiry, revocation, topic allowlist, proof replay cache, and AES-GCM behavior are defined by its own contract.

An unauthenticated mode may exist for isolated tests or deliberately trusted deployments, but it must be explicitly configured and must never be selected automatically after an authentication error.

## 12. Protocol and envelope boundary

Node accepts and emits transport frames, not arbitrary unframed application payloads. The frame codec owns byte layout, magic, protocol version, declared payload size, sequence, flags, and checksum.

The event envelope codec owns event-level identity and metadata such as EventId, schema version, correlation/causation, timestamps, priority, classification, source/producer, tenant/workspace/project, channel, partition, idempotency, tracing, and payload.

The two formats must remain distinct:

- Frame sequence is the transport ordering/replay coordinate for one peer/topic stream.
- EventId is the logical identity used for application deduplication.
- Correlation/causation IDs express event relationships; they are not transport sequence numbers.
- A retry preserves logical event identity while using the protocol's explicit retry metadata.
- Schema validation remains an application/EventBus schema responsibility, not a Node responsibility.

Protocol changes require versioning, compatibility tests, malformed-input tests, and review of all senders/receivers. Node must reject unsupported versions rather than guessing a layout.

## 13. Integration contracts

### 13.1 Outbound Outbox path

The supported durable path is:

1. The producer appends the logical event to EventOutbox.
2. DistributedOutboxRetryWorker selects an eligible event and persists its attempt metadata.
3. DistributedOutboxSender maps the complete Outbox record into EventEnvelope.
4. The sender encodes the envelope and transport frame.
5. Node authenticates/authorizes, protects, reserves sequence state, and invokes Transport.
6. The sender reports transport acceptance/failure to the retry worker.
7. A separate ACK path validates the processing acknowledgement.
8. EventOutbox removes the event only after the valid acknowledgement is durably applied.

Node must not acknowledge or delete Outbox records. It must not regenerate event identity or silently omit envelope metadata. A successful send is not a processing ACK.

### 13.2 Inbound ingress topology

The current TcpTransport contract is an outbound-only TCP client. It does not bind, listen, accept, or own server-side sessions.

An inbound deployment must use a separately hosted ingress service that accepts a connection, creates a per-connection Transport/session, and passes that session to Node::Receive. The ingress owns listener lifecycle, connection admission, session teardown, and network-level resource limits. Node owns frame/security/replay coordination for the injected session.

Do not add a TCP listener to Node or TcpTransport merely to make the API appear bidirectional. Keep client transport and server ingress ownership separate.

### 13.3 Consumer and acknowledgement path

The receiver exposes an event only after validation. The application consumer performs its durable effect and then commits processed identity/receive sequence. The ACK encoder/handler reports the committed event identity, sequence, consumer/partition scope, and acknowledgement kind.

Duplicate deliveries must be recognized from durable peer state and must not repeat an already committed application effect. A duplicate ACK is valid only when the receiver can prove the event identity was previously committed.

Node itself does not create a false exactly-once guarantee. The system provides at-least-once transport delivery plus durable deduplication/idempotent consumer integration.

## 14. Resource and performance requirements

The Node is a bounded coordination component on a latency-sensitive event path.

- All frame sizes are bounded by Config before and after protection.
- Identity sizes and peer cardinality are bounded.
- Temporary protected/decrypted frame buffers are released on every exit path.
- No unbounded queue, background thread, retry list, or hidden cache may be added.
- Per-peer/topic maps must have a documented growth bound or a safe retention strategy. Peer cardinality limits alone do not bound the number of topics per peer; topic-state limits must be enforced consistently with PeerStateStore.
- Avoid repeated temporary string construction in hot paths where it can be safely removed without weakening ownership.
- Do not hold broad mutexes across disk, crypto, or network work.
- Cancellation checks must not turn into an unbounded busy loop.
- Measure frame protection, transport latency, state lookup, and durable commit latency separately.
- Benchmarks must report frame size, peer/topic cardinality, provider type, storage mode, concurrency, and machine/compiler context.
- Do not publish universal throughput/latency claims from one local benchmark.

A future cache/retention policy must never evict replay-protection state while the peer can still replay a valid frame. Retention requires an explicit session/credential epoch or administrative revocation boundary.

## 15. Build, packaging, and public API compatibility

The EventBus owner target is `GPlatformLevel1EventBus`, exported through its established aliases and package configuration. The target is C++20 and owns the required Threads/OpenSSL dependency declarations. The public header must be installed through the EventBus include-tree install rule.

Any change to this header must preserve:

- canonical include spelling;
- namespace and existing public type names unless a versioned API change is approved;
- C++20 compatibility;
- self-contained includes;
- public target/install/export behavior;
- no dependency on higher-level GPlatform systems;
- no source-tree-relative private include requirement.

Do not add implementation-only platform socket headers to this public contract. Platform details belong in Transport implementations. Do not make OpenSSL types part of Node's public API.

## 16. Required verification strategy

The tests belong to the Level 1 EventBus owner under `Levels/Level_1_Foundation/EventBus/tests/`. Cross-process behavior remains explicitly classified as integration testing. Tests must use temporary storage and deterministic test doubles; they must not depend on public network services or production credentials.

### 16.1 Header and API tests

- Compile a translation unit that includes only `DistributedEventNode.hpp`.
- Construct Node with valid and invalid Config/collaborator combinations.
- Verify null transport and missing required security fail closed.
- Verify copy/move policy is explicit and consistent with mutex/shared-state ownership.
- Verify all public methods preserve the declared signatures and error-output behavior.

### 16.2 Send contract tests

- Empty/oversized peer and topic rejected.
- Invalid frame magic/version/checksum/declared size/sequence rejected.
- Unknown flags rejected.
- Authentication and authorization failures prevent transport invocation.
- Protected frame exceeding configured maximum is rejected.
- Stale sequence rejected.
- Equal sequence rejected unless explicit retry flag is present.
- Durable high-water mark is consulted after process restart.
- Peer capacity enforced before state admission.
- Durable sequence reservation failure prevents transport write.
- Transport failure returns false and leaves the durable retry semantics intact.
- Cancellation before gate, while waiting, after gate, before protection, and before transport is deterministic.
- Absolute deadline is not restarted between phases.
- A cooperative transport exits promptly on stop/deadline.
- A legacy transport is not falsely reported as strongly cancellable.

### 16.3 Receive contract tests

- Transport read failure and truncated frame rejected.
- Oversized encrypted and decrypted frames rejected.
- Authentication, authorization, decryption, checksum, protocol, and sequence failures expose no payload.
- Embedded-authentication providers are handled according to their capability contract.
- Replay and out-of-order frames rejected.
- Explicit retry of the same sequence is handled only according to the protocol rule.
- Peer-state capacity is enforced.
- Output payload/header remain unchanged on failure, or the API explicitly documents and tests another strong failure guarantee.
- In-memory receive observation does not become durable application progress by itself.

### 16.4 Durability and recovery tests

- Sent high-water marks survive Node and process restart.
- Received high-water marks advance only after the consumer commit API.
- Processed EventId plus receive sequence are committed atomically by PeerStateStore.
- Crash before application commit permits safe redelivery.
- Crash after durable application commit but before ACK permits duplicate recognition and duplicate ACK.
- Duplicate processing does not repeat the application effect.
- Failed journal writes do not claim successful commit.
- Peer forgetting clears durable and in-memory state only after successful administrative removal.
- Backup/restore and journal corruption behavior are exercised at the PeerStateStore owner boundary.

### 16.5 Concurrency and lifecycle tests

- Concurrent sends serialize and preserve sequence ordering.
- Concurrent receives serialize and preserve receive ordering.
- Send/Receive/Commit/Forget races do not deadlock or corrupt state.
- Stop during blocked send/receive wakes operations when the Transport supports it.
- Repeated Stop is safe.
- Stop does not cause use-after-free of the Transport or PeerStateStore.
- Lock ordering is tested under stress and ThreadSanitizer where supported.
- No application callback or disk/network operation runs under the general Node state mutex.
- A Node is not destroyed until active callers are quiescent.

### 16.6 Security and resource tests

- Tampered ciphertext, invalid tag, wrong source, wrong destination, wrong topic, revoked/expired key, replayed proof, and unauthorized topic all fail closed at the SecurityProvider/Node integration boundary.
- No proof, key, plaintext, or raw payload appears in diagnostics.
- Large identity/frame inputs do not cause unbounded allocation.
- Peer/topic cardinality limits are tested at boundary and boundary-plus-one.
- Fuzz protocol frame parsing and envelope parsing independently.
- Run AddressSanitizer, UndefinedBehaviorSanitizer, and ThreadSanitizer profiles where supported.
- Exercise repeated start/use/stop and failure injection to detect leaks, races, and stale native resources.

### 16.7 Integration and performance tests

- Outbox -> retry worker -> sender -> Node -> Transport path preserves complete event envelope metadata.
- A transport success does not remove the Outbox record.
- A valid processing ACK removes the record idempotently.
- Process restart and lost-ACK scenarios preserve at-least-once semantics.
- Inbound ingress uses one Transport/session per accepted connection and does not transfer listener ownership to Node.
- Benchmark send/receive with and without authenticated encryption, across representative frame sizes and peer/topic counts.
- Benchmark durable peer-state lookup/commit separately from network and crypto costs.

A registered test target is not proof that it ran. Test reports must record the exact command, platform/compiler, configuration, exit code, and any skipped/blocked cases.

## 17. Failure matrix

| Failure | Required Node result | Recovery owner |
|---|---|---|
| Invalid Config or missing required collaborator | Fail closed; no I/O | Host configuration |
| Invalid peer/topic | Reject before state mutation | Caller |
| Invalid/oversized frame | Reject; expose no payload | Protocol/caller |
| Authentication or authorization failure | Reject; no transport write or payload exposure | Security/host |
| Protection/unprotection failure | Reject; do not downgrade | Security provider |
| Stale/replayed sequence | Reject and preserve current high-water mark | Sender/receiver |
| Peer-state capacity reached | Reject new peer; never evict silently | Operator/session owner |
| Durable sequence reservation fails | Do not send | PeerStateStore |
| Transport send fails after reservation | Return failure; permit same-event retry under protocol rule | Outbox retry worker |
| Transport receive fails/truncates | Return failure; no payload | Ingress/transport |
| Consumer transaction fails | Do not commit processed identity/receive sequence | Consumer |
| Peer-state commit fails | Do not emit processing ACK | Consumer/PeerStateStore |
| ACK lost after consumer commit | Redelivery is classified as duplicate | ACK/outbox integration |
| Stop during cooperative I/O | Interrupt and return failure | Host/Transport |
| Stop during legacy blocking I/O | Do not claim bounded completion | Host/legacy transport |
| Journal corruption/restore failure | Fail durable operations; preserve diagnostic evidence | PeerStateStore/operator |

## 18. Explicit non-goals

Node must not:

- implement a message broker, cluster membership protocol, leader election, or consensus;
- own topic subscriptions or application routing policy;
- own Event schema registration, schema migration, or business validation;
- serialize/deserialize application envelopes itself;
- own the EventOutbox or retry scheduling;
- implement ACK retry policy or delete Outbox events;
- own a TCP listener, accept loop, server socket, or connection pool;
- implement cryptographic primitives, certificate management, or secret storage;
- promise exactly-once delivery;
- equate a successful local write with remote processing;
- execute application callbacks or business logic;
- silently downgrade authentication;
- silently evict peer replay state;
- introduce unbounded concurrency, queues, caches, or detached helper threads;
- depend on higher-level GPlatform systems.

## 19. Definition of done

The Node contract is production-conformant only when all of the following are true:

1. The public header is self-contained, C++20-compatible, installed, and exported through the canonical EventBus target.
2. Constructor validity and collaborator lifetime are explicit.
3. Send and receive validation order is deterministic and fail-closed.
4. Authentication, authorization, integrity, confidentiality, and replay checks are applied before payload exposure.
5. Send cancellation and absolute deadline behavior match the actual Transport capability.
6. Durable sequence reservation and application processing commits have unambiguous crash semantics.
7. Peer-state capacity and retention cannot silently weaken replay protection.
8. Stop/shutdown cannot cause data races or use-after-free.
9. The Outbox/ACK integration distinguishes transport acceptance from remote processing.
10. Unit, integration, concurrency, security, recovery, fuzz, and performance evidence is recorded for supported profiles.
11. No unresolved critical/high-severity defect remains in the Node's owned contract.
12. Documentation, implementation, tests, and build/install registration describe the same public behavior.

**Core invariant:** a frame is not trusted merely because it arrived, and an event is not processed merely because a frame was sent. Node may expose only a fully validated frame; the consumer may acknowledge only a durably committed event; the sender may discard an Outbox record only after a valid processing acknowledgement or a separately committed terminal operation.

## 20. Related source of truth

The following files define adjacent contracts and must be reviewed together when changing Node behavior:

- `DistributedEventConfig.hpp` — node bounds and policy.
- `DistributedEventProtocol.hpp` and `src/Distributed/DistributedEventProtocol.cpp` — transport frame wire format and integrity.
- `DistributedEventSecurity.hpp` — security-provider abstraction.
- `OpenSslSecurityProvider.hpp` and `src/Distributed/OpenSslSecurityProvider.cpp` — authenticated encryption, proof validation, authorization, key lifecycle.
- `DistributedEventTransport.hpp` — transport operation and cancellation capability.
- `TcpTransport.hpp` and `src/Distributed/TcpTransport.cpp` — outbound TCP client lifecycle and framing.
- `PeerStateStore.hpp` and `src/Distributed/PeerStateStore.cpp` — durable peer sequence and processed-event state.
- `DistributedEventEnvelope.hpp` — event-level envelope.
- `DistributedEventAcknowledgement.hpp` — processing ACK contract.
- `DistributedOutboxSender.hpp` — Outbox-to-frame mapping.
- `DistributedOutboxRetryWorker.hpp` — durable retry lifecycle and worker shutdown.
- `DISTRIBUTED_TRANSPORT.md` — supported deployment topology and ingress boundary.
- `SECURITY.md` — EventBus security policy.
- `tests/DistributedEventTests.cpp`, `DistributedReliabilityTests.cpp`, `DistributedProcessIntegrationTests.cpp`, `DistributedSecurityProviderTests.cpp`, and `DistributedTcpTransportTests.cpp` — owner-level distributed behavior coverage.
- `CMakeLists.txt` and `tests/CMakeLists.txt` — target, installation, and test registration.

These are review entry points, not a substitute for re-reading the current implementation and all transitive dependencies before changing behavior.
