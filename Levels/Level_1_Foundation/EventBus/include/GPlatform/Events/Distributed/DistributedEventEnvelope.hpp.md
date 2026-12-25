# Distributed Event Envelope — Normative Contract and Engineering Specification

## 1. Purpose and status

This document defines the required production contract for:

`include/GPlatform/Events/Distributed/DistributedEventEnvelope.hpp`

It specifies what this public header and its codec are required to provide as a stable part of GPlatform's distributed EventBus architecture. It is a normative design target, not a claim that every requirement below is already implemented or that the current source has been verified against every requirement.

The envelope is the transport-independent, serialized representation of one logical EventBus event when that event crosses a process or machine boundary. It carries the event identity, ordering context, schema identity, provenance, routing context, tracing context, classification metadata, and opaque event payload.

The envelope is not itself a network frame, acknowledgement, security token, durable record, retry command, or business transaction. Those concerns have separate owners.

## 2. Architectural position

A distributed event delivery has several distinct layers:

```text
Domain operation / producer transaction
                |
                v
EventBus event contract and EventId
                |
                v
EventOutbox
  durable outgoing intent
                |
                v
DistributedOutboxSender
  maps OutboxEvent to EventEnvelope
                |
                v
EventEnvelope codec                  THIS CONTRACT
  deterministic bounded representation
                |
                v
Distributed frame protocol
  frame header, sequence, integrity
                |
                v
SecurityProvider
  peer authentication, authorization,
  authenticated protection of frame data
                |
                v
Transport
  byte delivery, connection and I/O lifecycle
                |
                v
Remote Distributed::Node
                |
                v
Envelope decode and contract validation
                |
                v
Schema registry / application consumer
                |
                v
Business processing + durable commit
                |
                v
PeerStateStore / processing acknowledgement
```

The diagram describes responsibility boundaries, not a promise that every deployment has all components enabled.

### 2.1 Ownership boundaries

| Component | Owns | Must not be moved into the envelope |
|---|---|---|
| `DistributedEventEnvelope.hpp` | Event envelope value, metadata invariants, bounded envelope encoding and decoding | Socket I/O, peer authentication, encryption, persistence, retry scheduling, consumer execution |
| `EventId.hpp` | Logical event identity type and ID generation | Distributed transport sequence allocation |
| `DistributedEventProtocol.hpp/.cpp` | Frame header, frame version, frame sequence, frame integrity and frame codec | Business event schema or durable processing result |
| `DistributedEventNode.hpp` | Peer/topic validation, security-provider integration, transport interaction and frame replay checks | Application-level event interpretation and business commit |
| `DistributedEventSecurity.hpp` and providers | Authentication, authorization, authenticated protection and key/security policy | Event schema evolution |
| `DistributedEventTransport.hpp` / transport implementations | Bounded byte transfer and transport lifecycle | Event identity or application deduplication |
| `DistributedOutboxSender.hpp` | Mapping a durable `OutboxEvent` into an envelope and frame | Redefining event identity or acknowledgement semantics |
| `EventOutbox.hpp` | Durable outgoing intent and sender-side acknowledgement state | Remote consumer processing |
| `PeerStateStore.hpp` | Durable peer sequence and processed-event state | Envelope serialization |
| `DistributedEventAcknowledgement.hpp` | Processing acknowledgement identity and codec | Replacing the original event envelope |
| Event schema registry / application consumer | Schema meaning, compatibility and business behavior | Transport framing or peer security |

The envelope codec must remain a small Level 1 Foundation capability. It must not acquire dependencies on Level 2 or higher application systems.

## 3. Design principles

The implementation and all integrations must follow these principles:

1. **Stable meaning:** the same logical event has the same meaning regardless of whether it is delivered locally or remotely.
2. **Identity preservation:** serialization must preserve the original `EventId`; it must never silently generate a replacement ID.
3. **Explicit ordering:** event sequence is metadata supplied by the owning delivery/outbox contract. Wall-clock timestamps are not a substitute for sequence ordering.
4. **Schema-first interpretation:** the envelope identifies a schema version; it does not define or dynamically infer the business schema from arbitrary payload bytes.
5. **Opaque payload:** the envelope codec transports payload bytes without interpreting application-specific structures.
6. **Bounded input and output:** every string, payload, and complete encoded envelope is subject to explicit size limits.
7. **Fail closed:** malformed, unsupported, truncated, oversized, or semantically invalid input is rejected.
8. **Transactional codec behavior:** failed encoding or decoding must not expose a partial output as if it were valid.
9. **Deterministic wire representation:** equivalent envelope values produce identical bytes under the same wire version and encoding policy.
10. **Compatibility by policy:** supported wire versions and migration rules are explicit; unknown versions are never guessed.
11. **No implicit trust:** envelope metadata is untrusted input until the surrounding frame security and application authorization boundaries have succeeded.
12. **No false delivery guarantees:** successful encoding or transport write does not mean that a remote consumer committed the event.

## 4. Public API and value model

The public namespace is:

`GPlatform::Events::Distributed`

The public value type is `EventEnvelope`. Its public fields represent the following logical groups.

### 4.1 Event identity and ordering

| Field | Required contract |
|---|---|
| `id` | Non-zero `GPlatform::Events::EventId`. It is the stable identity of the original logical event. |
| `sequence` | Non-zero unsigned 64-bit delivery sequence in the sequence scope defined by the producer/outbox and peer/topic contract. It is not a timestamp and must not be regenerated during retries. |
| `correlationId` | Optional correlation identifier connecting related operations or events. Zero means absent only if that convention is retained consistently by the producer and consumer contracts. |
| `causationId` | Optional identifier of the event or command that directly caused this event. Zero means absent only under the same explicit convention. |

An event ID and a transport sequence are different concepts. An event ID identifies the logical event. A sequence supports ordering and replay policy within a declared scope. A retry must preserve both values.

The codec must not claim global ordering across peers or topics. Ordering guarantees belong to the sender, partitioning, transport and receiver contracts.

### 4.2 Schema identity

| Field | Required contract |
|---|---|
| `type` | Non-empty, stable event type name. It should be a qualified identifier owned by the system that defines the event contract. |
| `schemaVersion` | Non-zero version of the event payload schema/contract. It is distinct from the envelope wire-format version. |

The envelope wire version answers: “How are these envelope bytes encoded?”

The schema version answers: “How should the payload for this event type be interpreted?”

These versions must never be conflated. A wire-format upgrade must not silently change the business meaning of an event, and a payload schema upgrade must not be represented as a new envelope wire version unless the byte layout itself changes.

### 4.3 Time and provenance

| Field | Required contract |
|---|---|
| `createdAtUnixMs` | Event creation time in Unix epoch milliseconds. A documented zero/unknown convention may be used where creation time is unavailable. |
| `publishedAtUnixMs` | Time at which the event was published or entered the relevant outgoing delivery path, in Unix epoch milliseconds. A documented zero/unknown convention may be used where unavailable. |
| `source` | Optional logical origin, such as a subsystem or producer location. It is descriptive metadata, not an authenticated identity. |
| `producerId` | Stable logical producer identity, subject to the producer identity registry/policy. It must not be trusted as proof of peer identity. |

Timestamps are descriptive. Clock skew, clock correction and differing machine clocks mean they cannot establish a reliable total order across machines. Consumers requiring order must use the sequence/partition contract.

Timestamp conversion must preserve the full signed 64-bit value without overflow or implementation-dependent reinterpretation.

### 4.4 Scope and routing metadata

| Field | Required contract |
|---|---|
| `tenantId` | Optional tenant scope, when the event contract is tenant-aware. |
| `workspaceId` | Optional workspace scope. |
| `projectId` | Optional project scope. It must remain distinct from tenant and workspace identifiers. |
| `channel` | Optional logical channel/category used by the application routing contract. It is not a network socket or transport endpoint. |
| `partitionKey` | Optional stable partition/deduplication key. Its meaning and normalization must be defined by the event owner. |
| `idempotencyKey` | Optional application idempotency token. It is not a replacement for `EventId` and does not itself guarantee exactly-once processing. |

Routing metadata is advisory input to authorized application routing. A receiver must validate it against its own tenant, project, topic and consumer policy. A remote sender cannot grant itself access by placing an allowed-looking value in the envelope.

The partition key must be stable across retries of the same logical delivery. If partitioning changes, the migration must define how ordering and deduplication state are preserved.

### 4.5 Trace context

| Field | Required contract |
|---|---|
| `traceFlags` | Trace options represented by a documented bit mask. Unknown/reserved bits must be handled according to the selected wire-version policy. |
| `traceIdHex` | Optional trace identifier in the canonical representation required by the tracing integration. |
| `spanId` | Optional span identifier for the operation that produced or transmitted the event. |
| `parentSpanId` | Optional parent span identifier when a valid parent relationship exists. |

Trace identifiers are correlation/diagnostic metadata, not authorization credentials. The codec must validate their syntax and lengths according to the tracing contract when they are present. It must not log payloads or secrets merely to make tracing easier.

### 4.6 Priority and data classification

| Field | Required contract |
|---|---|
| `priority` | A value from a documented, stable priority domain. Unknown values must be rejected or handled only by an explicit forward-compatibility rule. |
| `classification` | A value from a documented data-classification domain. It must not be silently downgraded during serialization, forwarding or decoding. |

Priority may influence scheduling only where the receiving system explicitly supports it. It must not bypass quotas, authorization, fairness, or back-pressure.

Classification is security-relevant metadata. It must be preserved end-to-end and interpreted by policy. It does not encrypt data by itself. Confidentiality and integrity are responsibilities of the configured security provider and transport security boundary.

### 4.7 Payload

`payload` is an opaque byte sequence containing the serialized body defined by the event type's schema.

The envelope codec must:

- Preserve payload bytes exactly.
- Permit an empty payload only when the event schema explicitly allows it.
- Enforce the configured maximum payload and complete-envelope sizes before unbounded allocation or copying.
- Never deserialize arbitrary application objects or invoke user callbacks.
- Never assume payload bytes are UTF-8 or text.
- Avoid logging payload bytes, credentials, personal data or classified content.

The consumer must validate the payload against the schema identified by `type` and `schemaVersion` before interpreting it.

## 5. Validation contract

Both encoding and decoding must apply the same semantic rules.

At minimum:

- `id` must be non-zero.
- `sequence` must be non-zero.
- `schemaVersion` must be non-zero and representable in its declared wire width.
- `type` must be non-empty and within its field limit.
- All strings must be within explicit byte limits and valid UTF-8 where the field contract requires text.
- Payload and total encoded size must be within the caller-supplied maximum and all protocol hard limits.
- Priority, classification and trace flags must satisfy the selected version's allowed-value/bit-mask policy.
- Length arithmetic must be checked before addition, multiplication, conversion or allocation.
- The payload length must exactly match the remaining encoded bytes. Trailing bytes are invalid unless a future wire version explicitly defines extensions.
- No integer truncation, signed overflow, wraparound or unchecked narrowing conversion is permitted.
- Unsupported magic values, wire versions, enum values and reserved bits must fail closed.

Validation limits must be centralized and documented. A per-field limit, the aggregate metadata limit, the payload limit and the maximum complete-envelope limit are separate controls. The implementation must not assume that checking only the payload length bounds the whole message.

### 5.1 UTF-8 and normalization

Text fields must have a documented encoding. For fields defined as UTF-8, reject malformed sequences, overlong encodings, surrogate code points and invalid scalar values.

Do not silently normalize identifiers during encode/decode. Identifier normalization, case sensitivity and comparison rules belong to the relevant identity or routing contract. If normalization is required, it must happen at a clearly defined boundary and be tested consistently on both ends.

## 6. Binary wire-format contract

The codec must define a deterministic, platform-independent wire representation.

### 6.1 Required properties

- Fixed-width integers use an explicitly specified byte order.
- The byte order is independent of host CPU endianness.
- Every variable-length field has an explicit length prefix and a documented maximum.
- The payload has an explicit length prefix.
- The decoder consumes exactly one complete envelope.
- The format has a magic value and a wire-format version.
- Reserved fields/bits have defined values and validation rules.
- No compiler struct layout, padding, pointer value, native `size_t`, or ABI-specific representation is serialized.
- The format is documented independently of C++ member declaration order.

### 6.2 Version separation

The envelope wire-format version is independent of `schemaVersion`.

A version change must include:

1. A written byte-layout specification.
2. A compatibility decision (backward read, forward read, or deliberate rejection).
3. Golden byte fixtures for each supported version.
4. Tests for truncation at every field boundary.
5. Tests for unknown versions and reserved values.
6. A migration and deprecation policy.
7. A clear rule for whether a decoder accepts older versions and how missing fields are defaulted.

The decoder must never infer a version from payload contents or silently reinterpret a different layout.

### 6.3 Legacy compatibility

If a supported legacy wire version omits a field, the decoder may assign that field's documented absent/default value. It must not preserve a stale value from the caller's pre-existing output object.

Legacy compatibility must be tested with immutable byte fixtures produced independently of the current encoder. A round-trip test alone is insufficient because an encoder and decoder can share the same defect.

New encoders should emit only the currently designated canonical wire version. Older versions should be emitted only by an explicitly selected compatibility encoder, never accidentally.

## 7. Codec API behavior

The public codec should remain synchronous, deterministic and independent of sockets, threads, files, clocks, OpenSSL and application services.

### 7.1 Encoding

The encoding operation must:

1. Validate the complete logical envelope.
2. Validate every field and calculate the exact encoded size with overflow-safe arithmetic.
3. Reject an invalid or insufficient `maxBytes` before growing the output buffer.
4. Build the representation in a temporary buffer or otherwise provide a strong failure guarantee.
5. Publish the completed byte sequence to the caller's output only after every field has been encoded successfully.

On failure, the caller must not receive a partial byte sequence that can be mistaken for a complete envelope. The chosen output-preservation rule (unchanged output or cleared output) must be documented and tested consistently.

### 7.2 Decoding

The decoding operation must:

1. Reject input larger than the configured maximum before allocating field or payload storage.
2. Parse using bounds-checked reads.
3. Validate magic and wire version before interpreting version-specific fields.
4. Validate each length before allocating or copying.
5. Validate all semantic invariants after parsing.
6. Require exact input consumption.
7. Decode into a temporary `EventEnvelope`.
8. Assign the temporary value to the caller's output only after the entire input is valid.

On failure, the caller's existing output object must remain unchanged. This transactional rule prevents partially decoded or stale mixed state from escaping to application code.

### 7.3 Error reporting

The codec should expose actionable, non-sensitive failure information through the API's established error-reporting convention. Diagnostics should distinguish at least:

- Invalid argument or envelope invariant.
- Unsupported magic or wire version.
- Truncated input.
- Invalid field length or aggregate size.
- Invalid text encoding.
- Invalid enum or reserved bits.
- Payload length mismatch or trailing bytes.
- Maximum-size violation.

Errors must not contain payload contents, secrets, authentication proofs, encryption keys or other sensitive metadata. Error messages must not be used as a substitute for structured diagnostics where the surrounding EventBus provides them.

## 8. Security and trust model

An envelope is untrusted serialized input until the surrounding protocol has authenticated and authorized the sender and verified the protected frame.

The envelope codec itself does not:

- Authenticate a peer or producer.
- Authorize a tenant, project, workspace, channel or topic.
- Encrypt or authenticate payload bytes.
- Prevent replay.
- Guarantee confidentiality of transport metadata.
- Guarantee safe business processing.

The distributed security layer must authenticate the peer, authorize the topic and verify/decrypt the protected frame before the application treats the envelope as trusted input. The application must then apply its own schema, tenant and resource authorization rules.

Treat every decoded string as untrusted. Do not use unvalidated envelope fields directly as filesystem paths, SQL fragments, command-line arguments, dynamic library names, log format strings or authorization decisions.

Classification must be preserved and enforced. If a receiver cannot safely handle a classification level, it must reject or quarantine the event according to policy rather than downgrade it.

## 9. Reliability, retries and idempotency

The envelope is designed to survive retries without changing the identity of the logical event.

- A retry preserves `id`, `sequence`, schema identity, payload and all semantically stable metadata.
- A retry may update transport-attempt metadata only in a separately specified layer; it must not rewrite the original event creation time or identity.
- Duplicate detection belongs to the consumer/peer-state contract, not to the envelope codec.
- `idempotencyKey` is an application-level aid and must not replace durable deduplication by event identity and consumer scope.
- An envelope being encoded, written to a socket, received, decrypted or decoded does not prove that business processing completed.
- A processing acknowledgement may be emitted only after the consumer's required durable processing boundary has completed, as defined by the acknowledgement and transactional-consumer contracts.
- Exactly-once effects must not be promised merely because the envelope contains an ID or idempotency key. The application transaction, durable deduplication and acknowledgement protocol must jointly define the actual guarantee.

## 10. Integration contract

### 10.1 Outbox sender

`DistributedOutboxSender` is responsible for mapping the durable outgoing event into the envelope. It must preserve every field whose semantics are defined by the source event/outbox contract, including identity, sequence, schema version, timestamps, correlation/causation, provenance, scope, routing, trace context, priority, classification and payload.

The sender must reject an event that cannot be represented within the configured envelope/frame limits. It must not silently truncate strings or payload bytes.

### 10.2 Frame protocol

The envelope bytes are the body carried by the distributed frame protocol. Frame sequence, frame flags, frame checksum/integrity and frame version belong to the frame contract.

Do not duplicate frame headers inside the envelope unless a separately versioned design explicitly requires it. Do not confuse the envelope's event sequence with a transport frame sequence, even when an integration intentionally assigns them the same numeric value.

### 10.3 Receiver

The receiver must process the envelope in this order:

1. Complete the transport read under configured deadlines and frame bounds.
2. Authenticate/authorize the peer and verify the protected frame using the configured security provider.
3. Validate and decode the distributed frame.
4. Decode the envelope under the maximum envelope size.
5. Validate event type, schema version, classification and tenant/project/workspace policy.
6. Apply durable deduplication and ordering policy in the correct consumer scope.
7. Execute the application handler and required durable transaction.
8. Persist the processing result before acknowledging it.
9. Emit the appropriate processing acknowledgement through the authenticated return path.

A successful envelope decode is only a syntactic and structural success. It is not authorization, business validity, or durable processing success.

## 11. Resource management and denial-of-service resistance

The codec is part of a network-facing parser and must be designed accordingly.

- Enforce a maximum complete envelope size.
- Enforce a maximum payload size and per-string size.
- Reject impossible lengths before allocation.
- Use overflow-safe size calculations.
- Avoid repeated reallocations where a validated exact size can be reserved.
- Do not allocate based on an unchecked 32-bit or 64-bit length from the input.
- Bound aggregate metadata and payload memory.
- Reject trailing data and malformed encodings.
- Avoid unbounded recursion or dynamic dispatch.
- Ensure failure paths release temporary storage.
- Do not retain references or spans into caller-owned input after decoding returns.

The configured envelope maximum must be compatible with the enclosing frame maximum. The frame limit includes its own header and any security-provider overhead according to the frame/security contract. The deployment must not configure an envelope that can never fit in its maximum protected frame.

## 12. Concurrency and object lifetime

The codec functions should be reentrant and safe for concurrent calls when each call uses independent input/output objects. They must not depend on mutable global state, hidden caches, shared scratch buffers or non-thread-safe static temporaries.

The caller owns the lifetime and synchronization of the input span, output vector and destination envelope. The codec must not retain pointers, references or spans beyond the call.

Concurrent mutation of the same input/output object by the caller is outside the codec contract and must be prevented by the caller.

## 13. Testing and verification requirements

The envelope contract requires dedicated tests in the EventBus test suite. Tests should be deterministic and should not require a live network service.

### 13.1 Core unit tests

- Valid minimal envelope.
- Valid fully populated envelope.
- Empty payload where permitted by the schema contract.
- Maximum permitted field lengths.
- Maximum permitted payload and total encoded size.
- Rejection of zero event ID, zero sequence and zero schema version.
- Rejection of empty event type.
- Rejection of invalid priority, classification and trace flags.
- Exact preservation of every field through encode/decode.
- Exact preservation of arbitrary binary payload bytes, including zero and high-bit bytes.
- Negative and positive timestamp boundary values.
- Optional fields absent versus explicitly populated.
- Output behavior after failed encode and failed decode.

### 13.2 Wire compatibility tests

- Golden byte fixtures for every supported wire version.
- Decode of each supported legacy fixture.
- Canonical re-encoding behavior.
- Unknown magic and unknown version.
- Unknown reserved bits and enum values.
- Truncation at every byte boundary.
- Trailing bytes.
- Payload length smaller/larger than the actual remainder.
- Integer and length boundary cases.
- Cross-platform byte-order fixtures.

### 13.3 Robustness and security tests

- Every string length boundary.
- Invalid UTF-8 sequences for fields defined as UTF-8.
- Oversized input rejected before large allocation.
- Aggregate metadata exceeding the maximum.
- Malformed lengths and overflow attempts.
- Randomized property-based round trips.
- Mutation/corruption tests.
- Fuzzing of the envelope decoder with bounded input.
- Repeated malformed inputs without state leakage.
- Decode failure leaves the destination object unchanged.
- Encode failure never exposes a partial valid-looking envelope.

### 13.4 Integration tests

- Outbox-to-envelope field preservation.
- Envelope-in-frame round trip.
- Retry preserves event identity and sequence.
- Legacy envelope compatibility through the actual receiver path.
- Schema rejection after successful structural decode.
- Tenant/project/classification authorization failures.
- Duplicate event processing and acknowledgement behavior using the durable consumer/peer-state components.

The existing EventBus test infrastructure includes distributed-event, outbox-sender, binary property and fuzz test targets. The envelope-specific contract should be covered explicitly rather than relying only on broad transport tests. Test names and build registration must follow the EventBus test CMake conventions.

### 13.5 Verification gates

Before declaring a change complete:

1. Build the EventBus target with the repository's supported C++20 toolchains.
2. Run the focused envelope and distributed-event tests.
3. Run the complete EventBus unit/integration suite where the environment supports it.
4. Run the binary property tests.
5. Run the fuzz target with a bounded smoke-test corpus when Clang/libFuzzer is available.
6. Run applicable AddressSanitizer and UndefinedBehaviorSanitizer profiles; use ThreadSanitizer for relevant concurrent integrations.
7. Verify installed public headers and exported CMake target compatibility.
8. Verify golden fixtures remain stable or are intentionally versioned.
9. Confirm no test depends on an external network endpoint or secret.
10. Record platform/toolchain limitations rather than reporting an unexecuted test as passed.

## 14. Build, packaging and dependency constraints

The envelope is a public header under the Level 1 EventBus include tree and must be consumable through the EventBus public include path.

Its codec should depend only on the C++20 standard library and the foundational `EventId` type. It must not add a new third-party dependency or require a runtime service.

The EventBus target and package configuration remain owned by:

- `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`
- `Levels/Level_1_Foundation/EventBus/cmake/`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/`

Any future non-header implementation split must be registered in the owning EventBus target and exported package without introducing a circular dependency.

## 15. Diagnostics and observability

The envelope codec should expose failure categories sufficient for the caller to count and diagnose malformed input. The surrounding EventBus diagnostics layer may record:

- Encode/decode success and failure counts.
- Failure category.
- Encoded-size and payload-size distributions.
- Unsupported wire-version counts.
- Invalid schema/type counts at the application validation boundary.
- Rejected classification or routing policy counts.

Metrics must use bounded-cardinality labels. Do not label metrics with raw event IDs, tenant IDs, project IDs, trace IDs, arbitrary event type strings or other unbounded identifiers unless an explicit privacy-safe aggregation policy permits it.

Logs must not contain raw payloads, secrets, proofs, keys or sensitive envelope metadata. Correlation IDs may be recorded only under the platform's tracing and privacy policy.

## 16. Non-goals

The envelope must not become:

- A general-purpose serialization framework.
- A replacement for the EventBus event/schema registry.
- A message broker or queue.
- A durable event journal or outbox.
- A network transport or TCP listener.
- An authentication, authorization or cryptographic provider.
- A processing acknowledgement.
- A distributed transaction coordinator.
- A guarantee of global ordering or exactly-once business effects.
- A container for arbitrary executable instructions or remote commands.

Keeping these boundaries narrow protects Level 1 from absorbing responsibilities owned by higher-level systems and specialized distributed components.

## 17. Definition of done

The envelope contract is production-ready only when all of the following are true:

- The public value model and field semantics are documented and stable.
- Event identity, sequence and schema version are distinct and preserved.
- The wire format is deterministic, explicitly versioned and documented.
- All lengths and allocations are bounded and overflow-safe.
- Encoding and decoding have transactional failure behavior.
- Legacy compatibility is explicit and backed by independent golden fixtures.
- Unknown or malformed input is rejected without partial state mutation.
- Security-sensitive metadata is preserved and never treated as authentication.
- Outbox, frame, receiver, deduplication and acknowledgement ownership boundaries are respected.
- Unit, property, fuzz and integration coverage exercise the contract.
- The public header remains C++20-compatible and package-consumable.
- Documentation describes the required behavior without claiming unverified implementation status.

## 18. Related source files

The following files define adjacent contracts and implementation boundaries. They are references for integration, not alternate owners of the envelope format.

- `include/GPlatform/Events/EventId.hpp` — logical event identity.
- `include/GPlatform/Events/Distributed/DistributedEventProtocol.hpp` — distributed frame contract.
- `src/Distributed/DistributedEventProtocol.cpp` — frame codec implementation.
- `include/GPlatform/Events/Distributed/DistributedEventConfig.hpp` — distributed frame and peer limits.
- `include/GPlatform/Events/Distributed/DistributedEventNode.hpp` — peer, security and transport orchestration.
- `include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp` — security-provider boundary.
- `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` — transport abstraction.
- `include/GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp` — processing acknowledgement contract.
- `include/GPlatform/Events/Distributed/DistributedOutboxSender.hpp` — outbox-to-envelope mapping.
- `include/GPlatform/Events/Distributed/PeerStateStore.hpp` — durable peer and deduplication state.
- `include/GPlatform/Events/EventOutbox.hpp` — durable outgoing event intent.
- `DISTRIBUTED_TRANSPORT.md` — supported distributed TCP topology and ingress boundary.
- `SECURITY.md` — distributed security and operational boundary.
- `tests/DistributedEventTests.cpp` — distributed node and envelope compatibility coverage.
- `tests/DistributedOutboxSenderTests.cpp` — sender mapping and delivery coverage.
- `tests/EventBinaryPropertyTests.cpp` — binary codec property coverage.
- `tests/EventBinaryFuzz.cpp` — bounded binary parser fuzz harness.
- `tests/CMakeLists.txt` — EventBus test target registration.

---

**Contract ownership:** Level 1 — Foundation / EventBus  
**Public namespace:** `GPlatform::Events::Distributed`  
**Primary header:** `DistributedEventEnvelope.hpp`  
**Document role:** Normative target specification for the public envelope value and binary codec  
**Compatibility rule:** Any wire-format change requires explicit versioning, fixtures, tests and migration notes.
