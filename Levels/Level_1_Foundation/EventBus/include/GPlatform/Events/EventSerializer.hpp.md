# EventSerializer — Canonical Payload Serialization Contract

> **Document type:** Normative architecture and API contract  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Public header:** `include/GPlatform/Events/EventSerializer.hpp`  
> **Namespace:** `GPlatform::Events`  
> **Language baseline:** C++20  
> **Status:** Target-state specification. This document defines what a production-grade serializer contract must guarantee; it is not a claim that every capability below is already implemented by the current header.

## 1. Purpose and architectural identity

`EventSerializer<T>` is the typed boundary between an in-memory event payload of type `T` and its stable byte representation. It converts a value into bytes and reconstructs a value from bytes without making the producer, consumer, journal, or transport depend on the compiler's object layout.

The serializer is a **payload codec**, not an event bus, schema registry, envelope, persistence store, transport, security provider, or business-data owner.

Its central responsibility is deliberately narrow:

1. Encode one valid payload value into a deterministic, bounded byte sequence.
2. Decode one complete byte sequence into a valid payload value.
3. Reject malformed, unsupported, ambiguous, oversized, or semantically invalid representations without exposing a partially decoded value.
4. Preserve the payload's declared schema meaning across supported builds, platforms, and schema versions.

The serializer must be usable by local in-process event workflows and by durable or distributed workflows. The bytes it emits must not depend on pointer values, padding, host endianness, compiler ABI, process address space, or incidental container layout.

## 2. Ownership boundaries and non-goals

| Concern | Owner | Serializer relationship |
|---|---|---|
| Typed payload encoding and decoding | `EventSerializer<T>` implementation | Owns this conversion only |
| Event identity, source, timestamps, causation, correlation, trace, routing and classification metadata | `EventContext` / event envelope | Does not invent or silently rewrite these values |
| Event type, schema owner, version, field rules, compatibility and consumer allowlists | `EventSchema` / `EventSchemaRegistry` | Must agree with the selected schema; does not replace registry validation |
| Event acceptance, routing, delivery, retries and acknowledgements | EventBus and its policies | Does not decide delivery semantics |
| Journal record framing, sequence, CRC, recovery and atomic persistence | `EventJournal` and owning stores | Supplies payload bytes only; does not write journals |
| Network frame/envelope encoding and transport | Distributed EventBus protocol | May be composed with payload bytes; is not the network frame codec |
| Authentication, authorization, encryption, key lifecycle and audit | Event security and distributed security providers | Does not authenticate peers or claim confidentiality |
| Compression and content transformation | Explicit, separately governed codec stages | Must not silently transform payload bytes |

A serializer must never:
- generate or replace an `EventId`, sequence, schema version, tenant, project, trace, or producer identity;
- decide which consumer may read a payload;
- infer a schema from untrusted bytes and then authorize it;
- persist files, open sockets, access global registries, or start background threads;
- perform callbacks into application code while holding internal locks;
- execute decoded commands, object constructors with side effects, plugins, scripts, or arbitrary polymorphic type factories;
- claim exactly-once delivery, durable storage, peer authentication, encryption, or tamper-proofing.

## 3. Current public surface and its contract

The public header currently declares the following abstract shape:

```cpp
template<class T>
class EventSerializer {
public:
    virtual ~EventSerializer() = default;

    virtual bool Encode(
        const T& value,
        std::vector<std::byte>& output,
        std::string& error) const = 0;

    virtual bool Decode(
        std::span<const std::byte> input,
        T& value,
        std::string& error) const = 0;
};
```

This is the compatibility baseline of the header, not a complete serialization framework. The interface provides:
- a polymorphic, read-only codec contract;
- an owning output buffer for encoding;
- a non-owning, read-only input view for decoding;
- an explicit boolean success result and caller-provided diagnostic string.

The interface does **not**, by itself, specify a wire format, maximum payload size, schema negotiation, concrete serializer, registry, version parameter, exception policy, or thread-safety guarantee. Implementations and their owning integration must make these properties explicit. Future API evolution must preserve source/ABI compatibility intentionally rather than silently assuming that the current signature already carries these guarantees.

## 4. Required behavioral contract

### 4.1 Encode

For a valid input value, `Encode` must:
1. Validate all fields and invariants required by the selected payload schema.
2. Select a stable format version through an explicit implementation/configuration contract.
3. Produce a complete canonical representation.
4. Enforce the configured maximum encoded size before unbounded allocation or growth.
5. Return `true` only when the complete output is available and valid.
6. Clear or replace the diagnostic string consistently on success.

On failure, it must return `false`, provide a useful bounded diagnostic, and leave the caller's output unchanged. The recommended implementation strategy is to encode into a temporary vector and swap it into `output` only after all checks and writes succeed.

The encoder must not mutate the source value. It must not emit a prefix that could be mistaken for a complete payload.

### 4.2 Decode

For a valid byte sequence, `Decode` must:
1. Check total input size before allocating.
2. Validate format magic, format version, lengths, counts, offsets and all arithmetic for overflow.
3. Reject truncated input, invalid tags, invalid enum values, duplicate or forbidden fields, invalid text encodings and unsupported required features.
4. Validate the complete payload against the selected schema and semantic invariants.
5. Consume the complete input unless the format explicitly defines a separately framed extension region.
6. Commit the decoded value to the caller only after every validation stage succeeds.

On failure, it must return `false`, provide a bounded diagnostic, and leave the caller's `value` unchanged. Decode into a temporary value first; assign or move it to the caller only after complete success. Never expose a half-populated object.

A decoder must not accept a valid prefix while silently ignoring arbitrary trailing bytes. If an extensible format permits unknown fields, those fields must be structurally bounded and handled under a documented compatibility rule.

### 4.3 Error and exception semantics

The boolean result is authoritative. An empty or non-empty error string must never be used as a substitute for the return value.

- Success: return `true`; clear `error`.
- Failure: return `false`; set a stable, actionable, bounded message.
- No partial success: a failed operation must not publish partially written output or partially decoded state.
- No silent fallback: unsupported versions, malformed input, limit violations and schema failures must remain distinguishable.
- No exception leakage across the public codec boundary: implementations should translate expected allocation, parsing and user-defined conversion exceptions into failure diagnostics. Process-fatal conditions are not to be disguised as ordinary parse failures.
- Diagnostics must not include payload contents, credentials, secrets, or unrestricted attacker-controlled strings.

Where the wider EventBus error model is available, integrations should preserve a typed error category at the boundary and map it to the legacy string only where required by this interface.

## 5. Wire-format requirements

A production serializer must define a documented, versioned wire format. The format must be independent of native C++ object representation.

### 5.1 Canonical representation

The format specification must define:
- a format identifier or unambiguous type binding;
- a format version and its supported-version policy;
- integer widths, signed representation and byte order;
- floating-point representation and handling of NaN, infinities, and negative zero;
- string encoding, normalization policy if any, and invalid-text behavior;
- length-prefix width and maximum values;
- collection count encoding and ordering rules;
- optional, required, defaulted and unknown-field behavior;
- enum representation and unknown-enum policy;
- nested-value framing and recursion limits;
- canonical treatment of maps and unordered collections;
- exact end-of-input behavior.

Use explicit fixed-width integers and a declared byte order. Never serialize `sizeof(T)` bytes, raw structs, pointers, vtables, padding, allocator state, or compiler-specific object memory.

Equivalent logical values must produce identical bytes whenever canonicalization is part of the format contract. If a format intentionally preserves insertion order or another non-canonical property, document it and test it.

### 5.2 Determinism and reproducibility

For the same logical value and the same declared format/schema version, encoding must be deterministic. The output must not depend on:
- wall-clock time or random values;
- memory addresses or allocation order;
- thread scheduling;
- locale or process-global formatting state;
- unordered-container iteration order;
- host endianness or architecture;
- debug/release mode or compiler-specific padding.

Determinism supports stable hashes, reproducible journals, deduplication diagnostics, cross-platform replication and trustworthy regression tests. A hash is not an authentication mechanism.

### 5.3 Version separation

There are distinct version domains and they must not be conflated:

1. **Payload format version:** how the serializer's bytes are laid out.
2. **Event schema version:** the semantic contract registered for an event type.
3. **Envelope/protocol version:** how metadata and payload are framed for persistence or transport.
4. **Library/API version:** compatibility of the C++ interface and binary package.

Changing one does not automatically change the others. The format version must be discoverable from an explicit contract, not guessed from payload length or host type size. The schema version remains owned by the event context/envelope and schema registry.

## 6. Schema integration and compatibility

The serializer must operate under a schema identity selected by trusted application configuration or the event's validated context. It must not trust a schema name or version merely because untrusted bytes contain it.

Before encoding:
- resolve the registered descriptor for the payload's event type and intended schema version;
- verify that the descriptor belongs to the expected owner;
- validate required fields, types, constraints, enum sets and classification;
- enforce descriptor payload and context budgets;
- reject an unregistered or incompatible schema.

After decoding:
- validate the decoded value against the exact target schema version;
- apply defaults only where the schema explicitly defines them;
- reject missing required fields and invalid values;
- do not silently coerce values across incompatible types;
- preserve the distinction between absent, null, empty and defaulted values where the schema defines it.

Schema evolution must follow the registry's declared compatibility mode (Strict, Backward, Forward or Full). A serializer must not infer compatibility merely because it can parse the bytes. Compatibility is a relationship between producer and consumer schema contracts, not just a parser capability.

For durable historical events, the system must retain enough schema/format metadata and migration code to interpret supported historical records. Migration must be explicit, testable and non-destructive. Never rewrite historical payloads in place as an implicit side effect of reading them.

## 7. Resource limits and hostile-input resistance

Deserialization is an untrusted-input boundary even when bytes originate from a local journal. A production implementation must have explicit, configurable, finite budgets for at least:

- maximum encoded payload bytes;
- maximum decoded string bytes;
- maximum collection entries;
- maximum nesting depth;
- maximum total decoded fields/nodes;
- maximum aggregate allocation or decoded-memory budget;
- maximum diagnostic length;
- maximum work per decode operation where complexity can grow with input.

All length calculations must be checked before addition, multiplication, conversion, slicing or allocation. Reject integer overflow, negative-to-unsigned conversion, out-of-range offsets and impossible count/length combinations.

The decoder must:
- avoid allocating directly from unchecked lengths;
- avoid quadratic parsing for attacker-controlled collections;
- avoid recursion without a strict depth limit;
- reject malformed UTF-8 if UTF-8 is the declared string format;
- reject duplicate fields unless the schema explicitly defines duplicate semantics;
- reject invalid discriminants and enum values;
- avoid decompression bombs and expansion-ratio attacks if compression is added;
- avoid unbounded copies and unnecessary second full-size buffers.

Limits must be checked consistently on encode, decode, journal replay and transport admission. A limit failure must be explicit; do not truncate, partially decode, or silently drop bytes.

## 8. Data classification, privacy and cryptographic boundaries

The serializer must respect the event's declared `DataClassification` and schema field classifications. It must not lower a classification, remove a confidentiality label, or make a restricted field appear public through conversion.

- Classification and authorization are enforced by the EventBus/schema/security boundary, not by a codec's ability to parse bytes.
- A serializer must not write payload values to logs, traces, metrics labels, exceptions or debug output.
- Error messages should identify the failed field or rule only when that metadata is safe to disclose.
- Redaction must be an explicit policy applied before persistence or diagnostic export; it must not silently alter the canonical event payload.
- Encryption, authentication tags, key rotation, peer authentication and replay protection belong to the security/transport layer.
- CRC or a checksum can detect accidental corruption but does not provide authenticity or confidentiality.

If encrypted payload storage is required, encryption must be applied by the approved security provider with authenticated metadata binding. The serializer must not invent cryptography or embed static keys.

## 9. Ownership, lifetime and concurrency

The interface uses `std::span<const std::byte>` for input. The span is non-owning:
- the caller must keep the backing bytes alive and immutable for the duration of `Decode`;
- the implementation must not retain the span or pointers into it after return;
- decoded strings, containers and byte buffers must own their resulting data unless the type's documented contract explicitly uses safe shared ownership.

The output vector is caller-owned. The serializer must not retain references, iterators or pointers into it after return.

Implementations should be stateless and re-entrant. A single const serializer instance should be safe for concurrent calls unless its concrete contract explicitly documents a narrower guarantee. Any shared caches must be bounded, synchronized, and must not change the encoded representation. No arbitrary application callbacks should execute under serializer-internal locks.

The implementation must not keep references to the caller's `T`, `output`, `input`, or `error` after the call completes.

## 10. Composition with the EventBus pipeline

The expected conceptual flow is:

```text
Typed payload T
    |
    v
Event schema lookup + owner/version validation
    |
    v
Event schema validation
    |
    v
EventSerializer<T>::Encode
    |
    v
Canonical payload bytes
    |
    +--> Local durable store / journal record
    |
    +--> Distributed event envelope
              |
              v
         Protocol frame + security provider + transport
```

The reverse flow validates the outer record/frame and trusted event metadata first, selects the permitted schema/codec, decodes the payload, validates the decoded value, then allows the EventBus delivery pipeline to proceed.

The exact ordering of authorization and payload decoding must be chosen by the owning security design to prevent unauthorized disclosure and unsafe parser exposure. In all cases, parsing bytes is not authorization.

The serializer emits only payload bytes. The distributed `EventEnvelope` remains responsible for event identity, sequence, timestamps, routing identifiers, trace fields, schema version and classification. The protocol frame remains responsible for its own framing and integrity checks. Neither layer should be duplicated inside the payload codec.

## 11. Failure taxonomy and recovery behavior

Implementations and integrations should distinguish at least these failure classes, even if the current interface maps them to a string:

| Failure | Required behavior |
|---|---|
| Invalid source value | Reject encoding; leave output unchanged |
| Unsupported format version | Reject decoding; do not guess a fallback |
| Schema not registered / wrong owner | Reject before accepting payload |
| Schema incompatibility | Reject with version context |
| Truncated input | Reject; never accept a valid prefix |
| Trailing bytes | Reject unless explicitly defined by the format |
| Invalid length/count/overflow | Reject before unsafe allocation |
| Resource budget exceeded | Reject without partial result |
| Invalid text/enum/discriminant | Reject deterministically |
| Corrupt payload | Reject; do not repair by inventing values |
| Allocation/conversion failure | Return explicit failure; preserve caller state |
| Unsupported optional feature | Follow the declared compatibility policy, never silently reinterpret |

A serializer must be deterministic under repeated attempts with identical inputs and configuration. It must not modify persistent state, advance event sequence numbers, acknowledge delivery, or delete/rewrite journal records during a failed operation.

Recovery of a durable record is owned by the store/journal. The codec reports whether the payload can be interpreted; it does not decide whether a damaged journal tail is repairable.

## 12. Testing and verification contract

A production serializer requires dedicated tests for each concrete payload type and each supported wire-format version. Existing EventBus binary and distributed protocol tests are useful patterns, but they do not by themselves prove that `EventSerializer<T>` is implemented or covered.

### 12.1 Unit and contract tests

- round-trip encode/decode for representative and boundary values;
- deterministic encoding of equivalent values;
- exact expected byte vectors for every stable format version;
- empty, minimum and maximum valid payloads;
- required/optional/defaulted field behavior;
- enum and numeric boundary validation;
- exact input consumption and trailing-byte rejection;
- output/value unchanged on every failure path;
- error cleared on success and bounded on failure;
- self-contained public-header compilation;
- polymorphic lifetime and virtual destruction behavior.

### 12.2 Schema evolution tests

- old producer to new consumer for every declared compatibility direction;
- new producer to old consumer where the registry permits it;
- missing required field, new optional field, default values and unknown fields;
- incompatible type changes, enum changes, classification changes and owner mismatch;
- historical fixture decoding across supported format versions;
- explicit migration tests with before/after semantic equality.

### 12.3 Robustness and security tests

- every truncation boundary of representative encoded values;
- random byte input and structured mutation;
- corrupted magic, version, lengths, counts, offsets and discriminants;
- integer overflow and allocation-budget attacks;
- deep nesting and pathological collection sizes;
- malformed UTF-8, duplicate fields and trailing data;
- repeated decode under sanitizers;
- exception injection where the implementation can fail allocation or conversion;
- concurrent encode/decode on a shared instance;
- cross-platform golden vectors on supported compilers/architectures.

Fuzz targets must be deterministic, bounded in memory/time, and must treat every input byte as hostile. A fuzz test must assert no crash, out-of-bounds access, undefined behavior, unbounded allocation, hang, or partial state publication.

### 12.4 Build and package tests

- compile the public header as a standalone include;
- compile a real concrete serializer through the exported `GPlatform::Events` target;
- verify install-tree include paths and transitive dependencies;
- test Debug and Release configurations;
- test supported compiler/platform combinations;
- ensure no test-only dependency leaks into the production target.

## 13. Performance requirements

Performance optimization must preserve the behavioral contract. Measure representative payload distributions, not only tiny synthetic values.

Track:
- encode/decode throughput and latency percentiles;
- bytes allocated and peak temporary memory;
- payload-size scaling;
- malformed-input rejection cost;
- contention under concurrent calls;
- copy count and avoidable allocations.

Reserve output capacity only after validated size estimates. Prefer bounded append/read helpers and span-based parsing. Zero-copy decoding may be used only when lifetime and immutability can be proven; it must not create dangling views into temporary input buffers.

Do not claim zero-copy, allocation-free, lock-free, constant-time, or a throughput target without measurement and an explicit supported workload.

## 14. API evolution requirements

The current abstract interface is intentionally small. Any future extension for options, limits, format-version selection, typed errors, allocator/resource budgets, or schema context must:
- preserve existing consumers where compatibility is promised;
- define defaults that are safe and finite;
- avoid ambiguous overload behavior;
- specify ownership and lifetime;
- keep the public header self-contained;
- update CMake export/install rules and downstream examples;
- include compile-time and runtime compatibility tests.

Do not add a second competing serialization abstraction or put event-envelope responsibilities into `EventSerializer<T>`. Concrete codec selection should be explicit and owned by the EventBus/schema integration. A registry, if introduced, must have clear ownership, stable type identity, deterministic registration conflict behavior, and thread-safe lifetime.

## 15. Acceptance criteria for production readiness

The serializer subsystem is production-ready only when all applicable criteria below are evidenced:

- [ ] Every supported event payload type has an explicit concrete codec or a documented, safe codec strategy.
- [ ] The wire format is versioned, documented, deterministic and platform-independent.
- [ ] Schema identity and schema compatibility are resolved through the authoritative registry.
- [ ] Encode and decode enforce finite size, depth, count and allocation budgets.
- [ ] Failure leaves caller-owned output and destination values unchanged.
- [ ] Malformed, truncated, oversized, unsupported and trailing data are rejected.
- [ ] Sensitive payloads are never exposed through diagnostics or accidental logs.
- [ ] Authentication/encryption are provided by the correct security layer, not falsely attributed to serialization.
- [ ] Thread-safety, re-entrancy and buffer lifetime are documented and tested.
- [ ] Golden-vector, round-trip, schema-evolution, property, fuzz and sanitizer tests pass.
- [ ] Public header, library target, install/export package and downstream use are verified.
- [ ] Performance claims are supported by reproducible benchmarks.
- [ ] Historical format support and migration policy are explicit.

A checkbox is complete only when supported by implementation and test evidence. This target-state document must not be used as proof that the current implementation already satisfies it.

## 16. Related GPlatform contracts

- `Event.hpp` — typed event payload and `EventContext` composition.
- `EventContext.hpp` — identity, schema version, classification, routing and trace metadata.
- `EventSchema.hpp` — schema descriptors, field constraints and compatibility modes.
- `EventSchemaRegistry.hpp` — authoritative registration, validation, compatibility and persistence.
- `EventSecurity.hpp` — principal, authorization request and audit boundary.
- `EventJournal.hpp` — durable journal framing, replay and recovery.
- `Distributed/DistributedEventEnvelope.hpp` — event metadata plus payload envelope.
- `Distributed/DistributedEventProtocol.hpp` — transport frame contract.
- `tests/EventBinaryPropertyTests.cpp` and `tests/EventBinaryFuzz.cpp` — existing binary robustness-testing patterns.
- `tests/EventSchemaRegistryPersistenceTests.cpp` — schema catalog and compatibility testing pattern.
- `../README.md` — EventBus system-wide architecture, guarantees and ownership.

## 17. Maintenance rule

When the public interface, concrete codecs, wire format, schema integration, limits, security boundary, build target or tests change, update this document in the same change. Keep the distinction between **implemented**, **tested**, **verified**, and **planned** explicit. Do not document aspirational behavior as an implemented guarantee.
