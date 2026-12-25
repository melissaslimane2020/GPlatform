# Distributed Event Configuration — Architecture, Contract, and Production Engineering Guide

## 1. Purpose and normative status

This document defines the intended production contract for `include/GPlatform/Events/Distributed/DistributedEventConfig.hpp`. It specifies what the public configuration must guarantee, how its values are interpreted and validated, and how it relates to the protocol, node, security, transport, and durable peer-state components.

This is a design and conformance specification. A requirement documented here is not, by itself, proof that every implementation path already enforces it. Implementation and tests must be aligned before a capability is advertised as production-ready.

The header belongs to **Level 1 — Foundation / EventBus**, in `GPlatform::Events::Distributed`. Its responsibility is to define validated policy values for a distributed-event node. It is not a network transport, listener, security provider, serializer, durable store, retry worker, or application deployment manager.

The governing principle is simple: configuration is an explicit, validated resource and security policy, not a loose collection of hints whose meaning changes between call sites.

## 2. Architectural position and ownership

A distributed event path crosses several independent contracts:

```text
Application / deployment configuration
        |
        v
Distributed::Config                 node-level policy and resource budgets
        |
        +--------------------------+
        |                          |
        v                          v
Distributed::Node              Transport configuration
        |                          |
        |                          v
        |                     TCP client / other transport
        |
        +--> SecurityProvider       identity, authentication, authorization,
        |                           frame protection and verification
        |
        +--> Frame protocol         bounded framing, version and integrity
        |
        +--> PeerStateStore         durable sequence and processed-event state
        |
        v
Event envelope / application integration
```

The configuration header owns only policy values meaningful at the distributed-node boundary and deterministic validation of those values.

| Component | Owns | Must not be owned by Config |
|---|---|---|
| `DistributedEventConfig.hpp` | Node-level limits, timeout policy, security requirement, validation | Sockets, credentials, event payloads, persistence, retries |
| `DistributedEventNode.hpp` | Applying node policy to send/receive, peer admission, sequence checks | Socket-specific options or application business policy |
| `DistributedEventProtocol.hpp/.cpp` | Frame layout/version, sequence representation, integrity, encode/decode bounds | Authentication, authorization, connection lifecycle |
| `DistributedEventTransport.hpp` | Transport abstraction, send/receive/close, cancellation/deadline hand-off | Peer identity policy, event schema, durable processing |
| `TcpTransport.hpp/.cpp` | TCP client endpoint, connect/I/O behavior, socket lifecycle and TCP-specific limits | Node-wide peer quota or event authorization |
| `DistributedEventSecurity.hpp` and providers | Authentication, topic authorization, proof validation, frame protection | Generic node resource limits |
| `PeerStateStore.hpp/.cpp` | Durable replay/sequence state, processed identities, retention and recovery | Network I/O |
| Outbox sender/retry worker | Durable sender workflow and retry orchestration | Redefining node configuration semantics |

The header must remain independent of higher-level GPlatform systems. It may use standard-library types and narrowly scoped distributed-event constants, but must not depend on Studio, project management, rendering, media, or other higher-level domains.

## 3. Public API and field semantics

The public surface is intentionally small:

- `GPlatform::Events::Distributed::Config`
- `Config::Valid() const noexcept`

The configuration is a value snapshot copied into the node at construction. Callers must finish configuring it before node construction. The effective policy must not change through an external alias or mutable global setting after construction.

The structure should remain a value type: no owning raw pointers, hidden background threads, implicit environment/file-system reads, network access during validation, secret material, or process-global mutable state.

### 3.1 Public fields

| Field | Intended meaning | Required interpretation |
|---|---|---|
| `maxFrameBytes` | Maximum complete encoded frame accepted or emitted by the node | Includes protocol header and bytes presented at the node/transport boundary; must agree with protocol and selected transport limits |
| `maxPeerStates` | Maximum distinct remote peer identities for which the node retains transport/replay state | Count a peer once across topics and send/receive directions; not a connection, topic, or processed-event count |
| `timeout` | Default node-operation time budget | Positive bounded duration used to derive an absolute monotonic deadline; must be enforced, not decorative |
| `requireAuthentication` | Whether authenticated peer identity is mandatory | When true, a usable security provider and successful authentication path are mandatory; absence/failure is fail-closed |

Defaults are conservative starting points, not universal deployment recommendations. Hosts should choose values from measured payload sizes, peer population, latency objectives, storage capacity, and threat model.

### 3.2 Frame-size semantics

`maxFrameBytes` is a complete-frame ceiling, not a payload-only ceiling. It bounds the fixed protocol header, encoded payload, and any authenticated/encrypted representation handed to the transport. The corresponding inbound frame must be bounded before expensive decoding or allocation.

The minimum valid value must be at least the protocol's declared fixed header size (`FrameHeaderSize`). The maximum must be an explicit implementation-wide ceiling supported by the parser, transport, and memory budget.

The unprotected frame and the post-protection representation must both be checked. On receive, the raw protected frame and the unprotected frame must both be bounded. A transport with a stricter maximum makes the effective limit the smaller value. Contradictory limits must be rejected or resolved explicitly; frames must never be silently truncated.

### 3.3 Peer-state semantics

`maxPeerStates` bounds distinct peer identities retained by node-level in-memory transport/replay bookkeeping and admission logic. One peer using many topics still consumes one peer slot, although topic-specific sequence records may have separate quotas.

The value must be reconciled with durable `PeerStateStore` admission limits. A configuration that permits more peers than its selected durable store can admit is invalid unless a documented non-durable mode with equivalent bounded in-memory behavior is deliberately selected.

Reject a new peer before inserting state or starting work that assumes admission. Rejection must not evict another peer, erase a high-water mark, or weaken replay protection. Peer removal is an explicit administrative/security operation, never an automatic quota-pressure response.

This limit does not replace independent limits for active connections/sessions, topics per peer, processed-event scopes, retained event identities, retained peer-state bytes, pending outbox entries, or concurrent operations. Those budgets belong to their respective owners.

### 3.4 Timeout semantics

`timeout` is a bounded operation budget measured with `std::chrono::steady_clock`, never wall-clock time. At operation start, derive one absolute deadline:

```cpp
const auto deadline = std::chrono::steady_clock::now() + config.timeout;
```

Every phase consumes the same budget. Waiting for a serialization gate, authentication/protection, connection, writing, reading, and protocol processing must not each restart a fresh timeout.

The operation stops when cancellation is requested or the absolute deadline expires. Transport implementations should interrupt in-flight I/O when possible. A fallback that only checks before and after a blocking call is weaker and must not be described as a hard deadline.

Keep timeout scopes distinct:
- A node-operation deadline bounds the complete node operation.
- A transport connect timeout bounds connection establishment.
- A transport I/O timeout bounds the transport I/O phase when used independently.
- An ingress service separately bounds accept, handshake, frame-header, frame-body, idle, and shutdown phases.

Do not claim that the generic node timeout controls server-side accept/handshake behavior owned by an ingress service. When node and transport deadlines coexist, the earlier absolute deadline wins. No operation may turn timeout into success, continue invisibly in the background, or commit success after its caller's deadline expires.

## 4. Validation contract

`Config::Valid()` must be deterministic, side-effect-free, allocation-free where practical, and `noexcept`. It must validate complete and cross-component constraints, not merely non-zero values.

At minimum it must prove:

1. `maxFrameBytes` is at least the protocol header size and no greater than the documented global ceiling.
2. `maxPeerStates` is positive and within the supported node peer-state ceiling.
3. `maxPeerStates` is compatible with the selected durable peer-state implementation and its admission limits.
4. `timeout` is positive and no greater than a documented maximum operation duration.
5. Values can be safely converted to downstream API units and types.
6. Derived byte/time arithmetic is overflow-safe.
7. Authentication policy can be satisfied by the selected security configuration.
8. Cross-component limits do not contradict each other.

Validation rejects invalid values. It must not silently clamp, normalize, repair, or replace caller values with defaults. If a host wants normalization, it must be a separate explicit operation whose result can be inspected and logged.

### 4.1 Construction behavior

A node built with invalid configuration must not become partially usable. Prefer validating before acquiring external resources. The construction boundary must either reject invalid configuration explicitly (ideally with a structured validation result or documented exception), or expose an invalid state that makes every operation fail before touching transport, security, or durable state.

Failed configuration must not leave sockets, worker threads, journal handles, or partially admitted peer records behind.

### 4.2 Error reporting

A boolean validator is useful for simple call sites but does not explain why a configuration is invalid. A production diagnostic path should identify the failed field and stable error category without exposing credentials or sensitive deployment details.

If a richer validation API is added, retain `Valid()` as a compatibility convenience delegating to the same rules. There must be one source of truth, not competing validators that drift.

## 5. Security policy

Distributed traffic crosses a trust boundary. Security configuration must be explicit and fail-closed.

When `requireAuthentication` is true:
- a non-null, operational `SecurityProvider` is required;
- outbound peer authentication and topic authorization succeed before protected data is sent;
- inbound authentication and topic authorization succeed before a frame is exposed to application processing;
- frame integrity/authenticated decryption completes before decoded data is trusted;
- a successful TCP connection is never treated as peer authentication;
- authentication, authorization, proof, decryption, or integrity failure never falls back to plaintext;
- diagnostics never contain proof bytes, keys, plaintext payloads, or other secrets.

When authentication is explicitly disabled, that is an intentional insecure deployment profile, not an implicit fallback. It should require deliberate host-level opt-in, be visible in diagnostics, and be prohibited where deployment policy requires authenticated peers or sensitive event classes.

The config value must not contain private keys, shared secrets, bearer tokens, certificate contents, or authentication proofs. Those belong to credential/security-provider ownership and secret-management systems.

The EventBus frame-security provider does not automatically provide transport-metadata confidentiality or replace TLS/mTLS. Network deployments requiring endpoint-metadata protection must use an appropriately secured transport topology.

## 6. Relationship with transport configuration

Node configuration and transport configuration solve different problems. `Distributed::Config` governs node-wide behavior. `TcpTransportConfig` governs one outbound TCP client transport, including endpoint, socket options, and transport I/O settings.

Integration rules:
- Node frame limits must be compatible with transport frame limits; the effective limit is the stricter bound.
- Node deadlines must be propagated to cancellable transport operations.
- A transport timeout must not extend the caller's earlier node deadline.
- TCP host, port, keep-alive, and no-delay settings remain in `TcpTransportConfig`.
- TCP client capability must not be mistaken for listener/server capability.
- Inbound TCP deployments require a separately owned ingress service with bounded admission, framing, authentication, deadlines, and shutdown.

Do not add TCP-specific fields to generic node configuration merely because TCP is the current transport. Future transports should be usable without changing node-policy semantics.

## 7. Resource and denial-of-service boundaries

Every externally influenced quantity must be bounded before it causes proportional allocation, map growth, storage growth, or blocking work.

| Resource | Required protection |
|---|---|
| Encoded frame bytes | Reject oversized frames before full payload allocation |
| Protected frame bytes | Bound security-provider output as well as input |
| Distinct peer identities | Enforce peer admission before state insertion |
| Topics per peer | Enforce quota in the component owning topic state |
| Durable peer-state bytes | Respect store-level byte quotas and recovery rules |
| Processed-event identities | Bounded retention with durable high-water marks |
| Active sockets/sessions | Enforce transport or ingress admission limits |
| Concurrent sends/receives | Bound serialization, waiting, and worker occupancy |
| Operation duration | Monotonic deadlines and cancellation |
| Diagnostics | Bound error text; never serialize secrets or full payloads |

Quota exhaustion is an explicit admission failure. It must not trigger unbounded retries, silent eviction of security state, silent payload truncation, or unbounded waiting. The config header should not duplicate every lower-level quota; it documents the node-level budget and compatibility constraints between owners.

## 8. Lifecycle, concurrency, and immutability

Configuration is validated before external work begins and remains logically immutable for the node lifetime.

- Construct the node with a complete configuration snapshot.
- Validate dependencies and limits before starting operations.
- Do not expose a mutable reference to the node's internal configuration.
- Do not mutate global defaults after node construction.
- If runtime reconfiguration is added, implement explicit atomic policy replacement with validation, versioning, and defined treatment of in-flight operations.
- Do not change timeout, frame ceiling, authentication mode, or peer quota halfway through an operation.
- Shutdown prevents new operations, cancels or drains existing work under a bounded policy, and closes transport through its owner.
- Concurrent calls to `Valid()` are race-free because validation has no side effects.

The config value does not own the lifecycle of `Transport`, `SecurityProvider`, or `PeerStateStore`. Those dependencies have their own lifetime contracts.

## 9. Compatibility and evolution

This public configuration type is part of the installed EventBus API. Changes require source-compatibility and ABI review.

1. Preserve the meaning of released fields.
2. Do not silently change defaults in ways that weaken security or materially increase resource use.
3. Add fields only for genuinely node-wide policy with a clear owner.
4. Document each field's unit, default, valid range, and operational consequence.
5. Provide migration guidance when a new field changes construction behavior.
6. Keep transport-specific options in transport-specific types.
7. Avoid platform-specific types in generic public configuration.
8. Never serialize the native C++ struct directly as a wire or persistence format.
9. If configuration persistence is added, define an independent versioned schema with explicit migration and secret redaction.
10. Keep validation and documentation synchronized across supported compiler/platform profiles.

Do not add a field merely to expose an implementation detail. It must express stable policy that callers understand and the owning component can enforce.

## 10. Diagnostics and observability

At startup, hosts should be able to report a redacted effective-policy summary:
- effective maximum frame bytes;
- configured peer-state ceiling;
- effective operation timeout;
- whether peer authentication is required;
- whether durable peer state is enabled;
- selected transport and its effective frame/I/O bounds;
- validation outcome and any stricter downstream limit.

Runtime diagnostics distinguish invalid configuration, frame-too-large, peer-quota-exhausted, timeout, cancellation, authentication failure, authorization failure, transport failure, and durable peer-state failure.

Never log proof material, keys, plaintext payloads, or full untrusted frames. Peer identifiers and topics may themselves be sensitive; apply host classification and redaction policy.

Metrics describe enforced behavior, not merely configured values. Useful measurements include accepted/rejected peer admissions, frame-size rejections, deadline expirations, cancellations, authentication/authorization failures, and transport errors.

## 11. Usage pattern

The following illustrates the intended construction boundary using the current public field names. It is not a substitute for supplying a real transport, security provider, and durable-state policy.

```cpp
#include <GPlatform/Events/Distributed/DistributedEventConfig.hpp>
#include <stdexcept>

using GPlatform::Events::Distributed::Config;

Config MakeDistributedConfig()
{
    Config config;
    config.maxFrameBytes = 1024u * 1024u;
    config.maxPeerStates = 256;
    config.timeout = std::chrono::milliseconds{3000};
    config.requireAuthentication = true;

    if (!config.Valid()) {
        throw std::invalid_argument("Invalid distributed EventBus configuration");
    }
    return config;
}
```

The caller must then construct the node with dependencies satisfying the selected policy. When authentication is required, a valid security provider is mandatory. If durable replay protection is required by deployment policy, supply a healthy `PeerStateStore`; a memory-only fallback must never be described as durable.

Do not set a larger node frame ceiling than the selected transport/security path can carry. Do not set a peer limit above the actual store admission limit.

## 12. Required verification strategy

Tests must assert observable behavior, not merely that a default-constructed object returns true.

### 12.1 Unit and boundary tests
- Default configuration is valid and defaults are documented.
- Frame size below the protocol header is rejected; the exact minimum boundary is tested.
- Frame size above the global ceiling is rejected.
- Zero peer capacity and values at/above the supported maximum are tested.
- Zero, negative, and excessively large timeouts are rejected.
- Duration conversion and deadline arithmetic do not overflow.
- Repeated validation is deterministic and side-effect-free.
- Invalid values are never silently clamped or rewritten.

### 12.2 Cross-component contract tests
- Node and protocol agree on the complete frame-size limit.
- Protected-frame expansion cannot exceed the effective limit.
- TCP and node limits are reconciled before traffic starts.
- Node deadlines propagate to cancellable transport operations.
- The earlier of node and transport deadlines is honored.
- Durable peer-store capacity is compatible with node peer admission.
- A new peer is rejected before state mutation when quota is full.
- A peer using multiple topics consumes one peer slot.
- Quota rejection never evicts another peer's replay state.

### 12.3 Security tests
- Authentication-required configuration rejects a missing provider.
- Invalid proofs and unauthorized topics are rejected.
- Authentication failure never falls back to plaintext.
- Explicit unauthenticated mode is observable and cannot be selected accidentally by default.
- Security-provider output is checked against the frame ceiling.
- Diagnostics never emit proofs, keys, or plaintext payloads.

### 12.4 Lifecycle, cancellation, and concurrency tests
- A send waiting on its serialization gate exits on deadline or cancellation.
- Transport operations observe the caller's absolute deadline.
- Concurrent operations cannot bypass configured limits.
- Shutdown prevents new work and releases blocked operations within contract.
- Caller-owned aliases cannot mutate a constructed node's policy.
- Concurrent `Valid()` calls are race-free.

### 12.5 Integration and resilience tests
- A real node/transport/security-provider combination enforces the configured maximum.
- Oversized inbound frames are rejected before unbounded allocation.
- Oversized protected outbound frames are rejected before transport write.
- Restart preserves durable peer sequence/replay guarantees.
- Store quota exhaustion is surfaced without destructive eviction.
- Misconfigured deployments fail before application traffic is accepted.
- Process-level tests exercise deadlines under connection failure and slow-peer behavior.

The EventBus test suite has dedicated distributed test areas for node behavior, reliability, TCP transport, security, and process integration. Configuration-specific assertions belong with the closest owner tests and must be included in the regular EventBus test profile. Manual workflows are not a substitute for deterministic test coverage.

## 13. Implementation conformance checklist

- [ ] Every field has one unambiguous unit and meaning.
- [ ] Defaults are documented and intentionally conservative.
- [ ] Validation covers ranges and cross-component constraints.
- [ ] Validation is deterministic, side-effect-free, and `noexcept`.
- [ ] Invalid configuration is rejected before external work begins.
- [ ] Frame limits include the complete encoded/protected frame.
- [ ] Peer capacity is distinct from connection, topic, and event-identity quotas.
- [ ] Node peer limits are compatible with durable peer-store limits.
- [ ] Operation deadlines use `steady_clock` and propagate end to end.
- [ ] Cancellation and timeout are distinct observable outcomes.
- [ ] Authentication-required mode fails closed.
- [ ] Insecure mode requires deliberate opt-in and is visible.
- [ ] TCP-specific policy remains in `TcpTransportConfig`.
- [ ] No secrets or payloads are stored in configuration or diagnostics.
- [ ] The configuration snapshot is immutable for the node lifetime.
- [ ] Unit, boundary, cross-component, security, lifecycle, and integration tests cover the contract.
- [ ] Public API and package compatibility are reviewed for every change.

## 14. Explicit non-goals

This header must not define or serialize event envelopes; define frame magic, wire version, checksum, or byte order; create TCP sockets or listen for inbound connections; store peer credentials or cryptographic keys; authenticate or authorize peers itself; persist sequence numbers or deduplication identities; retry deliveries or manage an outbox; schedule background maintenance; decide application retention/classification; or change EventBus routing and consumer transaction semantics.

These responsibilities remain with their dedicated owners. Keeping configuration narrow prevents duplicated policy, circular dependencies, and security behavior that differs between transports.

## 15. Final architectural rule

`DistributedEventConfig.hpp` is the single explicit node-level policy boundary for distributed EventBus operation. Its values must be validated before use, enforced by the components that own the corresponding behavior, and reconciled with protocol, transport, security, and durable-state limits.

A configuration is not production-ready merely because its fields contain plausible values. It is production-ready only when every configured limit and policy has a clear owner, an observable enforcement point, deterministic failure behavior, and regression tests proving that the limit cannot be bypassed.
