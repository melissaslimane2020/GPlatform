# Distributed Event Protocol — Wire Format, Safety Contract, and Engineering Specification

## 1. Purpose and normative status

This document specifies the engineering contract for:

`include/GPlatform/Events/Distributed/DistributedEventProtocol.hpp`

It defines what the public frame protocol must guarantee as a foundational part of GPlatform's distributed EventBus. It is intentionally broader than a line-by-line description of the current implementation: the requirements below are the target contract against which implementation, tests, interoperability, and future protocol revisions should be reviewed.

The words **MUST**, **MUST NOT**, **SHOULD**, **SHOULD NOT**, and **MAY** are normative requirements.

This document distinguishes three things:

1. **Wire contract** — bytes that interoperating implementations must encode and decode identically.
2. **API contract** — guarantees exposed to C++ callers.
3. **Implementation status** — observations about the repository snapshot reviewed when this document was authored. A stated target requirement is not proof that the current implementation already satisfies it.

The header belongs to **Level 1 — Foundation / EventBus**, under the public namespace:

`GPlatform::Events::Distributed`

Its job is deliberately narrow: define a transport-independent frame header and provide bounded frame encoding and decoding. It is not an event-envelope serializer, socket implementation, message broker, authentication system, encryption provider, acknowledgement service, retry scheduler, or durable event store.

## 2. Architectural position and ownership

A distributed event passes through several independent protocol layers:

```text
Application event
    |
    v
Distributed event envelope
    |  event identity, schema, routing and tracing metadata
    v
Frame protocol  <--- this header and its implementation
    |  fixed header, frame sequence, payload length, CRC
    v
Security provider
    |  authentication, integrity protection and optional encryption
    v
Transport
    |  TCP or another byte-stream / message transport
    v
Remote frame protocol
    |
    v
Envelope decoder and EventBus integration
```

The frame protocol MUST remain independent of the transport and the event domain. It frames an opaque payload; it does not decide what that payload means.

### 2.1 Responsibility boundaries

| Component | Owns | Must not be moved into this protocol |
|---|---|---|
| `DistributedEventProtocol.hpp/.cpp` | Frame header, fixed wire layout, frame sequence field, payload length, checksum, bounded frame codec | TCP sockets, event routing, persistence, authentication, encryption, retries, consumer processing |
| `DistributedEventEnvelope.hpp` | Event identity, schema version, event metadata and payload representation | Transport frame layout or network I/O |
| `DistributedEventNode.hpp` | Peer/topic policy, security-provider orchestration, sequence/replay checks and transport calls | Redefining the wire format or claiming application processing is durable |
| `DistributedEventSecurity.hpp` and provider implementations | Peer authentication, authorization, protected-frame verification and encryption/decryption | Event framing or durable consumer deduplication |
| `DistributedEventTransport.hpp` and transport implementations | Byte delivery, connection lifecycle, I/O deadlines and transport framing | Event identity, business semantics or application authorization |
| `PeerStateStore.hpp` | Durable peer/topic sequence watermarks and processed-event deduplication state | Frame serialization or network delivery |
| EventBus / envelope integration | Event dispatch and application-facing delivery | Reinterpreting transport-level CRC as proof of trust |

No higher-level component should maintain a competing copy of the frame header or independently serialize the same frame fields.

## 3. Public API

The public surface is intentionally small:

- `FrameHeader`
- `FrameHeaderSize`
- `EncodeFrame(...)`
- `DecodeFrame(...)`

The API uses C++20 standard-library facilities: `std::byte`, `std::span`, and `std::vector`. Encoding and decoding are synchronous operations over caller-owned memory. They MUST NOT perform network I/O, access global state, start threads, perform file operations, or depend on platform-specific socket APIs.

### 3.1 FrameHeader

The logical header fields are:

| Field | Type | Meaning | Wire representation |
|---|---|---|---|
| `magic` | `std::uint32_t` | Identifies the GPlatform frame family | 4 bytes |
| `version` | `std::uint16_t` | Selects the frame layout revision | 2 bytes |
| `flags` | `std::uint16_t` | Carries explicitly specified frame-control bits | 2 bytes |
| `payloadSize` | `std::uint32_t` | Exact number of payload bytes | 4 bytes |
| `sequence` | `std::uint64_t` | Non-zero transport sequence for the relevant peer/topic stream | 8 bytes |
| `checksum` | `std::uint32_t` | CRC-32 of the payload bytes | 4 bytes |

The wire header is exactly **24 bytes**. It MUST be serialized field-by-field. Implementations MUST NOT write or read the in-memory C++ structure as raw bytes: structure padding, alignment, ABI, and host endianness are not part of the protocol.

The public structure is a logical value, not a packed wire structure. Its default member values are convenience defaults only; validity is determined by the codec contract.

### 3.2 Function contracts

#### EncodeFrame

Conceptual signature:

```cpp
bool EncodeFrame(
    const FrameHeader& header,
    std::span<const std::byte> payload,
    std::vector<std::byte>& output,
    std::size_t maxFrameBytes);
```

On success, the function MUST replace `output` with exactly one complete frame containing the canonical header and the exact payload bytes.

It MUST reject invalid input before publishing a partial frame, including:

- a maximum frame size smaller than the fixed header;
- a zero sequence;
- a payload length that cannot fit in the 32-bit wire length field;
- a payload plus header larger than `maxFrameBytes`;
- any size arithmetic overflow;
- unsupported flag combinations, once the flag registry is formally defined.

The encoder MUST derive the wire magic, version, payload length, and checksum from the protocol definition and actual payload. It MUST NOT trust caller-supplied derived fields as authoritative wire values.

A failed call SHOULD leave the caller's output unchanged. A successful call MUST not append to a previous frame or leave trailing bytes from an earlier operation.

#### DecodeFrame

Conceptual signature:

```cpp
bool DecodeFrame(
    std::span<const std::byte> frame,
    FrameHeader& header,
    std::span<const std::byte>& payload,
    std::size_t maxFrameBytes);
```

The decoder MUST validate the complete frame before exposing it as valid. It MUST reject:

- a frame shorter than 24 bytes;
- a frame larger than `maxFrameBytes`;
- an incorrect magic value;
- an unsupported protocol version;
- a zero sequence;
- a declared payload length inconsistent with the actual frame length;
- a checksum mismatch;
- unsupported or reserved flag combinations;
- arithmetic or bounds violations.

The payload span on success MUST refer to the payload region inside the supplied frame. It does not own or extend the lifetime of that memory. The caller MUST keep the input frame alive and unchanged for as long as it uses the returned span.

A failed decode SHOULD leave both output parameters unchanged. The implementation SHOULD parse into local temporary values, validate every field, and publish the header and payload view only after the entire frame passes validation.

The decoder MUST reject trailing bytes. A frame contains one header and exactly one payload; concatenated frames must be split by the transport/framing layer before calling this function.

## 4. Version 2 wire format

The reviewed implementation uses a fixed 24-byte version-2 header followed by the payload. Every multi-byte integer is encoded in **little-endian** order (least-significant byte first).

| Offset | Field | Width | Version 2 rule |
|---:|---|---:|---|
| 0 | Magic | 4 bytes | `0x47504556` |
| 4 | Version | 2 bytes | `2` |
| 6 | Flags | 2 bytes | Protocol-defined control bits |
| 8 | Payload size | 4 bytes | Unsigned payload byte count |
| 12 | Sequence | 8 bytes | Non-zero unsigned sequence |
| 20 | Payload checksum | 4 bytes | CRC-32 of payload only |
| 24 | Payload | Variable | Exactly `payloadSize` bytes |

Therefore:

`totalFrameBytes = 24 + payloadSize`

The implementation MUST check this relationship without overflow and MUST enforce the caller's maximum before allocating or exposing payload storage.

### 4.1 Magic and version

The magic constant is `0x47504556`. It identifies this frame family; it is not a credential, authentication tag, or security boundary.

Version 2 is the currently implemented frame layout. A decoder MUST NOT silently interpret an unknown version as version 2. An incompatible change requires a new version and an explicit compatibility plan.

The protocol version is independent of the event-envelope version. A frame may carry an envelope with its own schema/version rules. Neither version substitutes for the other.

### 4.2 Flags

Flags are a protocol registry, not an informal collection of caller-defined integers.

Every assigned bit or combination MUST have:
- a stable numeric value;
- one unambiguous meaning;
- directionality and applicability rules;
- validation rules;
- compatibility behavior for older peers;
- tests for valid, invalid, and reserved values.

Unknown mandatory bits and invalid combinations MUST be rejected. Reserved bits MUST be zero until assigned, unless a future version explicitly defines an extension mechanism.

**Current implementation observation:** `Distributed::Node` rejects flag values greater than 2 and uses bit `0x02` to permit an equal-sequence retry. The reviewed code does not establish a complete named public flag registry. Documentation and future implementations MUST NOT invent a meaning for flag value `0x01`; its semantics must be explicitly designed and tested before being relied upon.

A future change SHOULD expose named constants or a scoped enum rather than requiring callers to construct raw numeric flag values.

### 4.3 Sequence semantics

The sequence identifies ordering within the stream scope defined by the distributed node and peer-state design. It is not an event ID, a global counter, a TCP packet number, or an acknowledgement counter.

The sequence MUST be non-zero. The scope MUST be stable and consistently applied by sender and receiver. In the current node/store design, transport watermarks are tracked by peer and topic; independent topics may therefore use independent sequence ranges.

The protocol codec validates the field's representation. It does not, by itself, establish ordering, prevent replay, reserve a sequence durably, or prove that the application processed an event. Those responsibilities belong to the node and peer-state/application integration.

A retry of an already transmitted sequence MUST be explicitly distinguishable from a new sequence and MUST be accepted only under the retry policy for the same peer/topic and delivery context. A lower sequence MUST NOT be accepted as a valid new delivery merely because its frame checksum is correct.

Sequence wraparound MUST NOT be treated as ordinary rollover. A deployment approaching the maximum representable value must rotate or re-establish its stream identity under a documented protocol procedure.

## 5. Checksum and integrity semantics

The reviewed implementation calculates CRC-32 over the payload bytes, using the reflected polynomial `0xEDB88320`, an initial register of `0xFFFFFFFF`, and a final bitwise complement.

The checksum field is stored as a 32-bit little-endian integer. The checksum covers the payload only; it does not authenticate the sender and does not protect the header fields cryptographically.

The CRC is intended to detect accidental payload corruption. It MUST NOT be described as:

- a cryptographic hash;
- a message authentication code;
- proof of sender identity;
- protection against deliberate modification;
- encryption or confidentiality;
- replay protection.

For network deployments, authenticity and tamper resistance MUST be supplied by the configured security layer. The security provider must authenticate the relevant peer/context and protect the complete frame (including header fields) against unauthorized modification. If encryption is used, authentication MUST be cryptographically bound to the ciphertext and relevant protocol context.

A frame that passes CRC validation is only structurally intact according to this checksum. It is not trusted until the security and authorization checks have succeeded.

## 6. Resource limits and defensive parsing

The codec is an untrusted-input boundary. It MUST be safe when fed arbitrary bytes from a remote peer, corrupted storage, fuzzers, or a malicious caller.

### 6.1 Maximum frame size

Every encode/decode call MUST receive an explicit maximum frame size. A production configuration SHOULD define a single authoritative limit and apply compatible limits at:

1. transport frame-length parsing;
2. protected-frame processing;
3. frame decoding;
4. envelope decoding;
5. any subsequent decompression or payload parser.

The reviewed distributed configuration permits frame limits from 24 bytes through 16 MiB. The default is 1 MiB. The codec itself must honor the value supplied by its caller rather than silently substituting a larger global default.

The maximum is inclusive: a frame exactly equal to the configured maximum may be accepted if all other rules pass; one byte over MUST be rejected.

### 6.2 Allocation discipline

The decoder MUST validate the fixed header and declared payload length before allocating payload-owned storage. Since the public decoder returns a non-owning span, it SHOULD avoid copying the payload entirely.

The encoder MUST validate the total size before resizing the output vector. It MUST avoid unchecked expressions such as `payload.size() + FrameHeaderSize` when those expressions could overflow.

The protocol MUST NOT permit a remote length field to trigger unbounded allocation. No allocation may be based solely on an unvalidated peer-supplied length.

### 6.3 Malformed input

Malformed frames MUST fail closed. The codec MUST NOT:
- attempt to recover by skipping arbitrary bytes;
- accept truncated payloads;
- silently truncate oversized payloads;
- accept extra trailing data;
- reinterpret unknown versions;
- continue with partially decoded header values;
- mutate application or durable state.

Error handling at the caller boundary SHOULD distinguish malformed input, unsupported version, size-limit violation, checksum failure, authentication failure, and replay rejection where the surrounding API supports structured diagnostics. The current bool-returning API communicates only success/failure; callers MUST NOT infer a specific error category from undocumented output mutations.

## 7. Security and trust boundary

The frame protocol is not a security protocol.

The correct inbound order is conceptually:

1. Enforce transport-level frame-length bounds.
2. Obtain the protected frame without trusting its claimed identity.
3. Authenticate and authorize the peer/topic using the configured security provider.
4. Verify/decrypt the protected frame as required by that provider.
5. Decode the frame and validate magic, version, flags, sequence, length, and CRC.
6. Decode the event envelope and validate its schema and routing metadata.
7. Apply replay and deduplication policy using the appropriate durable state.
8. Only then allow the application delivery path to proceed.

The exact placement of embedded authentication verification may be provider-specific, but no unauthenticated frame may be dispatched to application handlers.

The implementation MUST NOT log:
- authentication proofs or bearer credentials;
- private keys, symmetric keys, or derived key material;
- decrypted payloads containing sensitive data;
- raw protected frames when they may contain secrets;
- unredacted security metadata that deployment policy classifies as confidential.

A checksum failure, authentication failure, authorization failure, or replay failure MUST be treated as rejection, not as a recoverable partial event.

The separate TCP transport documentation defines `TcpTransport` as a client transport. This frame protocol does not create a listener, server socket, inbound session manager, or bidirectional acknowledgement service. A deployment requiring inbound TCP sessions must provide the separately owned ingress service and session adapters described in `DISTRIBUTED_TRANSPORT.md`.

## 8. Transport framing is a separate layer

The 24-byte GPlatform frame header is not the same as the four-byte TCP length prefix used by the current `TcpTransport`.

The current TCP byte-stream contract is:

```text
+---------------------------+-------------------------------+
| 4-byte big-endian length  | GPlatform frame bytes         |
+---------------------------+-------------------------------+
```

The outer length is used to recover one complete frame from a TCP byte stream. The inner frame header is the versioned GPlatform protocol described here.

A transport MUST:
- preserve frame byte order and contents;
- deliver exactly one complete frame per receive operation;
- enforce its own maximum before allocating the declared frame;
- handle partial socket reads/writes correctly;
- serialize operations where its contract requires it;
- honor cancellation and deadlines;
- isolate independent connections/sessions;
- close or retire unusable connections after framing corruption.

A transport MUST NOT rewrite the inner frame fields or treat the outer TCP length as the event payload length.

## 9. Compatibility and protocol evolution

The wire format is a public interoperability contract. Once deployed, its constants and field meanings must be treated as stable.

### 9.1 Compatibility rules

- Existing field offsets and widths MUST NOT change within version 2.
- The magic value MUST remain stable for this protocol family.
- Version 2 MUST retain its little-endian encoding.
- The meaning of an assigned flag MUST NOT be changed in place.
- A reserved value MUST NOT be repurposed without compatibility analysis.
- Unknown versions MUST be rejected explicitly.
- New optional fields MUST NOT be appended to version 2 because the current frame layout has no extension-length mechanism.
- A new incompatible layout MUST use a new version and specify negotiation or deployment sequencing.

### 9.2 Version migration

A protocol revision proposal SHOULD include:
1. motivation and threat/compatibility analysis;
2. exact byte-level layout and test vectors;
3. supported sender/receiver combinations;
4. downgrade and unknown-version behavior;
5. flag registry changes;
6. size-limit and resource-impact analysis;
7. security review;
8. migration and rollback procedure;
9. interoperability tests against the previous supported version.

Version negotiation, if introduced, belongs in an explicitly specified handshake/control protocol. It must not be guessed from arbitrary payload bytes.

### 9.3 Test vectors

Every supported version MUST have deterministic golden test vectors containing:
- logical header inputs;
- payload bytes;
- complete expected frame bytes;
- expected decoded header;
- expected payload view;
- expected checksum;
- malformed variants and expected rejection.

Golden vectors SHOULD be language-neutral so independent implementations can verify byte-for-byte compatibility.

## 10. Concurrency, ownership, and lifetime

The codec functions should be stateless and reentrant. They MUST NOT use mutable global state, hidden caches, static scratch buffers, or shared mutable temporary storage.

Each concurrent caller must supply independent writable output objects. Concurrent writes to the same vector or header object remain the caller's data-race responsibility.

The input span is borrowed memory. The decoder's returned payload span MUST remain valid only while the original frame storage remains alive and unmodified. The API documentation and examples must make this lifetime rule explicit.

The codec does not provide synchronization for a shared `FrameHeader`, `std::vector`, or input buffer. Synchronization belongs to the object owner or transport/session layer.

## 11. Error and output-state guarantees

The public bool result should have a simple interpretation:

- `true`: a complete frame was successfully encoded/decoded and every contract check passed.
- `false`: no result may be consumed.

The preferred strong failure guarantee is:
- Encode failure leaves `output` unchanged.
- Decode failure leaves `header` and `payload` unchanged.
- Success replaces outputs with one complete result.
- No failure path publishes a partially encoded frame or partially trusted header.

The codec should remain allocation-conscious and should not introduce exceptions as an undocumented error channel. If allocation failure is allowed to propagate according to normal C++ container semantics, that behavior must be documented consistently; if the API is changed to be fully non-throwing, its allocation strategy and error reporting must be designed explicitly rather than merely adding `noexcept`.

## 12. Testing and verification strategy

The protocol must be tested independently from sockets and also through the distributed-node integration. A successful happy-path test alone is insufficient for a network-facing binary parser.

### 12.1 Unit tests

Required coverage includes:

- empty payload and smallest valid frame;
- representative payload sizes;
- maximum permitted frame and one byte over the limit;
- exact 24-byte header layout and every field offset;
- little-endian encoding of all integer widths;
- magic and version validation;
- zero sequence rejection;
- payload length smaller/larger than actual bytes;
- checksum correctness and payload bit-flip detection;
- header corruption;
- invalid and reserved flag combinations;
- truncated header at every byte boundary;
- truncated payload;
- trailing bytes;
- unknown protocol versions;
- output-state preservation on every failure;
- payload-span offset and lifetime documentation;
- deterministic encode/decode round trips.

### 12.2 Property and fuzz testing

A property-based suite SHOULD verify that for all valid bounded payloads and supported header values:

`DecodeFrame(EncodeFrame(header, payload))`

returns the original payload and the canonical decoded header.

Properties SHOULD also verify:
- encoded output never exceeds the configured maximum;
- successful decode consumes exactly one frame;
- every truncated prefix is rejected;
- arbitrary mutations are either rejected or decode to a fully valid frame;
- no parser operation reads outside the supplied span;
- no input-controlled length causes an over-limit allocation;
- repeated calls do not leak state across frames.

A libFuzzer target SHOULD exercise `DecodeFrame` with arbitrary byte sequences and a bounded maximum. Sanitizer runs SHOULD include AddressSanitizer and UndefinedBehaviorSanitizer; ThreadSanitizer is useful for surrounding concurrent integrations even though the codec itself should be stateless.

### 12.3 Integration tests

Integration coverage SHOULD prove that:
- the node rejects malformed frames before payload delivery;
- peer/topic sequence state is independent across topics;
- stale sequences and invalid equal-sequence retries are rejected;
- a valid retry is accepted only under the documented retry semantics;
- durable watermarks survive restart and recovery;
- authentication and authorization failures prevent frame delivery;
- transport maximums and codec maximums cannot disagree in a way that permits oversized allocation;
- TCP partial reads/writes do not change the inner frame bytes.

### 12.4 Build and analysis

The EventBus library is built as C++20 and includes `src/Distributed/DistributedEventProtocol.cpp` in `GPlatformLevel1EventBus`. The protocol header is installed with the public EventBus headers.

The owning build target and tests should retain strict compiler warnings. Tests, fuzzers, and benchmarks are optional build profiles; the protocol's correctness must not depend on any optional profile being enabled in production.

No benchmark result should be treated as a correctness guarantee. Performance work must preserve byte-for-byte compatibility and all validation rules.

## 13. Operational observability

The codec itself should remain free of logging and metrics dependencies. The node, security provider, and transport layers may expose bounded counters such as:

- frames encoded/decoded;
- malformed headers;
- unsupported versions;
- invalid flags;
- oversized frames;
- checksum failures;
- authentication/authorization failures;
- replay and stale-sequence rejections;
- transport truncation or timeout failures.

Metrics MUST avoid high-cardinality labels derived directly from untrusted peer-controlled values. Logs SHOULD include a safe error category and correlation context where available, but MUST NOT include secrets or raw sensitive payloads.

A CRC failure is a protocol-integrity event; it should be observable without exposing the frame contents.

## 14. Current repository implementation snapshot

This section records the observed implementation so that the specification is not mistaken for a claim that every target requirement is already present.

The reviewed `DistributedEventProtocol.hpp` currently declares:
- `FrameHeader` with magic, version, flags, payload size, sequence, and checksum;
- `FrameHeaderSize = 24`;
- bool-returning `EncodeFrame` and `DecodeFrame` functions.

The reviewed `DistributedEventProtocol.cpp` currently:
- writes a fixed magic value and version 2;
- serializes integer fields little-endian;
- writes a 24-byte header followed by the payload;
- computes CRC-32 over the payload;
- rejects a too-small maximum, payloads that exceed the 32-bit length field, oversized total frames, and zero sequence on encode;
- checks minimum/maximum frame size, magic, version, non-zero sequence, exact payload length, and CRC on decode.

The reviewed `DistributedEventNode.hpp` additionally rejects flag values greater than 2 and uses bit `0x02` for equal-sequence retry handling. The frame codec itself does not establish the peer/topic sequence policy.

The reviewed tests exercise successful frame encoding/decoding, payload corruption detection, node send/receive behavior, duplicate sequence rejection, and durable per-peer/topic sequence behavior. The owning CMake target compiles the implementation as part of the EventBus library.

The following target-contract areas require explicit verification or implementation before they may be claimed as complete:
- a named, centrally documented flag registry;
- explicit output-unchanged guarantees for all decode failures;
- systematic malformed/truncation/unknown-version/flag boundary tests;
- golden byte-level interoperability vectors;
- dedicated property-based and frame-decoder fuzz coverage;
- a documented protocol-version migration/negotiation policy.

This list is not an assertion that no related test exists anywhere in the repository; it identifies the requirements that must be proven specifically for this frame protocol.

## 15. Definition of done

The protocol is ready for production integration only when all of the following are true:

- [ ] The 24-byte version-2 wire layout is documented and frozen.
- [ ] All fields are serialized explicitly, independent of compiler ABI and host endianness.
- [ ] Magic, version, length, sequence, flags, and checksum are fully validated.
- [ ] Maximum-size enforcement occurs before any input-controlled allocation.
- [ ] Encode/decode success and failure output guarantees are documented and tested.
- [ ] The flag registry has stable names, values, and compatibility rules.
- [ ] CRC is clearly treated as accidental-corruption detection, never authentication.
- [ ] Protected-frame security covers the complete frame and is verified before dispatch.
- [ ] Sequence and retry semantics match the durable peer/topic state model.
- [ ] Golden test vectors are available for every supported version.
- [ ] Boundary, malformed, corruption, and truncation tests pass.
- [ ] Property/fuzz testing and sanitizer coverage exercise the decoder.
- [ ] Transport and codec frame limits are consistent.
- [ ] Public installation and downstream C++20 consumption are verified.
- [ ] Documentation does not claim server/listener, encryption, acknowledgement, or exactly-once behavior that this codec does not own.

## 16. Related source files

The following files define the closest protocol and integration boundaries:

- `DistributedEventProtocol.hpp` — public frame API.
- `../../../../src/Distributed/DistributedEventProtocol.cpp` — frame codec implementation.
- `DistributedEventEnvelope.hpp` — event-envelope serialization, separate from frame framing.
- `DistributedEventNode.hpp` — peer/topic security and sequence policy.
- `DistributedEventSecurity.hpp` — security-provider abstraction.
- `DistributedEventTransport.hpp` — transport contract.
- `TcpTransport.hpp` / `src/Distributed/TcpTransport.cpp` — TCP client transport and outer length prefix.
- `PeerStateStore.hpp` — durable sequence and processed-event state.
- `../../../../tests/DistributedEventTests.cpp` — distributed frame and node integration tests.
- `../../../../tests/DistributedTcpTransportTests.cpp` — TCP transport tests.
- `../../../../tests/DistributedReliabilityTests.cpp` — durable sequence and retry/recovery tests.
- `../../../../DISTRIBUTED_TRANSPORT.md` — supported distributed TCP topology.
- `../../../../CMakeLists.txt` — owning EventBus target and public header installation.

---

**Ownership:** Level 1 — Foundation / EventBus  
**Namespace:** `GPlatform::Events::Distributed`  
**Language standard:** C++20  
**Wire format documented here:** Version 2, 24-byte fixed header, little-endian integers  
**Document role:** Normative engineering specification and implementation acceptance contract
