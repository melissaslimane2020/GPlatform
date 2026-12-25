# Distributed Event Security — Architecture, Contract, and Engineering Guide

## 1. Purpose and normative status

This document specifies the production contract for:

`include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp`

It describes what the public security abstraction **must guarantee**, how the distributed EventBus must use it, and which responsibilities belong to concrete providers, the node, the transport, and the deployment. It is an architectural specification, not a claim that every control described here is already implemented by every provider or deployment.

The header belongs to **Level 1 — Foundation / EventBus**, in the public namespace:

`GPlatform::Events::Distributed`

Its responsibility is to define the provider-neutral security boundary for distributed event frames. It must remain independent of OpenSSL implementation details, sockets, persistent stores, application authorization databases, and editor/runtime policy.

The central rule is simple: **untrusted network bytes must not become an application event until peer authentication, authorization, cryptographic frame verification/decryption, protocol validation, and replay/sequence checks have all succeeded.**

## 2. Security objectives and threat model

The abstraction exists to let the distributed EventBus enforce these properties:

| Property | Required meaning |
|---|---|
| Peer authentication | The cryptographic proof is valid for the configured remote identity, not merely for a claimed name or network address. |
| Topic authorization | An authenticated peer is still restricted to the topics explicitly granted to it. |
| Integrity | Any modification to protected frame bytes or authenticated metadata is detected before plaintext is released. |
| Confidentiality | Providers that promise encryption do not expose plaintext frame content to the transport. |
| Endpoint binding | A protected frame cannot be redirected to another source identity, destination identity, or topic. |
| Freshness / replay resistance | Authentication proofs and frame sequences are checked against explicit freshness and replay policy. |
| Bounded resource use | Inputs, proof sizes, frame sizes, identity strings, caches, and provider state have finite limits. |
| Revocation | A revoked peer or credential cannot continue to authenticate new work. |
| Fail-closed behavior | Missing security capability, invalid credentials, malformed frames, or provider errors reject delivery. |

The design must consider malicious peers, unauthenticated clients, replayed or reordered frames, cross-topic and cross-destination substitution, corrupted/truncated input, credential theft, clock skew, key rotation races, resource-exhaustion attempts, and accidental misconfiguration.

Cryptography does not make an untrusted identity trustworthy by itself. The host must provision the mapping between a stable peer identity and its credential through a trusted channel. An IP address, DNS name, TCP connection, claimed peer string, topic string, frame magic, sequence number, CRC, or successful socket write is not proof of identity.

## 3. Architectural position and ownership

```text
Host identity / credential provisioning / authorization policy
                         |
                         v
             Concrete SecurityProvider
       (authentication, authorization, frame protection)
                         |
                         v
Application -> EventBus -> Distributed::Node
                              |
                    SecurityProvider boundary
                              |
                    Distributed::Transport
                              |
                         Network
                              |
                    Distributed::Transport
                              |
                    Distributed::Node
                              |
             SecurityProvider boundary
                              |
             protocol + replay validation
                              |
                 trusted event consumer
```

The diagram shows the security boundary, not a claim that this header owns the other components.

| Component | Owns | Must not be delegated to this header |
|---|---|---|
| `DistributedEventSecurity.hpp` | Provider-neutral authentication, authorization, frame-protection and unprotection contract | Algorithms, sockets, key persistence, certificate issuance, event dispatch |
| Concrete provider (for example `OpenSslSecurityProvider`) | Cryptographic algorithms, credential/key lookup, proof format, key lifecycle, replay state required by its proof scheme | Application business policy, TCP listener lifecycle |
| `DistributedEventNode.hpp` | Correct ordering of provider calls, bounded transport interaction, protocol validation, sequence/replay coordination | Inventing credentials or bypassing provider failures |
| `DistributedEventProtocol.hpp/.cpp` | Versioned frame structure, size checks, sequence fields and accidental-corruption checks | Cryptographic peer authentication or confidentiality |
| `DistributedEventTransport.hpp` and implementations | Byte transport and transport lifecycle | Trust decisions based only on connection success |
| `PeerStateStore` | Durable sequence and processed-event state | Cryptographic proof verification |
| Host/deployment | Identity provisioning, secret storage, policy source, TLS termination where required, clock discipline, incident response | Treating source-controlled defaults as production secrets |

The security abstraction must not depend on `Node`, `Transport`, `PeerStateStore`, or the concrete OpenSSL provider. Those components may depend on this abstraction.

## 4. Public interface contract

The public abstraction is intentionally provider-neutral and uses C++20 standard-library types:

- `SecurityProvider`
- `Authenticate(peer, proof)`
- `AuthenticateOutbound(peer, proof)`
- `Authorize(peer, topic)`
- `ProvidesEmbeddedAuthentication()`
- `ProtectFrame(peer, topic, proof, frame, protectedFrame, error)`
- `VerifyFrame(peer, topic, proof, frame, error)`
- `UnprotectFrame(peer, topic, proof, protectedFrame, frame, error)`

### 4.1 Lifetime and polymorphism

- The base class must have a public virtual destructor.
- Providers are consumed polymorphically and may be owned through `std::shared_ptr<SecurityProvider>`.
- A concrete provider must define the thread-safety guarantees of every public operation. The Node may call provider methods from independent send and receive activity; implementations must synchronize mutable credentials, revocation state, and replay state accordingly.
- Provider methods must not retain caller-owned spans or string views beyond the call unless the API explicitly transfers ownership. The current interface does not transfer ownership.
- The interface must not expose raw key material, algorithm-specific contexts, or provider-private state.

### 4.2 Authentication direction

`Authenticate(peer, proof)` validates an inbound proof for the remote sender identified by `peer`.

`AuthenticateOutbound(peer, proof)` validates the proof that the local sender is about to use for the destination `peer`. Its semantics are deliberately distinct: a provider may need to validate that it possesses the destination's pairwise credential and that the proof was created for the local identity.

The compatibility default that delegates outbound authentication to inbound authentication is only suitable for legacy providers whose semantics are genuinely symmetric. A provider with distinct source and destination credential lookup must override it. Implementations and callers must never silently interpret the destination argument as the source identity.

A successful outbound check does not replace the receiver's independent inbound verification. Both endpoints must validate according to their local trust configuration.

### 4.3 Authorization

`Authorize(peer, topic)` answers whether the authenticated identity `peer` may use the exact topic `topic` for the requested operation.

- Authentication and authorization are separate decisions. A valid peer is not automatically allowed every topic.
- The policy must be explicit and deny by default.
- Empty identities and empty topics must be rejected by the boundary that accepts them.
- Topic matching must have a documented canonical representation. Do not silently lowercase, trim, wildcard-expand, or normalize identifiers unless the policy explicitly defines that behavior.
- Authorization must be checked on both outbound and inbound paths.
- A policy change or peer revocation must take effect according to a documented synchronization/consistency rule. A stale positive cache must not silently outlive revocation.

The current interface has one authorization operation and does not distinguish publish from subscribe. If directional permissions become necessary, they require an explicit interface evolution rather than hidden interpretation of the topic string.

### 4.4 Embedded authentication capability

`ProvidesEmbeddedAuthentication()` indicates whether the provider verifies authentication material embedded in the protected frame as part of `UnprotectFrame`.

This capability exists because a protected frame can carry its own proof, allowing the receiver to authenticate the actual frame rather than trusting a separately supplied proof channel.

- A provider returning `true` must verify the embedded proof only after the protected frame's cryptographic integrity has been established, and before returning plaintext.
- A provider returning `false` requires the Node to perform the separate `Authenticate(peer, proof)` check when authentication is required.
- Returning `true` is a security promise, not a performance hint. It must never be used by an implementation that merely ignores the proof.
- A provider must not claim embedded authentication if the proof is not cryptographically bound to the protected frame and its endpoint/topic context.

### 4.5 Frame protection

`ProtectFrame` receives a destination peer, topic, proof, and plaintext frame. On success it must return a complete protected representation suitable for transport.

Required behavior:

1. Authenticate/validate the outbound context and authorization according to the provider contract.
2. Bind the source identity, destination identity, topic, and all security-relevant envelope metadata into the authenticated representation.
3. Use an approved authenticated-encryption construction when confidentiality is promised.
4. Use a fresh, cryptographically secure nonce for every encryption under a given key, according to the selected algorithm's nonce requirements.
5. Include all required version/key-identification/authentication metadata in an unambiguous bounded envelope.
6. Reject invalid proof, unknown/revoked/expired credential, unauthorized topic, invalid arguments, and resource-limit violations.
7. Never return a success result with a partial or unauthenticated output.
8. On failure, provide a safe diagnostic and do not expose keys, proof bytes, plaintext, MACs, or internal cryptographic state.

The output must not alias or depend on the lifetime of the input span. The caller owns the returned vector.

### 4.6 Verification and unprotection

`VerifyFrame` verifies the provider's authentication/integrity requirements for a frame without promising to transform it. It must not be treated as a decryption operation.

`UnprotectFrame` is the operation used when the receiver needs plaintext. It must:

- validate envelope structure and bounds before indexing or allocating;
- select only a credential valid for the identified peer and key identifier;
- bind and verify the expected source, local destination, and topic;
- verify the authenticated-encryption tag before releasing plaintext;
- verify any embedded proof and replay policy before returning success;
- reject unknown versions, unknown keys, revoked peers, expired credentials, malformed envelopes, altered metadata, altered ciphertext, wrong destination, wrong topic, and replayed proofs;
- return only the authenticated plaintext frame.

A failed operation must not leave a partially decrypted or otherwise consumable output. The recommended contract is to clear or preserve output consistently and document that behavior; callers must consume output only after a successful return.

The base compatibility implementation of `UnprotectFrame` may verify without transforming bytes only for providers whose frame format is intentionally plaintext/authenticated. Encryption-capable providers must override it and must not accidentally return ciphertext as if it were plaintext.

### 4.7 Default failure behavior

A base implementation that does not implement frame protection or verification must fail closed and provide a non-secret diagnostic. A missing override must never silently become “accept all.”

The legacy defaults are compatibility mechanisms, not production security guarantees. Production deployments must select a provider whose implemented capabilities satisfy their threat model and must keep authentication required.

## 5. Required operation ordering in Node

The Node is responsible for invoking the abstraction in a safe order. The intended send path is:

1. Validate Node configuration, peer/topic identity, and caller-provided frame bounds.
2. Acquire the send serialization gate with cancellation/deadline checks.
3. Authenticate the outbound proof for the destination.
4. Authorize the destination/topic.
5. Decode and validate the outbound protocol frame and its sequence/flags.
6. Protect the complete frame.
7. Enforce the maximum protected-frame size.
8. Durably reserve the outbound sequence when a `PeerStateStore` is configured.
9. Send only the protected bytes through the transport.
10. Update in-memory send state only after successful transport completion.

The intended receive path is:

1. Validate Node configuration and the expected peer/topic supplied by trusted host configuration.
2. Receive a bounded transport frame.
3. Reject a frame larger than the configured maximum before expensive processing.
4. If authentication is required and the provider does not embed authentication, authenticate the separate proof.
5. Authorize the peer/topic.
6. Unprotect the frame, including embedded proof verification when advertised.
7. Enforce the plaintext frame bound.
8. Decode and validate protocol magic, version, declared payload length, sequence, flags, and integrity checksum.
9. Reject stale, duplicate, replayed, or out-of-order transport sequences according to the configured delivery policy.
10. Expose the payload only after all preceding checks succeed.
11. Commit processed event identity and receive sequence through the durable state boundary only after application processing has durably committed.

The exact implementation may evolve, but it must preserve the security invariants above. In particular, a CRC is not a substitute for AEAD authentication, and a transport receive is not an application acceptance.

### 5.1 Authentication-required mode

When `Config::requireAuthentication` is enabled:

- a missing provider makes the Node invalid;
- failed authentication rejects the frame;
- failed authorization rejects the frame;
- a provider that advertises embedded authentication must actually verify it in `UnprotectFrame`;
- a provider that does not advertise embedded authentication must pass the separate proof check;
- no fallback to unauthenticated plaintext is permitted after a provider error.

Disabling authentication is suitable only for isolated tests or explicitly unsecured environments. It must not be the production default.

### 5.2 No provider / optional-auth mode

If authentication is deliberately disabled and no provider is configured, the Node may transport raw protocol frames according to the explicit configuration. This mode provides no cryptographic peer authentication, confidentiality, or cryptographic integrity. It must be visibly documented as unsecured and must never be inferred from an absent provider.

## 6. Concrete OpenSSL provider profile

The EventBus production implementation currently exposes `OpenSslSecurityProvider` as a concrete provider. Its documented profile uses OpenSSL 3.x, HMAC-SHA-256 authentication proofs, and AES-256-GCM protected frames.

This section records the expected security properties of that profile; the concrete implementation and its tests remain authoritative for actual behavior.

### 6.1 Credential model

A peer credential contains:

- a unique key identifier;
- a 256-bit symmetric key;
- a `notBefore` and `notAfter` validity interval;
- an explicit topic allowlist.

The same pairwise key is installed under the destination identity on the sender and under the source identity on the receiver. This directional mapping is essential: outbound encryption targets the destination record, while inbound decryption resolves the expected source record.

Key IDs must be unique and immutable. Rotation installs a new key under a new ID, activates it for new outbound frames, and retains old unexpired keys only for the bounded in-flight/retry overlap. Retiring the active key must be rejected until another key is active. Revocation must reject the peer immediately and cleanse in-memory key bytes.

### 6.2 Proof profile

The authentication proof is a versioned, bounded token containing the sender identity, key ID, issuance timestamp, a cryptographically random nonce, and an HMAC-SHA-256 value.

The proof must be bound to the expected peer context and validated using constant-time MAC comparison. It must be rejected if malformed, expired, not-yet-valid beyond the configured clock-skew allowance, associated with an unknown/revoked/expired key, or already consumed.

A fresh proof is required for every send attempt, including retries. Proofs are credentials and must not be logged, persisted in ordinary event records, exposed in diagnostics, or reused as application identifiers.

### 6.3 Protected-frame profile

The documented concrete profile uses AES-256-GCM with a 96-bit nonce and 128-bit authentication tag. The authenticated associated data binds the source identity, destination identity, topic, and complete envelope header. The envelope carries enough metadata to select the correct key and verify the embedded sender proof.

The receiver must not release plaintext until GCM authentication succeeds. A failed tag must not consume a valid single-use proof, because otherwise an attacker could invalidate a legitimate delivery using a corrupted ciphertext.

Authenticated encryption does not hide TCP connection metadata, packet sizes, timing, or routing information. Use TLS 1.3 with mutual certificate authentication at the network boundary when those properties or certificate-based endpoint identity are required.

### 6.4 Replay cache and process model

A process-local bounded proof replay cache can reject reuse within one provider instance. It does not coordinate separate processes or hosts that share an identity. Multi-process deployments must either coordinate replay state through an appropriately protected shared service or assign distinct cryptographic identities to each process.

The cache must not evict still-live replay entries merely to admit new unauthenticated work. When capacity is exhausted, fail closed and surface a bounded operational signal. The host must size the cache and proof validity window for expected legitimate throughput.

Transport sequence/high-watermark state is a separate control. It belongs to `PeerStateStore` and must remain durable where restart-safe replay protection is required. A cryptographically valid frame can still be a duplicate application delivery.

## 7. Credential provisioning, rotation, and revocation

The provider does not own a secret-management service. The host must:

- generate keys with a cryptographically secure random generator;
- provision pairwise credentials through an authenticated, confidential administrative channel;
- store keys in an OS-protected secret store or equivalent managed secret system;
- never commit production keys, passwords, proofs, certificates' private keys, or secret-store exports to source control;
- apply least privilege to provisioning and runtime access;
- define credential validity, rotation intervals, overlap windows, emergency revocation, and recovery procedures;
- audit credential installation, activation, retirement, and revocation without recording secret bytes;
- synchronize clocks using a trusted time source when timestamp-based proofs are enabled;
- securely back up and restore credentials and revocation state according to the deployment's recovery objectives.

Rotation procedure:

1. Generate a new independent key and never reuse an old key ID.
2. Provision the new key to both endpoints while the old key remains valid.
3. Verify both endpoints have the expected peer mapping, validity window, and topic policy.
4. Activate the new key for outbound traffic.
5. Keep the old key only for the documented in-flight and retry overlap.
6. Retire the old key after that overlap and any durable outbox retention requirement have elapsed.
7. Verify that old-key frames are rejected after retirement.

Compromise procedure:

1. Revoke the affected peer/key through the trusted control plane.
2. Stop accepting new work under the compromised identity.
3. Rotate affected pairwise credentials and investigate all dependent peers.
4. Review audit/operational signals for authentication, authorization, and replay anomalies.
5. Restore service only after the replacement credentials and policies are verified.

## 8. Resource limits and parser safety

Every provider is a network-facing parser and must treat all bytes and caller-supplied identifiers as hostile.

- Define maximum peer identity, topic, proof, envelope-header, ciphertext, and plaintext sizes.
- Validate all lengths before pointer arithmetic, allocation, or cryptographic calls.
- Use overflow-safe size calculations.
- Reject truncated input, trailing data where the format does not permit it, unsupported versions, invalid key identifiers, and malformed encodings.
- Bound key records, peer records, authorization entries, replay entries, and any temporary buffers.
- Avoid unbounded work while holding global provider locks.
- Do not allow a single peer to exhaust memory or block unrelated peers.
- Clear temporary key copies, MAC buffers, and other sensitive intermediate state using an appropriate secure-cleansing primitive.
- Use RAII for OpenSSL resources and ensure every failure path releases contexts and cleanses temporary secret material.
- Do not use assertions as validation for untrusted network input.

The configured maximum frame size must be enforced both before protection and after protection/decryption, because cryptographic envelopes add overhead and plaintext may be smaller than ciphertext framing.

## 9. Concurrency, cancellation, and failure isolation

A provider must document whether calls may execute concurrently and must be safe under the concurrency pattern permitted by Node.

At minimum:

- credential lookup, rotation, retirement, and revocation must be synchronized;
- replay detection must be atomic so two concurrent deliveries cannot both consume the same proof;
- authorization updates must not race into an inconsistent allow decision;
- key material must not be read after revocation/retirement has invalidated it;
- slow or failed cryptographic operations must not leave provider locks held indefinitely;
- no callback into application code should execute while internal credential/replay locks are held;
- diagnostics must be thread-safe and must not leak secret values.

The current interface is synchronous and does not carry a cancellation token or deadline. A provider must therefore keep operations bounded. If asynchronous or cancellable cryptographic operations become necessary, evolve the interface explicitly rather than silently ignoring caller deadlines.

## 10. Diagnostics and observability

Operational telemetry should distinguish, where safely possible:

- authentication rejection;
- authorization denial;
- malformed proof or envelope;
- unknown, expired, or revoked key;
- replay rejection;
- AEAD integrity failure;
- frame-size/limit rejection;
- key activation, retirement, and revocation;
- provider initialization or OpenSSL failure.

Diagnostics must be useful without becoming a side channel. Never log raw proofs, key bytes, plaintext frames, ciphertext authentication tags, private-key material, or unredacted payloads. Avoid returning detailed cryptographic internals to an unauthenticated remote peer. Externally visible errors may be intentionally generic while protected local telemetry records a safe reason code.

The base interface currently reports errors through a string for frame operations and booleans for several policy checks. Callers must not infer a precise failure category from an empty or implementation-specific message. If richer diagnostics are added, use a structured, stable error model without adding logging or telemetry dependencies to this header.

## 11. Transport and TLS boundary

The provider protects event frames. It does not:

- authenticate a TCP connection by itself;
- encrypt TCP headers, addresses, packet sizes, or timing;
- provide a TCP listener or ingress-session manager;
- issue or validate X.509 certificates, CRLs, or OCSP responses unless a future provider explicitly implements that responsibility;
- replace network segmentation, firewall policy, rate limits, or ingress admission controls.

The documented `TcpTransport` is a TCP client transport. Inbound connections require a separately owned ingress service and per-connection transport adapter. That service must not dispatch raw or merely length-valid frames to the EventBus.

Use mTLS 1.3 in addition to frame protection when network-level certificate identity, connection authentication, or metadata confidentiality is required. The host must validate certificate chains, names, validity, trust anchors, and revocation policy through the TLS subsystem. Do not claim those properties from `SecurityProvider` unless the selected implementation explicitly provides them.

## 12. Testing and verification contract

A production-quality provider and its Node integration must be tested at several layers.

### 12.1 Interface and policy tests

- missing provider with authentication required;
- provider without embedded authentication;
- provider with embedded authentication;
- inbound and outbound identity direction;
- allowlisted and denied topics;
- empty, oversized, malformed, and non-canonical identities;
- authorization changes and peer revocation;
- base defaults fail closed;
- provider errors never fall back to plaintext acceptance.

### 12.2 Cryptographic tests

- valid proof and valid protected frame;
- invalid MAC and modified proof fields;
- altered ciphertext, tag, nonce, header, source, destination, and topic;
- wrong local destination;
- unknown key ID, expired key, not-yet-valid key, retired key, and revoked peer;
- proof timestamp at and beyond skew boundaries;
- repeated proof and concurrent replay attempts;
- nonce-generation failure and OpenSSL operation failure;
- key rotation overlap and retirement;
- key cleansing paths where testable without exposing key bytes.

### 12.3 Parser and resource tests

- empty and truncated proof/envelope at every field boundary;
- maximum valid and one-byte-over-limit inputs;
- integer/length overflow attempts;
- unsupported version and trailing bytes;
- oversized protected output and oversized decrypted output;
- replay-cache saturation;
- peer/key/topic quota exhaustion;
- malformed input fuzzing and property-based tests.

### 12.4 Node integration tests

- authenticate before accepting a non-embedded proof path;
- embedded proof is verified during unprotection;
- authorize before payload dispatch;
- no plaintext reaches the consumer after any failed check;
- transport receives only protected bytes when protection is enabled;
- corrupted ciphertext does not consume a legitimate proof;
- duplicate sequence and replayed frame are rejected;
- durable sequence state survives restart;
- failed transport send does not falsely advance in-memory success state;
- cancellation and shutdown do not deadlock provider or Node locks.

Tests must use deterministic test credentials only within test fixtures. Production secrets must never be embedded in tests, examples, snapshots, or benchmark data. Cryptographic tests should verify properties and rejection behavior, not assert a fixed ciphertext for a random nonce.

## 13. Build and dependency contract

The EventBus CMake target owns the OpenSSL Crypto dependency and exposes the public include directory. The security abstraction header itself must remain implementable using standard C++20 types and must not include OpenSSL headers.

Concrete OpenSSL implementation details belong in `OpenSslSecurityProvider.hpp/.cpp`. The EventBus target currently requires OpenSSL 3.0 Crypto and links `OpenSSL::Crypto`. Consumers should use the exported EventBus target rather than manually reconstructing transitive cryptographic link dependencies.

Do not add OpenSSL implementation types to the provider-neutral header. Do not make the public abstraction depend on a platform-specific secret store, network stack, or TLS library.

## 14. Compatibility and evolution rules

The interface is a public C++ API. Changes must preserve source and binary compatibility where the project promises it.

- Keep the base class destructor virtual.
- New virtual functions require careful ABI/versioning review because they change the vtable contract.
- Prefer additive, explicitly versioned capability/result types where practical.
- Do not change the meaning of existing methods without documenting the migration.
- Do not make a compatibility default more permissive.
- Do not turn a failed security operation into success to preserve old tests.
- Any new provider capability must state exactly which security guarantee it adds and how Node enforces it.
- Any new wire-format field must be versioned and authenticated.

The default behavior of the abstraction must remain conservative. Compatibility must never silently weaken a production security boundary.

## 15. Explicit non-goals

This header is not:

- a key vault or key-management server;
- a certificate authority or PKI implementation;
- a TLS socket wrapper;
- a TCP listener, connection manager, or ingress server;
- a topic registry or application authorization database;
- a durable replay database;
- a distributed consensus mechanism;
- an event serializer, schema registry, or payload validator;
- a guarantee of exactly-once business processing;
- a replacement for host-level isolation, monitoring, patching, or incident response.

These responsibilities must remain with their designated owners and integrate through explicit contracts.

## 16. Acceptance criteria

The security abstraction and its consumers satisfy this specification only when all of the following are true:

1. Authentication, authorization, integrity, confidentiality, and replay protection are distinct, explicit guarantees.
2. Inbound and outbound peer identity directions are unambiguous.
3. A provider's embedded-authentication capability is truthful and enforced by Node.
4. Frame protection binds source, destination, topic, and security-relevant metadata.
5. Plaintext is returned only after complete cryptographic verification.
6. Invalid, expired, revoked, malformed, oversized, unauthorized, and replayed inputs fail closed.
7. Credential provisioning, rotation, retirement, and revocation have an operationally safe lifecycle.
8. Mutable provider state and replay checks are concurrency-safe and bounded.
9. The transport never becomes the source of trust merely because a connection succeeded.
10. Durable sequence state remains separate from cryptographic proof replay state.
11. Diagnostics expose useful safe reason categories without leaking secrets.
12. Unit, adversarial, fuzz, concurrency, and Node integration tests exercise both acceptance and rejection paths.
13. The provider-neutral header remains independent of concrete cryptographic libraries and platform services.
14. Documentation and implementation make no security claim that the selected provider or deployment does not actually satisfy.

## 17. Related implementation files

| Path | Relationship |
|---|---|
| `include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp` | Provider-neutral security interface documented here |
| `include/GPlatform/Events/Distributed/OpenSslSecurityProvider.hpp` | Concrete OpenSSL provider API and credential model |
| `src/Distributed/OpenSslSecurityProvider.cpp` | Proof parsing, key lifecycle, HMAC, AEAD, replay handling |
| `include/GPlatform/Events/Distributed/DistributedEventNode.hpp` | Security invocation and transport/protocol ordering |
| `include/GPlatform/Events/Distributed/DistributedEventConfig.hpp` | Authentication requirement and frame/peer limits |
| `include/GPlatform/Events/Distributed/DistributedEventProtocol.hpp` | Versioned frame structure and integrity validation |
| `src/Distributed/DistributedEventProtocol.cpp` | Frame encoding and decoding |
| `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` | Byte transport abstraction |
| `include/GPlatform/Events/Distributed/PeerStateStore.hpp` | Durable peer sequence and processed-event state |
| `tests/DistributedSecurityProviderTests.cpp` | Concrete provider and Node security integration tests |
| `tests/DistributedEventTests.cpp` | Distributed Node and protocol behavior tests |
| `SECURITY.md` | Deployment security and credential operations |
| `DISTRIBUTED_TRANSPORT.md` | TCP topology and ingress ownership boundary |
| `CMakeLists.txt` | EventBus target and OpenSSL Crypto dependency |

## 18. Final engineering rule

Treat every distributed frame as hostile until the security provider and protocol boundary have accepted it. Treat every credential as secret, every peer claim as untrusted, every authorization decision as explicit, and every failure as a rejection unless a documented policy says otherwise.

The purpose of this abstraction is not to make network traffic merely harder to inspect. It is to make trust decisions explicit, testable, bounded, auditable, and impossible to bypass accidentally through the EventBus integration.
