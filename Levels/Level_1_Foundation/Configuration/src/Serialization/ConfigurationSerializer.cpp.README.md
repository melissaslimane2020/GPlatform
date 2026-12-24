# ConfigurationSerializer.cpp — Architectural and Engineering Specification

**Target source:** `Levels/Level_1_Foundation/Configuration/src/Serialization/ConfigurationSerializer.cpp`  
**Module:** `Levels/Level_1_Foundation/Configuration`  
**Namespace:** `GPlatform::Configuration`  
**Layer:** Level 1 — Foundation / Configuration / Serialization  
**Public serializer contract:** `include/GPlatform/Configuration/ConfigurationSerializer.hpp`  
**Matching reader contract:** `include/GPlatform/Configuration/ConfigurationDeserializer.hpp`  
**Value model:** `include/GPlatform/Configuration/ConfigurationValue.hpp`

> **Normative intent.** This document specifies the architecture, invariants, failure behavior, security boundaries, compatibility policy, and verification standard that this translation unit and its companion codec must satisfy. It describes the required end state, not a declaration that every requirement is already implemented. A requirement is complete only when production code, integration, and an executable test prove it.

---

## 1. Mission

The serializer is the canonical typed-payload encoder at the boundary between the in-memory Configuration model and the persistence provider. Its job is to transform a supported `ConfigurationValue::Object` into a deterministic, bounded, versioned byte sequence that can be parsed without ambiguity by the matching deserializer.

It must:

1. Preserve the exact supported value type and value.
2. Produce canonical bytes for logically equivalent objects.
3. Make the payload self-identifying and versioned.
4. Reject values and documents outside the format's explicit resource limits.
5. Fail atomically: either return the complete payload or return a structured error.
6. Be independent of filesystem, platform, cryptographic, authorization, schema-policy, and transaction concerns.
7. Have a matching reader with strict, symmetric parsing rules and safe legacy-import behavior.
8. Remain deterministic across supported platforms, locales, process runs, and compiler configurations.

The serializer is a codec, not a persistence subsystem. It must not write files, select paths, make backups, encrypt data, authenticate a snapshot, validate business policy, resolve profiles, authorize callers, publish events, or commit revisions.

## 2. Architectural position

The serializer belongs inside the Level 1 Configuration module. The intended save pipeline is:

```text
Caller / Configuration adapter
          |
          v
ConfigurationService
  - identity and authorization
  - schema and context validation
  - revision / transaction rules
  - secret access policy
          |
          v
ConfigurationSnapshot
          |
          v
FileConfigurationStore (or another ConfigurationStore)
  - snapshot metadata
  - explicit secret transformation via ConfigurationSecretProtector
  - payload framing / envelope version
          |
          +----> ConfigurationSerializer
          |        - typed value encoding only
          |        - canonical GPC payload
          |
          v
Store envelope
  - revision and snapshot format version
  - profile / source / secret metadata
  - integrity digest
  - optional keyed authentication
          |
          v
Private temporary file -> flush -> atomic publication
          |
          v
Backup / recovery lifecycle
```

Loading is the reverse trust pipeline, not simply the reverse function call:

1. The store reads a bounded private file.
2. It recognizes the outer envelope generation and validates its structure.
3. It validates the integrity digest and, when configured, keyed authentication before trusting the payload.
4. It separates envelope metadata from the typed payload.
5. It invokes the matching deserializer on the exact payload slice.
6. It restores protected values only through the configured secret-protection component.
7. It reconstructs a candidate snapshot and checks metadata consistency.
8. The service validates schema, context, revision, and policy before publishing the candidate.

A successful codec parse is not proof that a snapshot is authentic, authorized, schema-valid, current, or safe to apply.

## 3. Ownership boundaries

| Responsibility | Owner |
|---|---|
| Canonical typed payload encoding | `ConfigurationSerializer` |
| Typed payload parsing and legacy payload recognition | `ConfigurationDeserializer` |
| Value alternatives, equality, and object ordering | `ConfigurationValue` |
| Key paths and key grammar | `ConfigurationPath` |
| Required keys, types, ranges, nested rules, constraints, context | `ConfigurationSchema` and `ConfigurationValidator` |
| Snapshot revision and active profile/source metadata | `ConfigurationSnapshot` and service/store contracts |
| Secret classification and secret-key metadata | Schema/service/store; never key-name guessing in the codec |
| Secret protection and platform key management | `ConfigurationSecretProtector` implementations |
| Envelope framing, digest, HMAC, file permissions, atomic replace | `FileConfigurationStore` and `ConfigurationAuthenticator` |
| Concurrent commit and conflict detection | `ConfigurationService`, transactions, and store |
| Backups and restore selection | `ConfigurationBackupRepository` and recovery components |
| Authorization and audit | Configuration authorization/authenticator/audit components |
| Event publication | Configuration event adapter / EventBus integration |

No helper in this source may become a second owner of a concern in the table. Avoid circular dependencies and avoid importing platform headers or store implementation headers into the codec.

## 4. Public API and translation-unit contract

The stable public serializer operation is conceptually:

```cpp
ConfigurationResult<std::string>
ConfigurationSerializer::Serialize(
    const ConfigurationValue::Object& values) const;
```

Required API properties:

- Accept the input by const reference and never mutate it.
- Return the complete encoded payload on success.
- Return the module's `ConfigurationResult` / `ConfigurationError` on expected format failures.
- Remain logically stateless; no mutable process-global codec state.
- Be safe for concurrent calls when each call has independent input and output.
- Keep implementation details, parser state, limits, tags, and format helpers private to source files.
- Avoid adding overloads that produce subtly different encodings.
- Keep the public header small and free of filesystem, platform, and cryptographic dependencies.

### 4.1 Serializer/deserializer source ownership

The conceptual ownership is two distinct operations and two public contracts. The build should make it clear which translation unit owns each implementation. If the deserializer implementation remains physically colocated in this source for a transitional reason, that is an implementation-layout exception, not permission to merge the public responsibilities. The preferred maintainable layout is:

- `src/Serialization/ConfigurationSerializer.cpp`: encoder and canonical format helpers.
- `src/Serialization/ConfigurationDeserializer.cpp`: current-format parser and compatibility readers.
- Shared private format constants/grammar helpers only when they do not create a public API or obscure ownership.

Any split must update the module CMake source list and preserve exactly one definition of every public method. Do not move legacy parsing into the serializer merely because both directions share a file today.

## 5. Supported value domain

The codec must preserve every alternative in `ConfigurationValue::Storage`:

| Value | Required semantics |
|---|---|
| `std::monostate` | Explicit null value; never silently omitted |
| `bool` | Exact false or true |
| `std::int64_t` | Exact signed 64-bit value, including both extrema |
| `double` | Finite value with round-trip-safe representation |
| `std::string` | Exact byte sequence and byte length, including embedded NUL |
| `ConfigurationValue::Array` | Exact element count, order, nesting, and element types |
| `ConfigurationValue::Object` | Exact key/value associations and nested types; canonical key order |

The root document value is always an object. A document whose root is null, scalar, or array is invalid for this API.

No implicit coercion is allowed. In particular:

- Integer is not floating point.
- Boolean is not a string or integer.
- Null is not a missing member.
- Empty string is not null.
- Empty array/object is not an absent value.
- A nested object remains an object at every depth.

### 5.1 String contract

The binary codec is length-based. It must not use NUL termination or delimiter scanning to determine the end of a string. It must preserve embedded NUL and arbitrary byte sequences exactly.

Whether configuration keys and user-facing strings must be valid UTF-8 is a higher-level input/schema contract. If UTF-8 validity is ever enforced by the codec, that is a format behavior change and must be specified and compatibility-tested; do not add locale-dependent or undocumented text normalization.

Empty strings are representable. Empty object keys are a key-policy concern for `ConfigurationPath` / schema validation; the codec must preserve the representation without inventing a different meaning.

## 6. Canonical GPC payload format

### 6.1 Format identity

The current typed payload generation is identified by the exact prefix:

```text
GPC2\n
```

GPC is the inner typed payload format. It is not the outer persisted snapshot envelope. In particular, the GPC payload generation must never be confused with a GPCS envelope generation, snapshot revision, module semantic version, or schema contract version.

The serializer writes one current canonical format. The deserializer may read explicitly supported historical formats. The writer must not emit an old generation simply because the reader can import it.

### 6.2 Canonical grammar

The current GPC2 representation is compact, typed, and length-delimited:

| Tag | Meaning | Encoding |
|---|---|---|
| `n` | null | tag only |
| `b0` | false | tag plus literal `0` |
| `b1` | true | tag plus literal `1` |
| `i` | signed integer | canonical decimal digits followed by `;` |
| `d` | finite double | canonical round-trip decimal followed by `;` |
| `s` | string | `s` + unsigned byte length + `:` + exactly that many bytes |
| `a` | array | `a` + element count + `:` + exactly that many encoded values |
| `o` | object | `o` + member count + `:` + each encoded string key and its encoded value |

The root is encoded using the object tag. There are no implicit separators between adjacent values. Only the explicit prefix and grammar delimiters separate tokens.

Illustrative shape (not a complete fixture):

```text
GPC2\no2:s4:name s5:Editor s5:count i42;
```

Whitespace shown in explanatory examples is not part of the grammar unless it is included in a length-delimited string.

### 6.3 Canonical numeric rules

- Use locale-independent integer and floating-point conversion.
- Integer output has no leading plus sign and no unnecessary leading zeroes.
- The integer parser must consume the entire token and reject overflow.
- Floating-point output must round-trip the supported finite `double` value.
- Reject NaN and positive/negative infinity.
- Do not silently normalize negative zero unless a future format version explicitly defines that canonicalization.
- Use checked conversion results; a failed `to_chars` / `from_chars` operation is a failure, never partial output.
- Do not use locale-sensitive streams or formatting.

### 6.4 Canonical object order

The value model uses an ordered map with a transparent comparator. The serializer must emit object members in the map's stable key order, independent of insertion order. It must not sort with the current locale, filesystem collation, case folding, or platform-specific APIs.

Array order is semantically meaningful and must be preserved exactly.

### 6.5 Canonicality invariant

For the same logical object and the same GPC generation, serialization must return byte-for-byte identical output across repeated calls and supported platforms.

No timestamp, random nonce, process ID, thread ID, absolute path, environment value, machine identifier, or runtime address may enter the GPC payload. Such metadata belongs to a separately versioned envelope when needed.

## 7. Resource limits and hostile-input defenses

The codec is a parser/encoder boundary for durable data and must be bounded by explicit, documented resource limits. The current baseline contract is:

| Limit | Baseline |
|---|---:|
| Maximum complete GPC document | 16 MiB |
| Maximum entries in an individual array or object | 100,000 |
| Maximum nested value depth | 64 |

These limits apply to both encoding and decoding unless a deliberate compatibility exception is documented.

Required defenses:

1. Reject an oversized input before parsing or allocating based on its contents.
2. Check every container count before reserve/iteration.
3. Check every string/key length against the remaining input and the document budget before allocation/copy.
4. Use overflow-safe arithmetic for lengths, offsets, counts, and output growth.
5. Check nesting before descending recursively.
6. Reject malformed, empty, overflowed, or non-canonical numeric tokens as specified by the grammar.
7. Bound total work, not only each individual container. A document with many nested containers must remain within the overall byte and depth budget.
8. Do not trust a declared count or length merely because it fits in `size_t`.
9. Never allocate based on an unchecked attacker-controlled value.
10. On failure, discard local partial output/state and return no partially decoded object.
11. Keep limits centralized and named. Do not let serializer and deserializer drift through duplicated magic numbers.
12. Treat limit changes as compatibility/security changes requiring boundary tests and review.

If the implementation uses recursion, the depth limit must be checked before recursive descent. An iterative parser is acceptable if it enforces the same nesting and total-work invariants.

## 8. Serialization algorithm and postconditions

A correct serialization operation should follow this sequence:

1. Initialize a local output buffer with the exact current GPC prefix.
2. Establish a bounded output budget.
3. Encode the root object through the same value encoder used for nested objects.
4. For each value, validate depth and supported alternative before emitting its tag.
5. For strings and keys, emit a checked byte length and then exactly the original bytes.
6. For arrays, emit the count and encode elements in their original order.
7. For objects, emit the count and encode key/value pairs in canonical map order.
8. Reject any conversion failure, unsupported alternative, non-finite number, or limit violation.
9. Confirm the final document size is within the bound.
10. Return the complete buffer only after all checks pass.

Postconditions on success:

- Prefix is exactly the declared GPC generation.
- Root is an object.
- Every input member is represented exactly once.
- No value is silently dropped, truncated, or coerced.
- Output is canonical and deterministic.
- Output is within all resource limits.
- Input remains unchanged.

Postconditions on failure:

- A structured error is returned.
- No partial payload is returned as a successful result.
- No secret or full input value is copied into the error message.
- No external state has been mutated.

## 9. Deserialization contract and symmetry

The companion deserializer is a security-sensitive parser because persisted bytes may be truncated, corrupted, maliciously modified, or generated by an older application.

It must:

- Recognize the exact current prefix and only explicitly supported legacy prefixes.
- Reject unknown or unsupported future format versions; never guess.
- Parse every tag according to one grammar.
- Require a root object.
- Reject unknown tags, invalid booleans, malformed delimiters, empty numeric tokens, overflow, non-finite doubles, invalid lengths, and excessive counts/depth.
- Reject duplicate object keys rather than selecting first-wins or last-wins.
- Consume the complete payload and reject trailing bytes.
- Preserve embedded NUL and exact string lengths.
- Avoid out-of-bounds access, unchecked arithmetic, unbounded allocation, and uncontrolled recursion.
- Return no partially decoded object.
- Never include raw payload bytes or secret values in diagnostics.

The core round-trip property is:

```cpp
const auto encoded = ConfigurationSerializer{}.Serialize(input);
assert(encoded);

const auto decoded = ConfigurationDeserializer{}.Deserialize(encoded.Value());
assert(decoded);
assert(decoded.Value() == input);
```

The reverse canonicality property is also required: for every accepted current-format payload, parsing and re-serializing its value must produce the canonical byte representation for that format generation.

Round-trip tests alone are insufficient. Malformed-input, boundary, fuzz, golden-format, and compatibility tests are required.

## 10. Legacy import and migration boundaries

Legacy formats are read-only compatibility inputs. They must never become alternate output modes of the current serializer.

The compatibility boundary must be explicit and allow-listed. For every legacy generation, document:

- Exact identifying header or recognition rule.
- Supported data types and grammar.
- Escaping rules.
- Duplicate-key behavior.
- Comment/whitespace behavior.
- Maximum document size and entry count.
- Secret-handling restrictions.
- Lossless conversion rules.
- Error category for malformed, unsupported, or unsafe content.
- Whether a successful import triggers a separate store-level rewrite to the current envelope.

Migration must be lossless or fail. Unknown legacy types must not be dropped, converted to strings, or replaced with defaults to force a successful import.

### 10.1 Legacy key/value data and secrets

Key-name heuristics are not an authoritative secret-classification system. Legacy import may contain a narrowly scoped compatibility guard to reject known plaintext-secret patterns, but it must not be mistaken for schema-driven secret classification.

The normative rule is:

- Secret status is explicit metadata owned by schema/service/store.
- Plaintext secret values must not be written into the generic persisted payload.
- The store protects secret values through `ConfigurationSecretProtector` before durable persistence.
- A legacy plaintext secret must be rejected, not silently migrated as an ordinary string.
- A legacy protected marker may only be accepted when the exact historical protection contract is known and the corresponding platform/protector can safely restore it.
- Import must never claim that a marker string is encrypted merely because it resembles a prefix.

### 10.2 Migration atomicity

The codec only converts a legacy representation to typed values. It does not rewrite files. The store/service migration flow must:

1. Read and validate the old representation.
2. Build a candidate snapshot without publishing it.
3. Apply secret and schema policy.
4. Validate metadata and revision rules.
5. Persist the current format through the normal atomic store path.
6. Retain the old valid source or backup until the new committed representation is durable.
7. Be idempotent across retries and process restart.

A failed migration must leave the previous durable configuration recoverable.

## 11. Security and privacy

The serializer must not be treated as an encryption or trust boundary.

### 11.1 Secret handling

- Never infer secret status from key names in the current typed codec.
- Never encrypt/decrypt inside the serializer.
- Never serialize an authorized secret wrapper by implicitly revealing it.
- Only serialize the representation deliberately supplied by the trusted store pipeline.
- The store must protect secret values before calling the generic payload encoder.
- The store must retain explicit metadata sufficient to identify and restore protected values.
- Plaintext secret lifetime in temporary buffers must be minimized and owned by the component that created those buffers.
- A generic `std::string` cannot promise that every copy created by the compiler, allocator, or downstream library has been erased.
- Do not log values, encoded payloads, or plaintext fragments.

### 11.2 Integrity and authenticity

- A plain hash (for example SHA-256) detects accidental corruption only when the expected digest is trusted.
- An attacker able to rewrite both payload and digest can recompute an unkeyed digest.
- Tamper resistance requires a keyed authenticator such as the module's HMAC-backed `ConfigurationAuthenticator`, or an equivalent reviewed authenticated envelope.
- Authentication belongs to the outer store envelope, not GPC.
- The codec must not claim that its output is authenticated, signed, encrypted, or confidential.

### 11.3 Error and diagnostic hygiene

Errors may report the failure category, format generation, bounded offset, and safe configuration path when policy permits. They must not echo string values, secret plaintext, complete serialized input, or arbitrary attacker-controlled payload excerpts.

## 12. Error model

The public operation must use the existing Configuration error/result model. Expected failure categories should remain distinguishable:

| Failure | Expected classification |
|---|---|
| Invalid/unsupported value or non-finite number | Invalid argument or the closest existing value/format category |
| Malformed typed payload | Parse |
| Unknown or unsupported format generation | Unsupported |
| Resource-limit violation | Parse for reader; invalid argument/limit category for writer, consistently documented |
| Missing/invalid secret protection metadata | Security |
| Store I/O / atomic replacement failure | Store-owned I/O category; never emitted by the codec |

The serializer must not return a generic success with truncated bytes. If the current error enum cannot express a materially distinct condition, extend it deliberately with caller impact and tests rather than adding brittle message-string inspection.

Error messages must be actionable, stable enough for tests, and free of secret-bearing values.

## 13. Relationship to schema, profiles, snapshots, and store

A value can be representable by GPC and still be invalid for the application. Conversely, a schema-valid value can exceed the codec's size/depth limits.

The service must validate before persistence:

- Required and unknown keys.
- Value types and allowed values.
- Numeric/string bounds.
- Nested object and array rules.
- Cross-setting constraints.
- Platform/environment/scope conditions.
- Mutability and ownership metadata.
- Production metadata and deprecation policy.
- Secret sensitivity and authorized access.

The codec must not validate profile precedence, resolve layers, interpret `ConfigurationContext`, decide active profiles, assign defaults, or choose revisions.

The store envelope owns snapshot-level data such as:

- Snapshot revision.
- Snapshot/envelope format version.
- Active profile.
- Value-source metadata.
- Explicit secret-key metadata.
- Integrity digest and optional keyed authentication.
- Path binding where required by the authenticator.

The inner GPC payload owns only the typed configuration object. Do not duplicate revision counters, active profile, file paths, backup indices, or transaction IDs inside the payload without a separately reviewed format decision.

## 14. Concurrency, determinism, and lifecycle

The codec should be stateless and reentrant.

- No mutable global buffers, caches, locale changes, or shared parser cursors.
- Each call owns its output buffer and parser state.
- Concurrent independent calls must not race or cross-contaminate output.
- Input is read-only for the duration of serialization.
- Returned strings own their bytes and do not reference the input.
- No background thread, callback, event publication, filesystem access, or shutdown hook is needed.
- The codec must not retain pointers or references after a call returns.

The serializer itself does not coordinate concurrent writers to the same file. That is a store/service responsibility enforced by revision checks, locking or equivalent concurrency controls, and atomic publication.

## 15. Performance and allocation expectations

Correctness and bounded behavior take priority over micro-optimization. Within those constraints:

- Reserve only from validated and bounded estimates.
- Avoid repeated full-buffer copies.
- Avoid building an intermediate JSON tree or converting every value to text.
- Prefer `to_chars` / `from_chars` for locale-independent numeric conversion.
- Do not use global scratch buffers.
- Avoid repeated key normalization or case folding in the canonical encoder.
- Keep algorithmic complexity linear in emitted bytes plus container traversal, subject to ordered-map iteration.
- Document any unavoidable copies, especially when the store stages secret-bearing values.

Any optimization must preserve byte-for-byte canonical output and all resource limits. Benchmark evidence may justify performance claims; source-level intuition alone does not.

## 16. Required verification strategy

The codec must have focused tests, not merely indirect coverage through service tests. Every test executable must be registered in the active module CMake and reflected in `Tests/TEST_MATRIX.md`.

### 16.1 Unit and property tests

Required cases:

- Null, false, true.
- Zero, negative integer, `INT64_MIN`, `INT64_MAX`.
- Finite doubles: zero, negative zero policy, subnormal, minimum/maximum finite, representative round-trip values.
- Empty and non-empty strings.
- Embedded NUL and arbitrary byte sequences.
- Empty and populated arrays/objects.
- Deeply nested mixed structures.
- Deterministic output across repeated calls.
- Deterministic object encoding regardless of insertion order.
- Input immutability.
- Serialize/deserialize equality for every supported alternative.
- Canonical parse/serialize stability.

### 16.2 Boundary tests

- Document exactly at the maximum size and one byte over.
- Container exactly at maximum entries and one over.
- Maximum permitted nesting and one level over.
- String/key length at the boundary and beyond.
- Count/length decimal overflow.
- Integer minimum/maximum and overflow.
- Floating-point finite extrema and non-finite values.
- Output growth near the document cap.
- Checked offset/length arithmetic.

### 16.3 Malformed-input tests

- Missing, truncated, or incorrect prefix.
- Empty input and prefix-only input.
- Unknown tag.
- Invalid boolean token.
- Missing numeric terminator.
- Empty, malformed, non-canonical, or overflowing numeric token.
- Invalid length/count delimiter.
- Declared string longer than remaining input.
- Truncated array/object.
- Object key encoded with a non-string tag.
- Duplicate object key.
- Non-object root.
- Trailing bytes after a valid root.
- Excessive nesting and counts.
- Random malformed byte sequences without crash, hang, unbounded allocation, or undefined behavior.

### 16.4 Legacy compatibility tests

Each supported legacy generation needs golden fixtures for:

- Valid minimal and representative documents.
- Every supported value type.
- Escaping and delimiter edge cases.
- Duplicate keys.
- Truncation and malformed escapes.
- Unsupported legacy types.
- Unprotected secret rejection.
- Protected-secret acceptance only under its documented historical contract.
- Idempotent migration to the current store format.
- Failed migration preserving the previous durable file.

### 16.5 Security and robustness tests

- No plaintext secret in the persisted generic payload.
- No secret value in error messages or diagnostics.
- Authenticated envelope tampering is rejected by the store.
- An unkeyed digest is not treated as authentication.
- Hostile declared lengths/counts cannot trigger excessive allocation.
- Fuzz the parser with sanitizers where supported.
- Run concurrent encode/decode calls under ThreadSanitizer or the platform's equivalent where available.
- Verify no partially decoded object is published on failure.

### 16.6 Integration tests

- File store writes and reads the exact current payload through the envelope.
- Snapshot revision and envelope version survive save/load.
- Secret metadata and protected values round-trip through the store.
- Corrupt or unauthenticated envelope rejection happens before accepting decoded configuration.
- Legacy import passes through schema and secret policy before commit.
- A failed write/migration leaves the prior committed snapshot recoverable.
- Installed-package consumer can link and use the public serializer/deserializer API.

### 16.7 Test reporting discipline

A source file existing is not proof that a test is built. A CMake target existing is not proof that it was run. A passing local test is not proof of cross-platform behavior.

Report separately:
- Test source present.
- Test target registered.
- Build completed.
- Test executed.
- Test passed.
- Platform/toolchain used.

Do not claim fuzzing, sanitizers, Windows, Android, concurrency, or failure-recovery verification unless those runs actually occurred.

## 17. Build and dependency contract

The module owns the library target `GPlatformConfiguration` and exports `GPlatform::Configuration`. This source must be compiled exactly once into that target.

Build requirements:

- C++20.
- No new third-party dependency for basic GPC encoding.
- No platform-specific source dependency in the codec.
- Keep public include paths stable.
- Preserve the module's existing Windows/Android platform selection policy; adding another platform is a separate backend and test task.
- If the serializer/deserializer are split into separate translation units, update `Configuration/CMakeLists.txt` and ensure package installation still exports the complete public headers and symbols.
- The package-consumer test must verify that consumers can link against the installed target, not merely the build-tree alias.

Do not run or trigger repository workflows as part of a documentation-only change.

## 18. Acceptance criteria

This component is ready only when all applicable criteria are true:

- [ ] Public serializer API is stable, const-input, stateless, and documented.
- [ ] All supported value alternatives round-trip without type/value loss.
- [ ] GPC2 grammar and canonicalization are specified and implemented identically by writer and reader.
- [ ] Object ordering and numeric formatting are deterministic across supported platforms.
- [ ] Document, container, string, and nesting limits are explicit and symmetric.
- [ ] All size/offset arithmetic and allocations are checked.
- [ ] Unsupported values and non-finite numbers fail explicitly.
- [ ] Parser rejects malformed tags, lengths, counts, duplicate keys, wrong roots, and trailing bytes.
- [ ] Legacy formats are read-only, explicit, bounded, and lossless-or-reject.
- [ ] Plaintext secrets cannot silently enter the generic persisted payload.
- [ ] Serializer does not perform I/O, encryption, authentication, authorization, schema validation, or transaction management.
- [ ] Store envelope integrity/authentication is validated by the store, not inferred from GPC.
- [ ] Focused unit, boundary, malformed-input, compatibility, security, and integration tests are active.
- [ ] CMake/package integration is verified.
- [ ] Test and platform claims reflect actual executed evidence.

A checked box requires implementation evidence and a corresponding test or justified architectural proof. This checklist is a target contract, not a declaration of current completion.

## 19. Change management and format evolution

Any change that affects persisted bytes must be reviewed as a data-format change.

Before changing GPC behavior:

1. State the compatibility problem and why an additive change is insufficient.
2. Define the new grammar and version marker.
3. Specify reader support and writer output policy.
4. Provide golden fixtures from prior supported versions.
5. Define migration and downgrade behavior.
6. Test old-reader/new-writer and new-reader/old-writer combinations where relevant.
7. Verify that store envelope versioning remains distinct.
8. Update this document, the public API contract, compatibility documentation, and test matrix in the same change.

Never silently change a tag's meaning, key ordering, numeric canonicalization, string semantics, limits, or legacy recognition while retaining the same format identity.

## 20. Non-goals

The serializer is not responsible for:

- JSON, YAML, TOML, INI, or user-editable text presentation.
- File paths, directory creation, file permissions, or file locking.
- Atomic save, flush-to-disk, backups, or crash recovery.
- HMAC, signatures, checksums, encryption, decryption, or key rotation.
- Secret discovery by key-name heuristics.
- Schema validation, default application, profile resolution, or environment overlays.
- Authorization, principal construction, audit, or policy decisions.
- Distributed configuration replication or synchronization.
- Runtime watchers, EventBus publication, or UI/editor integration.
- Application-specific interpretation of configuration keys.

These concerns must remain in their designated Configuration or host components.

---

## 21. Repository implementation notes (non-normative)

This section records the observed integration points to help maintainers locate the relevant contracts. It is not a substitute for checking the current source and does not certify that the target requirements are implemented.

- The public serializer declaration is in `include/GPlatform/Configuration/ConfigurationSerializer.hpp`.
- The public deserializer declaration is in `include/GPlatform/Configuration/ConfigurationDeserializer.hpp`.
- The value domain is defined by `ConfigurationValue.hpp` as null, boolean, signed 64-bit integer, double, string, array, and ordered object.
- The module build lists `src/Serialization/ConfigurationSerializer.cpp` in `GPlatformConfiguration`.
- `FileConfigurationStore` owns the outer snapshot envelope, secret transformation, integrity/authentication framing, private temporary files, backup staging, and atomic publication.
- The existing serializer header README is the public API-level contract. This source-level document complements it by defining the implementation algorithm, parser symmetry, resource controls, compatibility, and verification obligations.
- Legacy format handling must be evaluated together with `ConfigurationDeserializer`, `ConfigurationFormatMigrationTests.cpp`, `Documentation/LEGACY_COMPATIBILITY.md`, and the active store implementation.
- `Tests/CMakeLists.txt` and `Tests/TEST_MATRIX.md` determine which test sources are active; archived legacy tests are not active coverage merely because they remain in the repository.

When implementation and this specification differ, do not describe the implementation as complete by virtue of this document. Record the gap, implement it in the owning component, and add an executable test.
