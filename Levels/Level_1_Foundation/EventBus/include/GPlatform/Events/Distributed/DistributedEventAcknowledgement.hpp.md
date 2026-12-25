# Distributed Event Acknowledgement — Contract and Engineering Guide

## 1. Purpose and status of this document

This document defines the intended production contract for:

`include/GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp`

It is a design and usage specification for the public acknowledgement value and its binary codec. It describes the behavior that this API must provide when treated as a stable part of GPlatform's distributed EventBus protocol. It is not a claim that every integration, transport workflow, or reliability guarantee described here is already implemented.

The header belongs to **Level 1 — Foundation / EventBus** and the public namespace:

`GPlatform::Events::Distributed`

Its narrow responsibility is to represent and encode/decode a processing acknowledgement. It is not a transport, message broker, durable store, retry scheduler, authentication provider, or event handler.

The distinction is essential: an acknowledgement is evidence that a particular consumer has durably accepted responsibility for a particular event delivery. It is not merely a TCP write result, a frame receipt, or proof that a sender's local outbox has already been updated.

## 2. Architectural position

A distributed event delivery spans several independently owned responsibilities:

```text
Producer / domain transaction
        |
        v
EventOutbox                         durable sender-side intent
        |
        v
DistributedOutboxSender             event-to-envelope/frame adaptation
        |
        v
Distributed::Node + Transport       authenticated frame exchange
        |
        v
Remote EventBus / consumer           decode, validate, deduplicate, process
        |
        v
PeerStateStore                      durable processed identity + sequence
        |
        v
Processing acknowledgement           this header's value + codec
        |
        v
Authenticated return path
        |
        v
Sender outbox acknowledgement        retire the matching pending delivery
```

The diagram describes the intended end-to-end responsibility flow. This header implements only the acknowledgement data contract and its byte representation. It must not reach into the outbox, peer-state journal, EventBus dispatch engine, TCP socket, OpenSSL provider, or application database.

### 2.1 Ownership boundaries

| Component | Owns | Must not be delegated to this header |
|---|---|---|
| `DistributedEventAcknowledgement.hpp` | Acknowledgement kind, identity fields, bounded binary encoding and decoding | Network I/O, persistence, retries, authentication, consumer callbacks |
| `DistributedEventEnvelope.hpp` | Distributed event identity, metadata and payload envelope | Processing confirmation or outbox retirement |
| `DistributedEventProtocol.hpp/.cpp` | Frame header, frame sequence, frame integrity and frame encoding | Business-level processed/duplicate decision |
| `DistributedEventNode.hpp` | Peer/topic send and receive validation, security-provider calls, transport sequence state | Durable application processing |
| `PeerStateStore` | Durable deduplication decisions, processed event identities and peer/topic sequence state | Network transmission of acknowledgements |
| `EventOutbox` | Durable pending outgoing event records and their acknowledgement state | Remote consumer processing |
| `DistributedOutboxSender` / retry worker | Mapping and retrying pending outbox events | Redefining acknowledgement identity |
| Application consumer | Business operation and its transaction boundary | Claiming durable success before its work commits |

The header is a Level 1 foundational protocol contract. Higher-level systems may consume it, but must not define competing acknowledgement structures or duplicate its wire format.

## 3. Public API contract

The public API is intentionally small:

- `AcknowledgementKind`
- `ProcessingAcknowledgement`
- `EncodeAcknowledgement(...)`
- `DecodeAcknowledgement(...)`

The codec is synchronous, deterministic, bounded and independent of operating-system APIs. It uses C++20 standard-library types and must remain usable by external consumers that link the EventBus owner target.

### 3.1 AcknowledgementKind

The wire-level kind is an unsigned 8-bit enumeration:

| Value | Name | Meaning |
|---:|---|---|
| 1 | `Processed` | The identified event was processed successfully and the consumer's required durable commit completed. |
| 2 | `Duplicate` | The same event identity and sequence had already been durably processed by this consumer scope; the receiver is confirming that prior result rather than repeating the business operation. |

The numeric values are protocol values, not incidental C++ ordinals. They must remain stable.

Unknown values must be rejected by the decoder. A future kind must not be interpreted as either existing kind, silently mapped to a default, or accepted merely because it fits in one byte.

The two kinds do not mean “received” versus “processed.” Both are processing acknowledgements. A frame receipt, authentication success, queue admission, callback start, or in-memory handler return is not sufficient to emit either kind.

A future negative response such as rejected, unauthorized, retry-later, or permanently failed requires an explicit protocol design. It must not be smuggled into this enum by reusing an existing value.

### 3.2 ProcessingAcknowledgement

The value identifies one processing result in one consumer scope.

| Field | Contract |
|---|---|
| `eventId` | Non-zero `EventId` of the original event. It is the event identity, not an acknowledgement-message identity. |
| `sequence` | Non-zero sequence copied from the original event delivery. It must match the event's sequence exactly. It is not a newly allocated ACK counter. |
| `peerId` | Stable identity of the peer represented by this acknowledgement. Its direction and meaning must be agreed by the sender/receiver integration and must not be inferred from an untrusted socket address. |
| `partitionKey` | Partition/deduplication scope used for the original event. It may be empty only when the originating event contract permits an unpartitioned scope. |
| `consumerId` | Stable, non-empty logical consumer identity. It distinguishes independent consumers that may legitimately process the same event. |
| `kind` | The durable processing outcome: `Processed` or `Duplicate`. |

The acknowledgement correlation tuple is:

`(peerId, partitionKey, consumerId, eventId, sequence)`

A sender must validate the complete tuple against the pending delivery before retiring or mutating that delivery. Matching only by event ID, only by sequence, or only by peer is insufficient when multiple consumers, partitions, or peers are involved.

The acknowledgement must not contain the event payload, credentials, authentication proof, encryption key, private application data, or a copy of the original event envelope. It is a compact protocol statement, not a second event.

### 3.3 Identity stability

Peer, partition and consumer identifiers are protocol identity values, not display labels.

- They must be stable for the lifetime of the relevant deduplication scope.
- They must be bounded before allocation, lookup, persistence, or comparison.
- Producers and consumers must use the same canonical representation for a given identity.
- They must not contain secrets, bearer tokens, credentials, or user-controlled free-form metadata.
- The codec treats these values as byte strings. Callers are responsible for supplying valid, consistently encoded identifiers; a UTF-8 policy should be enforced at the identity/configuration boundary if identifiers are defined as UTF-8 by the deployment.

The codec must not silently trim, lowercase, normalize, or otherwise rewrite identity values. Such transformations can merge distinct identities and break durable deduplication.

## 4. Binary wire format

The acknowledgement codec uses a versioned, little-endian binary representation. The format is compact and self-delimiting.

All integer fields are unsigned and encoded least-significant byte first unless explicitly stated otherwise.

| Order | Field | Width | Encoding |
|---:|---|---:|---|
| 1 | Magic | 4 bytes | `0x314B4341`, little-endian bytes `41 43 4B 31` (`ACK1`) |
| 2 | Format version | 2 bytes | `1` |
| 3 | Event ID | 8 bytes | `EventId::value` |
| 4 | Event sequence | 8 bytes | Original event sequence |
| 5 | Acknowledgement kind | 1 byte | Numeric `AcknowledgementKind` value |
| 6 | Peer ID length | 2 bytes | Unsigned byte count |
| 7 | Peer ID | Variable | Exactly the preceding number of bytes |
| 8 | Partition key length | 2 bytes | Unsigned byte count |
| 9 | Partition key | Variable | Exactly the preceding number of bytes |
| 10 | Consumer ID length | 2 bytes | Unsigned byte count |
| 11 | Consumer ID | Variable | Exactly the preceding number of bytes |

There are no implicit terminators, padding bytes, optional trailing fields, or native-structure dumps. The format must never depend on compiler ABI, structure packing, host endianness, pointer size, or standard-library object layout.

### 4.1 Size calculation

The fixed portion is 23 bytes:

- 4 bytes magic
- 2 bytes version
- 8 bytes event ID
- 8 bytes sequence
- 1 byte kind

Each of the three strings adds a 2-byte length prefix. Therefore:

`encodedSize = 29 + peerIdBytes + partitionKeyBytes + consumerIdBytes`

With a maximum of 4,096 bytes per identity string, the maximum valid encoded acknowledgement is 12,317 bytes.

The codec's default total-size limit is 65,536 bytes. The per-field limit remains independently applicable even if a caller supplies a larger total limit. A smaller caller-provided limit must be honored.

### 4.2 Versioning rules

Version 1 has exactly the field order and widths listed above.

- A decoder must reject an unsupported version.
- A decoder must reject trailing bytes. Trailing bytes are not an extension mechanism.
- A decoder must reject truncated fixed fields, truncated length prefixes, and truncated string bodies.
- A new incompatible layout requires a new format version and an explicit compatibility strategy.
- A future compatible extension still needs a specified length/extension mechanism before bytes are appended to this version.
- Never reinterpret a field or change an enum numeric value while retaining version 1.

The magic identifies the acknowledgement family; the version identifies the layout. Neither is an authentication mechanism.

## 5. Validation and rejection rules

Validation is part of the protocol boundary. Invalid data must be rejected before it can influence an outbox, peer state, consumer state, or application callback.

### 5.1 Required encoder validation

The encoder must reject:

1. A zero/invalid event ID.
2. A zero sequence.
3. An empty peer ID.
4. An empty consumer ID.
5. A peer, partition, or consumer identifier exceeding 4,096 bytes.
6. An unknown acknowledgement kind.
7. Any encoded result exceeding the caller's `maxBytes`.
8. Any length that cannot be represented by the 16-bit string-length field.
9. Any arithmetic overflow while calculating the encoded size.

An empty partition key is valid only as the explicitly supported unpartitioned scope. It must not be confused with a missing peer or consumer identity.

The encoder must validate the complete input and calculate the final size before allocating or publishing output. On failure, it should leave the caller's output vector unchanged. On success, it should replace the output with exactly one complete encoded acknowledgement. It must not append to old output or expose a partial frame.

### 5.2 Required decoder validation

The decoder must reject:

- Input larger than `maxBytes`.
- Input shorter than the minimum 29-byte representation.
- Incorrect magic or unsupported version.
- Missing or truncated integer fields.
- Zero event ID or zero sequence.
- Unknown acknowledgement kind.
- Missing, oversized, or truncated string lengths/bodies.
- Empty peer ID or consumer ID.
- Any trailing bytes after the final consumer ID.
- Any representation violating the per-field or total-size limits.

The decoder must not trust a length prefix until it has proved that the prefix exists and the requested number of bytes remain in the input. Bounds checks must avoid overflow-prone expressions.

The decoder should parse into a temporary value, validate the entire representation, and only then move/assign it to the caller's output object. A failed decode must leave the caller's previous value unchanged. This gives callers a simple and safe rule: a `true` result means the entire acknowledgement is valid; a `false` result means no partial result may be consumed.

### 5.3 Failure reporting

The current bool-returning API provides success/failure but no structured error reason. Callers must not infer a precise failure category from a partially populated output or from undocumented implementation details.

If richer diagnostics are introduced later, preserve the simple codec contract and avoid logging raw acknowledgement bytes or sensitive identity material. A structured error API must be versioned and designed without forcing network, logging, or persistence dependencies into this header.

## 6. Processing and durability semantics

An acknowledgement is a statement about a completed processing boundary.

### 6.1 When Processed may be emitted

The consumer may emit `Processed` only after all work that defines successful handling has crossed its required durable commit boundary.

For transactional business processing, the desired ordering is:

1. Receive and authenticate the protected frame.
2. Decode and validate the distributed event envelope.
3. Validate the event schema and consumer authorization.
4. Determine the deduplication scope.
5. Check the durable peer/consumer state.
6. Execute the business operation within its transaction.
7. Commit the business effect and the processed-event identity atomically where they share a transaction/resource boundary, or use a documented recoverable transaction/outbox protocol where they do not.
8. Persist the transport receive watermark consistently with the processed identity.
9. Construct and send the acknowledgement.
10. Retain enough durable sender-side state to retry if the acknowledgement is lost.

The acknowledgement must never be sent before step 7 has succeeded. If the consumer crashes before the durable commit, the event must remain eligible for redelivery. If it crashes after the commit but before the acknowledgement reaches the sender, redelivery must be recognized as a duplicate and safely acknowledged again.

The codec cannot make an application transaction atomic. That guarantee belongs to the consumer's persistence integration.

### 6.2 When Duplicate may be emitted

A receiver may emit `Duplicate` only when its durable deduplication state proves that the same event ID was already committed for the same consumer scope and the same sequence.

The following distinctions are mandatory:

- Same event ID + same sequence + same peer/partition/consumer scope: duplicate of an already committed delivery.
- Same event ID + different sequence in the same scope: identity conflict; do not call it a duplicate.
- Different event ID + stale sequence in the same ordered scope: stale/out-of-order delivery; do not call it a duplicate.
- Same event delivered to a different consumer ID: independent consumer work, not automatically a duplicate.
- Same event delivered in a different partition scope: a separate scope unless the application contract explicitly defines otherwise.

A duplicate acknowledgement confirms the prior durable result. It does not authorize the consumer to repeat the business side effect.

### 6.3 At-least-once, not exactly-once

The acknowledgement value does not provide exactly-once delivery.

The reliable design is based on:

- durable sender-side outbox records;
- bounded retries and retransmission;
- stable event identity;
- durable receiver-side deduplication;
- acknowledgement only after processing commit;
- idempotent/recoverable business operations;
- sender-side acknowledgement validation before outbox retirement.

This produces an at-least-once delivery model with duplicate suppression at the consumer boundary. The end-to-end business effect is only as strong as the transaction and idempotency strategy of the application.

A lost acknowledgement is expected behavior, not proof that processing failed. The sender must be able to retry the original event, and the receiver must be able to return `Duplicate` after recovering its durable state.

## 7. Transport and security boundary

The codec is deliberately transport-agnostic. It does not open sockets, add a frame header, choose a TCP message type, encrypt bytes, verify a MAC, authenticate a peer, or authorize a topic.

The encoded acknowledgement must travel only through a return path whose peer identity and message integrity are authenticated by the distributed transport/security layer.

Important boundaries:

- The ACK magic and version are not authentication.
- A CRC or frame checksum detects accidental corruption; it does not prove sender identity or prevent deliberate modification.
- Peer ID in the payload is not proof that the sender is that peer.
- A caller must bind the acknowledgement to the authenticated remote peer and expected delivery context.
- The sender must reject acknowledgements from an unexpected peer, consumer, partition, event, or sequence.
- Acknowledgement payloads must not bypass the configured `SecurityProvider` or topic authorization policy.
- Do not log authentication proofs, keys, plaintext event payloads, or unredacted sensitive identifiers.

The current distributed TCP transport documentation describes a client-side transport and a separately owned ingress service for inbound sessions. This acknowledgement header does not change that topology and must not be documented as adding a TCP listener or a complete bidirectional ACK service.

The existing `Distributed::Node` and `PeerStateStore` APIs provide transport and durable processing primitives, but the existence of this codec alone does not establish a complete ACK send/receive loop. That integration must be owned and tested explicitly by the appropriate distributed delivery component.

## 8. Relationship to EventBus reliability components

### 8.1 EventOutbox

The outbox owns the sender's durable pending record. An acknowledgement is not an instruction to remove an arbitrary record.

Before acknowledging an outbox item, the sender must:

1. Authenticate and validate the acknowledgement source.
2. Match the complete correlation tuple to a pending delivery.
3. Confirm that the acknowledgement kind is supported.
4. Apply the outbox state transition durably.
5. Treat an already-retired matching delivery idempotently.
6. Reject or quarantine mismatched/unknown acknowledgements without retiring unrelated events.

If multiple consumers are expected to acknowledge one publication, the outbox contract must define whether completion requires one consumer, all consumers, a quorum, or a named consumer set. This header's `consumerId` makes that distinction representable; it does not choose the policy.

### 8.2 PeerStateStore

The peer state store owns durable event deduplication and transport high-watermarks. The acknowledgement must reflect the decision made from that durable state, not a transient in-memory cache.

The identity scope used to classify the event must match the scope copied into the acknowledgement. If the store classifies by peer, partition and consumer, the ACK must preserve those exact values.

### 8.3 Event envelope and frame protocol

The event envelope carries the event's identity, sequence, schema and routing metadata. The frame protocol carries the transport-level sequence and integrity information.

The acknowledgement sequence must refer to the original event delivery sequence. Do not substitute a new control-message sequence for this field. If the transport later assigns its own sequence to ACK frames, that sequence must remain a separate transport concern and must not overwrite the event correlation sequence.

## 9. API usage

The following example demonstrates only local encoding and decoding. It does not send a network acknowledgement or commit a business transaction.

```cpp
#include <GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace Distributed = GPlatform::Events::Distributed;

bool MakeAcknowledgement(std::vector<std::byte>& wireBytes)
{
    const Distributed::ProcessingAcknowledgement acknowledgement{
        GPlatform::Events::EventId{42},
        17,
        "node-consumer",
        "orders-eu",
        "order-projection",
        Distributed::AcknowledgementKind::Processed
    };

    if (!Distributed::EncodeAcknowledgement(acknowledgement, wireBytes)) {
        return false;
    }

    Distributed::ProcessingAcknowledgement decoded;
    if (!Distributed::DecodeAcknowledgement(wireBytes, decoded)) {
        return false;
    }

    return decoded.eventId == acknowledgement.eventId
        && decoded.sequence == acknowledgement.sequence
        && decoded.peerId == acknowledgement.peerId
        && decoded.partitionKey == acknowledgement.partitionKey
        && decoded.consumerId == acknowledgement.consumerId
        && decoded.kind == acknowledgement.kind;
}
```

For a real consumer, construct the value only after the durable processing decision is known. For a real sender, decode only after transport authentication and then validate the complete correlation tuple before changing outbox state.

### 9.1 Explicit size limits

Callers handling untrusted network input should pass the configured protocol frame/ACK budget explicitly rather than assuming the default is appropriate:

```cpp
constexpr std::size_t MaxAcknowledgementBytes = 16 * 1024;

if (!Distributed::DecodeAcknowledgement(
        receivedPayload, acknowledgement, MaxAcknowledgementBytes)) {
    // Reject the complete message. Do not use partially decoded fields.
}
```

The selected total limit must be at least the minimum valid encoding and must remain consistent with the transport's configured frame limit. A smaller ACK-specific cap is preferable when the protocol does not require the full default 64 KiB.

## 10. Compatibility and API evolution

This is a public header and its aggregate value may be initialized positionally by downstream C++ consumers.

Therefore:

- Preserve the namespace, public type names and existing field meanings.
- Preserve enum wire values 1 and 2.
- Do not reorder aggregate fields.
- Do not silently change the default size limit or per-field bound.
- Add new aggregate fields only with a deliberate source-compatibility review; appending fields is generally safer than inserting/reordering them.
- Do not add transport, filesystem, OpenSSL, database, or EventBus implementation dependencies to this header.
- Keep the codec inline only while its small implementation and ABI/source-compatibility characteristics remain appropriate. A future out-of-line implementation must preserve the public contract and update the owning CMake target.
- Any wire-format change must update versioning, compatibility tests, fuzz/property tests, and protocol documentation together.

A decoder must not claim support for a version simply because it can parse a prefix. Each supported version must have an exact, tested layout.

## 11. Required verification strategy

The acknowledgement codec is a binary parser for untrusted input. Its verification must cover both correctness and adversarial boundaries.

### 11.1 Round-trip tests

- Encode and decode a valid `Processed` acknowledgement.
- Encode and decode a valid `Duplicate` acknowledgement.
- Preserve event ID, sequence, peer ID, partition key, consumer ID and kind exactly.
- Verify empty partition behavior.
- Verify non-ASCII identifiers according to the chosen identifier encoding policy.
- Verify the exact serialized bytes for a known version-1 test vector.

### 11.2 Encoder rejection tests

- Zero event ID.
- Zero sequence.
- Empty peer ID.
- Empty consumer ID.
- Unknown enum value created through an explicit cast.
- Each identity field at the maximum accepted byte length.
- Each identity field one byte over the limit.
- Total-size limit below the required encoded size.
- Total-size limit exactly equal to the encoded size.
- Total-size limit one byte below the encoded size.
- Reuse of a non-empty output vector.
- Failure leaves output unchanged; success replaces it rather than appending.

### 11.3 Decoder rejection tests

- Empty input and every truncation boundary of the fixed header.
- Incorrect magic.
- Unsupported version.
- Zero event ID and zero sequence.
- Unknown kind values, including 0 and values above the defined range.
- Truncated peer, partition and consumer length prefixes.
- Declared string lengths larger than the remaining input.
- String lengths above the per-field cap.
- Empty required peer and consumer identifiers.
- Missing payload bytes and appended trailing bytes.
- Total input exactly at the configured limit and one byte above it.
- Failure leaves the destination object unchanged.
- No out-of-bounds read, integer overflow, excessive allocation, or undefined behavior.

### 11.4 Reliability and integration tests

- Consumer commits processing, emits `Processed`, sender validates it and durably retires only the matching outbox record.
- ACK is lost after consumer commit; sender retries the event; receiver returns `Duplicate`; sender retires the same pending delivery.
- Receiver crashes before commit; no successful ACK is emitted; event remains eligible for redelivery.
- Receiver crashes after commit but before ACK; recovery preserves the deduplication record.
- Wrong peer, consumer, partition, event ID or sequence is rejected without mutating the outbox.
- A replayed ACK is idempotent for the already completed delivery.
- A forged or unauthenticated ACK cannot retire an outbox record.
- Multiple consumers have independent acknowledgement completion state.
- Concurrent ACKs for the same delivery do not double-complete or corrupt the outbox.
- Shutdown and cancellation do not turn an uncommitted event into a successful acknowledgement.

### 11.5 Fuzzing and sanitizers

The decoder must be included in the EventBus binary-parser fuzzing strategy. Fuzz inputs should vary magic, version, every integer boundary, string lengths, truncation points, trailing bytes and maximum-size inputs.

Run the relevant EventBus tests under supported AddressSanitizer and UndefinedBehaviorSanitizer profiles; use ThreadSanitizer for the integration/state-transition code where supported. Fuzzing and sanitizer configuration is owned by the EventBus CMake options. Do not make the public header depend on a test or fuzzing library.

The EventBus test suite already has a dedicated distributed reliability test target. The codec's focused tests should live with that owner-level suite or a clearly named dedicated codec test registered by the same owner. Do not create an unregistered test source.

## 12. Operational and diagnostic guidance

A valid acknowledgement is a protocol event worth measuring, but the codec itself should remain free of telemetry side effects.

The integration layer should expose bounded, low-cardinality measurements such as:

- processed acknowledgements accepted;
- duplicate acknowledgements accepted;
- malformed acknowledgements rejected;
- correlation mismatches rejected;
- acknowledgements rejected by authentication/authorization;
- acknowledgement latency;
- outbox records completed;
- retries caused by missing acknowledgements.

Do not use raw peer, consumer, event, partition, or tenant identifiers as unbounded metric labels. Use structured, access-controlled logs or sampled diagnostics when detailed correlation is required.

A malformed or mismatched ACK must be observable as a rejected control message, not silently treated as success. Diagnostic failures must not bypass validation or cause an unrelated outbox record to be retired.

## 13. Performance and resource behavior

The codec should have predictable bounded work:

- Time complexity is linear in the total encoded byte count.
- Memory use is bounded by the caller's maximum size and the per-field limits.
- No dynamic allocation should be based on an unvalidated length prefix.
- No global mutable state, locks, threads, timers, I/O or hidden caches are needed.
- The codec should not retain references or spans into caller-owned input after returning.
- Decoded strings own their bytes; callers may safely retain the resulting value after the input buffer is reused.
- Encoding should avoid repeated reallocations where a validated final size can be reserved safely.

The maximum encoded representation is small relative to the default limit. A larger `maxBytes` must not weaken the independent field limits or permit unbounded allocation.

## 14. Common integration mistakes

Avoid these incorrect assumptions:

- **“The transport accepted the frame, so the event was processed.”** Transport success is not processing success.
- **“A successful Receive is enough to ACK.”** The application must cross its durable processing boundary first.
- **“Duplicate means the event can be ignored without checking scope.”** Duplicate classification is scoped by peer, partition, consumer, event identity and sequence.
- **“The event ID alone is enough to match an ACK.”** The complete correlation tuple must be checked.
- **“ACK bytes are trusted because the magic is correct.”** The codec is not an authentication mechanism.
- **“A lost ACK means processing failed.”** The consumer may have committed; retry must be safe.
- **“Processed means exactly once.”** The system remains at-least-once unless the application transaction/idempotency design proves stronger semantics.
- **“This header implements reliable delivery.”** It only represents and encodes a processing acknowledgement.
- **“A bool decode failure provides a partially usable result.”** No output from a failed decode may be consumed.

## 15. Definition of done

The intended contract is complete when all of the following are true:

1. The public value has stable, unambiguous event and consumer-scope semantics.
2. The wire format is documented byte-for-byte and protected by fixed test vectors.
3. Encoder and decoder enforce all field and total-size limits before unsafe allocation or mutation.
4. Failed operations do not publish partial output or partially decoded state.
5. Unsupported versions, enum values, truncation and trailing bytes are rejected.
6. The acknowledgement is emitted only after the consumer's durable processing boundary.
7. Duplicate acknowledgement is based on durable deduplication state, not a transient guess.
8. The sender validates the full correlation tuple and authenticated peer before changing outbox state.
9. Lost acknowledgements and process restarts are handled through safe redelivery and duplicate confirmation.
10. Unit, negative, property/fuzz and integration tests are registered under the EventBus owner.
11. The header remains transport-, persistence- and application-independent.
12. Documentation, implementation, tests and protocol compatibility policy describe the same contract.

## 16. Summary

`DistributedEventAcknowledgement.hpp` defines the compact statement that a particular distributed event was durably processed, or that the same event was already durably processed by the same consumer scope.

Its value is not in making a network exchange appear successful. Its value is in closing the reliability loop between a durable sender outbox and a durable receiver deduplication record without confusing transport receipt, business processing, duplicate delivery and acknowledgement loss.

Keep the codec small, deterministic, bounded and versioned. Keep durability with the persistence owner, security with the distributed security boundary, and business success with the consumer transaction. Only their correctly ordered integration can turn this acknowledgement into trustworthy delivery evidence.
