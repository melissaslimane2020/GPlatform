# ConfigurationSerializer — Engineering Contract

**Applies to:** `include/GPlatform/Configuration/ConfigurationSerializer.hpp`  
**Module:** `Levels/Level_1_Foundation/Configuration`  
**Public namespace:** `GPlatform::Configuration`  
**Layer:** Foundation / typed configuration serialization  
**Companion implementation:** `src/Serialization/ConfigurationSerializer.cpp`  
**Related API:** `ConfigurationDeserializer.hpp`, `ConfigurationValue.hpp`, `ConfigurationResult.hpp`

> This document defines the required architectural contract and intended quality bar for the serializer. It is a specification, not a claim that every requirement below is already implemented or tested. The serializer must remain a small, deterministic codec; persistence, encryption, authentication, schema validation, migration orchestration, and recovery belong to their designated Configuration components.

---

## 1. Purpose and responsibility

`ConfigurationSerializer` converts a validated in-memory `ConfigurationValue::Object` into a bounded, deterministic, versioned byte representation suitable for the Configuration persistence pipeline.

Its responsibility is deliberately narrow:

1. Encode every supported `ConfigurationValue` alternative without losing type or value information.
2. Produce deterministic output for equivalent input objects.
3. Enforce format-level resource and representability limits before returning success.
4. Return structured errors instead of throwing format failures through the public API.
5. Preserve the exact byte sequence required by the matching `ConfigurationDeserializer`.
6. Remain independent of filesystem paths, operating-system APIs, secrets providers, policy engines, and storage lifecycle.

The serializer is not a general-purpose object serializer, a JSON writer, a file writer, an encryption provider, or a transaction manager. It must not perform I/O or mutate the supplied object.

## 2. Architectural position and ownership boundaries

The intended data flow is:

```text
ConfigurationService / ConfigurationSnapshot
        |
        | validate schema, revision and policy before persistence
        v
FileConfigurationStore
        |
        | protect designated secret values and assemble metadata
        v
ConfigurationSerializer
        |
        | deterministic typed payload (GPC format)
        v
FileConfigurationStore envelope
        |
        | format framing, integrity digest / keyed authentication,
        | atomic publication, backup and recovery
        v
Private configuration file
```

Loading follows the reverse direction: the store validates the outer envelope and its integrity/authentication, extracts the payload, invokes `ConfigurationDeserializer`, restores protected values through the configured secret protector, and returns a snapshot for service-level validation before publication.

Ownership must remain explicit:

| Concern | Owner |
|---|---|
| Typed value encoding and canonical payload bytes | `ConfigurationSerializer` |
| Typed payload parsing and legacy payload recognition | `ConfigurationDeserializer` |
| Value alternatives and in-memory object representation | `ConfigurationValue` |
| Schema, nested rules, constraints and contract versions | `ConfigurationSchema` / validator |
| Secret classification and protection metadata | Configuration service/store and secret-protection components |
| Encryption/decryption and platform key management | `ConfigurationSecretProtector` implementations |
| File envelope, integrity/authentication, permissions and atomic replacement | `FileConfigurationStore` |
| Revision conflict detection and commit semantics | `ConfigurationService` / transactions / store |
| Backups, recovery candidate selection and restore | recovery and backup repository components |
| Principal authorization and audit | policy and audit components |

No responsibility may silently migrate into the serializer. In particular, a serializer must never infer that a value is secret from a key name and must never encrypt, decrypt, authenticate, or write a file.

## 3. Public API contract

The public header is a stable, lightweight declaration. The core operation remains conceptually:

```cpp
ConfigurationResult<std::string>
ConfigurationSerializer::Serialize(
    const ConfigurationValue::Object& values) const;
```

Required properties:

- The input is a const reference; serialization must not modify it.
- The result contains the complete payload on success, or a structured `ConfigurationError` on failure.
- The operation is logically stateless and safe for concurrent calls on independent inputs.
- The method must not depend on a previously serialized document or mutable global state.
- The public header must not expose parser internals, format implementation helpers, file-store internals, cryptographic implementation details, or platform headers.
- New overloads must be introduced only when they represent a stable, necessary contract. Do not add a second serialization route with subtly different canonicalization rules.
- The matching deserializer is a separate public type. The serializer must not become responsible for parsing merely to simplify callers.

The public API should continue using the module's `ConfigurationResult<T>` and `ConfigurationErrorCode` conventions. Errors should identify the category and, where safe and useful, the affected configuration path. They must not include plaintext secret material or dump the entire input object.

## 4. Supported value model

The codec must preserve the complete supported `ConfigurationValue::Storage` type domain:

| Value alternative | Required representation behavior |
|---|---|
| `std::monostate` / null | Encode as an explicit null type, not as a missing key |
| `bool` | Encode exactly as false or true |
| `std::int64_t` | Preserve the exact signed 64-bit integer value |
| `double` | Preserve a finite floating-point value using a round-trip-safe representation |
| `std::string` | Preserve the exact byte sequence and length, including embedded NUL bytes |
| `ConfigurationValue::Array` | Preserve element count, order, nesting and each element's type |
| `ConfigurationValue::Object` | Preserve key/value associations and nested types; canonical key ordering is mandatory |

The root value is an object because the public serializer accepts `ConfigurationValue::Object`. A document must never silently coerce one type into another. For example, an integer must not be emitted as a floating-point value, a boolean must not be encoded as a string, and null must not be omitted.

The codec must reject values it cannot represent exactly. Non-finite floating-point values (NaN and positive/negative infinity) must be rejected unless a future explicitly versioned format defines their semantics. The implementation must not silently normalize them to null, zero, or strings.

### 4.1 String and key semantics

Strings and object keys are length-delimited, not delimiter-terminated. This is required to support arbitrary byte content without ambiguity. Lengths must be validated before allocation or copying.

The format contract must explicitly define whether strings are opaque UTF-8 or arbitrary byte strings. The preferred configuration contract is valid UTF-8 for user-facing text and keys, with validation performed at the appropriate schema/input boundary; the binary codec itself must remain length-safe and must not corrupt embedded bytes. If UTF-8 validity is enforced by the codec in a future format revision, that change must be documented and versioned rather than introduced as an undocumented behavior change.

Empty strings and empty keys must have explicit, consistent semantics. The serializer must not conflate an empty string with null, an absent key, or a zero-length document. Key policy (including whether empty keys are allowed) belongs to ConfigurationPath/schema validation and must be applied consistently before persistence.

## 5. Canonical and deterministic encoding

For the same logical object and the same format version, serialization must produce exactly the same bytes on every supported platform and across repeated executions.

Canonicalization requirements:

1. Object keys are emitted in the stable order defined by the object representation (currently the ordered map comparator); no locale-sensitive ordering is permitted.
2. Array order is preserved exactly.
3. Integer formatting is locale-independent and has no leading plus sign or unnecessary leading zeroes.
4. Floating-point formatting is locale-independent, finite-only, and round-trip-safe for the supported `double` domain.
5. Length and count fields use one canonical unsigned integer representation.
6. Each type has one canonical tag and one canonical grammar.
7. No timestamps, random identifiers, process IDs, thread IDs, machine paths, or environment-dependent data may be inserted into the payload.
8. Equivalent objects must not serialize differently because of insertion order, locale, platform, or process state.

Determinism is a contract, not an optimization. It enables meaningful snapshot comparison, stable hashes, reproducible tests, reliable backups, and predictable migrations. Any change to canonical output that affects persisted bytes requires an explicit format-version decision and compatibility tests.

## 6. Versioned payload format

The payload must be self-identifying and versioned. The current source defines the typed payload marker `GPC2\\n`; this README uses **GPC2** to identify that current typed payload generation. The outer file snapshot framing is a separate protocol (currently handled by `FileConfigurationStore`, with GPCS envelope generations). Do not confuse a GPC payload version with a GPCS snapshot-envelope version.

The GPC2 grammar is a compact typed, length-delimited representation. The conceptual grammar is:

| Tag | Meaning | Payload |
|---|---|---|
| `n` | null | none |
| `b0` / `b1` | boolean | literal false / true marker |
| `i` | signed integer | canonical decimal digits followed by `;` |
| `d` | finite double | canonical round-trip decimal followed by `;` |
| `s` | string | byte length, `: ` separator, then exactly that many bytes |
| `a` | array | element count, `: `, then that many recursively encoded values |
| `o` | object | member count, `: `, then each length-delimited string key and recursively encoded value |

The actual grammar has no whitespace separators between adjacent values except the explicit document marker and delimiters above. The root is encoded as an object. Lengths and counts must be parsed with checked arithmetic and full-token consumption.

The format specification must be maintained alongside the implementation. A reader must reject unknown tags, malformed delimiters, truncated payloads, integer overflow, invalid lengths, duplicate object keys, invalid nesting, and trailing bytes. It must never guess a format based on partial or ambiguous input.

### 6.1 Format evolution

- Never reinterpret an existing tag with a new meaning.
- Never change a field's meaning while retaining the same payload version.
- Add new value types only through a documented, explicitly versioned format extension.
- Readers should support the current version and only those historical versions for which fixtures, migration rules, and tests are retained.
- Writers should emit one current canonical version; they should not continue writing old versions merely because they can read them.
- A future reader must distinguish unsupported newer data from corrupt data.
- Migration must be lossless or fail explicitly. Unknown values must not be dropped to make an import succeed.
- Version upgrades must be deterministic, idempotent, and covered by golden fixtures.

Legacy text formats are compatibility inputs handled by the deserializer/import boundary. They are not alternate output modes for the current serializer.

## 7. Resource limits and defensive behavior

The serializer and matching deserializer must apply compatible, documented limits. Limits are security and reliability boundaries, not arbitrary parser conveniences.

The current implementation establishes these baseline bounds:

- Maximum encoded document size: 16 MiB.
- Maximum entries in an individual array or object: 100,000.
- Maximum recursive nesting depth: 64.

The normative contract requires:

- Check total output size after every append or through a checked size budget before allocation.
- Check container counts before iterating or reserving.
- Check depth before descending into a child.
- Check string/key lengths against both the document budget and remaining input/output capacity.
- Avoid integer overflow in length arithmetic, reserve calculations, and position updates.
- Fail before unbounded allocation; never trust a declared length merely because it fits in `size_t`.
- Use the same documented limits on serialization and deserialization unless a compatibility exception is explicitly specified.
- Keep limits centralized and named; do not scatter unrelated magic numbers through encoder and parser paths.
- Ensure failure leaves no externally visible partial output. A partially built local buffer must be discarded on failure.

Limit changes are compatibility and security changes. Increasing a limit can expose memory/CPU exhaustion; decreasing it can make existing valid files unreadable. Changes require review, migration implications, and boundary tests.

## 8. Failure semantics

Serialization must return failure for, at minimum:

- Unsupported value alternatives.
- Non-finite floating-point values.
- Excessive nesting.
- Excessive container entry count.
- String/key/document size overflow or limit violation.
- Any internal conversion failure (including numeric conversion errors).
- Any condition where deterministic canonical bytes cannot be produced.

Error behavior must be stable enough for callers and tests to distinguish invalid input, unsupported format/value, size/depth limits, and internal/encoding failure. The implementation should use the closest existing `ConfigurationErrorCode` category; if the existing taxonomy cannot express a materially distinct failure, extend it deliberately and update callers/tests.

Error messages should be actionable but must not expose values that may be confidential. Avoid including raw strings, serialized payload excerpts, secret-bearing keys where path disclosure is prohibited, or full documents in diagnostics.

The method must not swallow errors, substitute defaults, truncate values, or return success with incomplete bytes.

## 9. Security and secret-handling contract

The serializer operates on the value representation supplied by the trusted persistence pipeline. It is not itself a secret boundary.

Required rules:

- Secret classification must come from schema/explicit secret metadata, not key-name heuristics.
- Secret plaintext must be protected by the configured `ConfigurationSecretProtector` before it enters the persistent payload.
- The store must retain the metadata required to identify protected values and to restore them without guessing from key names.
- The serializer must serialize only the representation it is explicitly given. It must not claim that a serialized payload is encrypted or authenticated.
- SHA-256 checksums detect accidental corruption but do not authenticate a producer. Tamper resistance requires the store's keyed authenticator/HMAC or an equivalent authenticated envelope.
- The serializer must never log values or payload contents.
- Temporary buffers containing plaintext secrets must be minimized and wiped by the component that owns them, using a reviewed secure-erasure strategy. A generic `std::string` serializer cannot promise that all compiler/runtime copies have been erased.
- Parser errors and diagnostics must not echo secret content.
- The serializer must not bypass authorization. Authorization is enforced by the service before a caller can obtain or persist protected values.

Do not add a homemade encryption algorithm, key derivation, or cryptographic primitive to this class.

## 10. Deserializer symmetry and untrusted input

The matching `ConfigurationDeserializer` is a security-sensitive parser because persisted bytes may be truncated, corrupted, downgraded, or attacker-controlled.

The following invariants must hold:

- For every serializable object within the supported domain and configured limits, deserializing the serialized bytes returns an equal object.
- For every accepted current-format document, serializing the parsed object produces the canonical byte representation for that version.
- A malformed document is rejected without out-of-bounds access, integer overflow, uncontrolled allocation, or partial publication.
- Duplicate object keys are rejected; a parser must never silently choose first-wins or last-wins semantics.
- The root must be an object.
- The parser must consume the entire input; trailing data is rejected.
- Unknown type tags and unsupported future versions are rejected distinctly from valid null/empty values.
- Length-prefixed strings are read by exact byte count, not by searching for a terminator.
- Every recursion and loop is bounded by explicit limits.
- Parsing must not publish a partially decoded object to the service or store.

The codec pair should satisfy the following property for supported values:

```cpp
auto encoded = ConfigurationSerializer{}.Serialize(input);
assert(encoded);

auto decoded = ConfigurationDeserializer{}.Deserialize(encoded.Value());
assert(decoded);
assert(decoded.Value() == input);
```

This is a contract example, not a substitute for boundary, malformed-input, fuzz, and compatibility tests.

## 11. Schema validation is a separate step

The serializer guarantees representation fidelity and format validity. It does not decide whether a value is allowed by the application's configuration contract.

Before persistence, the service must validate values against the registered `ConfigurationSchema`, including:

- Required and unknown keys.
- Type expectations and allowed values.
- Numeric and string bounds.
- Nested object/array constraints.
- Cross-field constraints.
- Scope, mutability, environment, platform, and feature rules.
- Production metadata requirements.
- Deprecation and replacement policy.
- Secret sensitivity metadata and allowed access paths.

A value can be serializable but schema-invalid. Conversely, a schema-valid value may still be rejected by the serializer if it exceeds codec limits or cannot be represented exactly. Callers must preserve this distinction in error reporting.

## 12. Persistence envelope integration

The GPC payload is not the complete durable snapshot contract. `FileConfigurationStore` owns the outer envelope, including snapshot metadata and the integrity/authentication framing.

The persistence integration must preserve and validate, as applicable:

- Snapshot revision and format/envelope version.
- Active profile and value-source metadata.
- Secret-key metadata and protected payload values.
- Integrity framing and keyed authentication state.
- Upgrade flags for supported historical formats.
- Path binding for authenticated content.
- Atomic write and replacement semantics.
- Backup publication and crash-recovery behavior.

The serializer must not embed a second, conflicting revision counter, file path, backup index, or store transaction identifier inside the typed payload unless a future format contract explicitly requires it.

A successful `Serialize` means only that a valid payload was produced. It does not mean the file was written, flushed, authenticated, atomically replaced, backed up, or made durable.

## 13. Concurrency and lifecycle

The serializer should be an immutable/stateless codec:

- Concurrent calls on independent inputs must be safe.
- No mutable process-global parser/encoder state is allowed.
- No retained references or views into the caller's object may survive the call.
- The returned string owns its bytes.
- No callbacks are invoked while encoding.
- No locks are required for ordinary stateless encoding.
- The serializer must not hold references to ConfigurationService, stores, profiles, or platform services.

If internal reusable buffers are ever introduced for performance, they must be thread-safe, bounded, isolated per operation, and proven not to retain secret plaintext between calls. Optimization must not change canonical output or error semantics.

## 14. Performance expectations

The codec should be linear in the number of emitted bytes plus the number of values visited. It should avoid repeated full-buffer copies and avoid excessive temporary allocations.

Expected engineering practices:

- Reserve only when the size estimate is checked and bounded.
- Append numeric text using locale-independent conversion.
- Use string views for parsing without copying until a value must become owned.
- Avoid recursive algorithms that can exceed the enforced depth.
- Keep object traversal deterministic.
- Measure before introducing caching or shared state.
- Benchmark representative small, medium, and near-limit documents, deeply nested objects, large arrays, and long strings.
- Report allocation count/peak memory and latency where performance claims are made.

Performance work must preserve safety limits, deterministic bytes, and round-trip correctness.

## 15. Testing contract

Tests must verify observable behavior of the real implementation, not merely the presence of declarations or source files.

### 15.1 Unit and round-trip tests

- Each supported value alternative.
- Empty root object, empty nested object, empty array and empty string.
- Mixed nested arrays and objects.
- Exact signed integer boundaries (`INT64_MIN`, `INT64_MAX`).
- Finite floating-point edge values, including signed zero and values requiring maximum precision.
- Strings and keys with delimiters, backslashes, newlines, Unicode, and embedded NUL bytes.
- Deterministic output for equivalent objects built in different insertion orders.
- Repeated serialization yields byte-identical output.
- Serializer does not mutate input.
- Round-trip equality for generated supported objects.

### 15.2 Boundary tests

- Exactly at and one byte over the document-size limit.
- Exactly at and one over entry-count limits.
- Maximum accepted depth and one level beyond.
- Empty and maximum-length strings.
- Numeric conversion edge cases and overflow.
- Checked length arithmetic and remaining-input boundaries.

### 15.3 Negative and malformed-input tests

- Empty input and missing/incorrect header.
- Unknown type tags.
- Invalid boolean marker.
- Empty, malformed, overflowing, or non-canonical numeric tokens.
- Missing delimiters and truncated length-prefixed data.
- Declared length larger than remaining input.
- Excessive count/depth.
- Duplicate object keys.
- Non-object root.
- Trailing bytes.
- NaN/infinity encodings.
- Unsupported future version.
- Legacy malformed escapes, duplicate keys, unsupported values, and unprotected secret fixtures.

### 15.4 Compatibility, integration and security tests

- Golden byte fixtures for each supported payload generation.
- Read old supported payloads and verify lossless conversion to the current canonical writer output.
- Verify that legacy import never silently drops unsupported values.
- Verify secret metadata and ciphertext round-trip through the store/protector pipeline.
- Verify plaintext secrets do not appear in persisted bytes, logs, or errors.
- Verify outer-envelope checksum and HMAC failures are rejected by the store, not misreported as serializer success.
- Verify serializer output integrates with file-store framing and recovery.
- Run fuzz/property-based parser tests with bounded time and memory.
- Run sanitizers where supported and concurrency tests for simultaneous independent calls.

### 15.5 Test evidence

A test is considered proven only when it is built and executed in the stated environment and its result is recorded. A test source file, CMake target, static inspection, or successful commit is not proof of runtime correctness. Windows/MSVC, Android, and other platform claims must be reported separately according to actual test evidence.

## 16. Build, packaging and public-header requirements

- The public header must compile standalone when included by a consumer with the module's public include directory.
- It must include only the public declarations required by its signature.
- It must not depend on private `src/` headers.
- The implementation must be part of the Configuration library target and installed/exported with the module's public headers and package metadata.
- The public declaration and implementation must not diverge.
- A package-consumer test must include the installed header and link against the installed Configuration target.
- Compiler warnings and supported C++ language requirements must match the module's declared build contract.

## 17. Observability and diagnostics

The serializer itself should remain quiet: no console output, logging, telemetry, or side effects. Callers may record a structured operation result, but diagnostics must be redacted and must not include serialized content.

When a failure is surfaced to users or operators, it should distinguish:

- Invalid or unsupported value.
- Payload size/count/depth limit.
- Numeric representation failure.
- Unsupported payload version.
- Malformed or truncated payload.
- Schema validation failure (owned by validator).
- Integrity/authentication failure (owned by store).
- Secret protection failure (owned by protector/store).

This separation prevents operators from treating tampering, corruption, policy denial, and ordinary invalid input as the same problem.

## 18. Explicit non-goals

The following do not belong in `ConfigurationSerializer`:

- Reading or writing files, directories, streams, or network sockets.
- Selecting storage paths or creating directories.
- Atomic replacement, fsync, backups, restore, or crash recovery.
- Encryption, decryption, key storage, HMAC key management, or access control.
- Deciding whether a caller is authorized to read or write a value.
- Schema registration, schema validation, defaults, profile resolution, or layer precedence.
- Applying runtime configuration changes or publishing events.
- Logging plaintext values or maintaining audit history.
- Synchronizing configuration across devices or tenants.
- Guessing undocumented formats or performing lossy import.

These concerns have dedicated owners in the Configuration architecture and must remain there.

## 19. Acceptance criteria

The serializer is ready for production integration only when all of the following are demonstrated:

1. The public API is stable, documented, standalone-compilable, and packaged.
2. All supported `ConfigurationValue` alternatives round-trip without loss.
3. Canonical bytes are deterministic across platforms and repeated runs.
4. Format versioning and legacy-reader behavior are documented and fixture-tested.
5. Size, count, depth, arithmetic and allocation limits are enforced symmetrically.
6. Malformed input is rejected safely and completely.
7. The serializer never mutates input or performs I/O or policy decisions.
8. Secret protection and authenticated persistence remain in their designated components.
9. File-store integration preserves snapshot metadata, integrity, authentication, and recovery contracts.
10. Unit, property/fuzz, boundary, compatibility, security and package-consumer tests execute successfully in declared environments.
11. No claim of runtime or platform support exceeds the recorded test evidence.

## 20. Current repository orientation

The public header currently declares `Serialize(const ConfigurationValue::Object&) const`. The matching parser is declared separately in `ConfigurationDeserializer.hpp`; the typed payload codec is implemented in `src/Serialization/ConfigurationSerializer.cpp`; and the outer durable snapshot is managed by `src/Persistence/FileConfigurationStore.cpp`.

Useful neighboring references:

- `ConfigurationValue.hpp` — supported in-memory value domain.
- `ConfigurationDeserializer.hpp` — inverse codec and legacy payload entry point.
- `ConfigurationSchema.hpp` — schema and nested-rule contract.
- `ConfigurationSecretValue.hpp` and `ConfigurationSecretProtector.hpp` — secret disclosure/protection boundaries.
- `ConfigurationSnapshot.hpp` and `ConfigurationStore.hpp` — snapshot and persistence contracts.
- `ConfigurationIntegrity.hpp` and `ConfigurationAuthenticator.hpp` — integrity/authentication primitives and provider contract.
- `Documentation/TECHNICAL_CONTRACTS.md` — implementation status and known architectural boundaries.
- `Documentation/LEGACY_COMPATIBILITY.md` — explicitly supported historical persistence representations.
- `Tests/TEST_MATRIX.md` — active versus archived test inventory.

The repository's technical-contract document is authoritative for implementation status. This README is authoritative for the intended serializer contract. If they differ, do not silently claim the implementation satisfies this specification: record the gap, preserve compatibility, and implement/test the missing behavior deliberately.
