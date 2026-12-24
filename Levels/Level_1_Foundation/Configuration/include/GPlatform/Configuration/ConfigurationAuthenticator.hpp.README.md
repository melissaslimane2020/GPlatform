# ConfigurationAuthenticator — Public Header Contract

**Header:** `include/GPlatform/Configuration/ConfigurationAuthenticator.hpp`  
**Owner:** Level 1 — Foundation / Configuration  
**Namespace:** `GPlatform::Configuration`  
**Primary implementation:** `src/Security/ConfigurationAuthenticator.cpp`  
**Primary consumer:** `FileConfigurationStore`  
**Contract status:** Normative target specification for the public header and its security behavior.

> This document specifies what the authenticator is required to be and guarantee. It is not a claim that every requirement below is already implemented or tested. The implementation, platform backends, build graph, and active tests must be evaluated independently against this contract.

## 1. Purpose and security boundary

`ConfigurationAuthenticator` is the Configuration module's **symmetric authenticity and tamper-detection service for persisted configuration envelopes**. It creates and verifies a keyed authentication tag over a precisely defined configuration representation. The intended property is that a party who can edit a configuration file but does not possess the protected authentication key cannot produce a valid replacement tag for modified content.

The authenticator is not:
- a user, device, application, or service identity provider;
- a password verifier, login mechanism, MFA/WebAuthn implementation, session manager, or authorization policy;
- an encryption service for configuration values;
- a substitute for `ConfigurationSecretProtector`, filesystem access controls, schema validation, or authorization;
- proof that a configuration value is safe, valid, authorized, fresh, or semantically trustworthy.

Authentication answers **“was this exact envelope produced by a holder of the expected key and has it remained unchanged?”** It does not answer **“may this principal read or change this setting?”** That decision remains with `ConfigurationService` and its authorization policy. Secret confidentiality remains with the secret-protection layer.

A valid HMAC does not prevent rollback to an older, correctly authenticated snapshot. If rollback resistance is required, the caller must bind the authenticated snapshot revision to separately protected monotonic state or trusted host policy. The authenticator must not imply freshness merely because a tag verifies.

## 2. Ownership and dependency direction

The Configuration module owns this contract and its implementation.

| Component | Responsibility | Must not become |
|---|---|---|
| `ConfigurationAuthenticator` | Key lifecycle, canonical message construction, HMAC signing and verification | A persistence store, identity provider, or authorization engine |
| `ConfigurationSecretProtector` | Platform-backed protection/unprotection of the random authentication key at rest | The HMAC algorithm or a general-purpose user-secret database |
| `ConfigurationIntegrity` | Unkeyed digest utilities for accidental corruption detection | An authenticity authority when only SHA-256 is used |
| `FileConfigurationStore` | Selects bytes and stable store binding to authenticate; verifies before trusting content; signs before publishing | A second key owner or alternate authentication implementation |
| `AuthenticatedStoreCapability` | Unforgeable, instance-bound evidence that a store was created by the trusted file-store factory | A public extension point for self-attestation |
| `ConfigurationService` | Enforces production policy, access control, validation, transactions, and secret disclosure rules | Directly exposing authenticator keys or bypassing the store boundary |
| `ConfigurationAuditStore` | Records security-relevant outcomes without secret values or key material | A source of authentication truth |

Dependencies point inward to Configuration contracts. The authenticator may depend on the secret-protector abstraction and cryptographic/platform primitives; it must not depend on Editor UI, Runtime, project content, EventBus delivery, or application-specific identity code.

The public header is installed with Configuration's public headers. Private capability/token types and file-store details remain under `src/` and must not be promoted into this public API.

## 3. Required public contract

The public surface should remain small and explicit. The existing shape is the baseline:

```cpp
class ConfigurationAuthenticator final {
public:
    ConfigurationAuthenticator(
        std::string protected_key_path,
        std::shared_ptr<ConfigurationSecretProtector> protector);
    ~ConfigurationAuthenticator();

    ConfigurationAuthenticator(const ConfigurationAuthenticator&) = delete;
    ConfigurationAuthenticator& operator=(const ConfigurationAuthenticator&) = delete;

    ConfigurationResult<void> Initialize();
    [[nodiscard]] bool IsInitialized() const noexcept;

    ConfigurationResult<std::string> Sign(
        std::uint32_t format_version,
        std::string_view metadata,
        std::string_view payload) const;

    ConfigurationResult<void> Verify(
        std::uint32_t format_version,
        std::string_view metadata,
        std::string_view payload,
        std::string_view tag) const;
};
```

### 3.1 Construction

- Construction records configuration only. It must not create files, generate keys, access platform secret stores, or perform fallible I/O.
- The protected-key path identifies a dedicated file inside an explicitly selected private directory. Empty paths, paths without a parent directory, invalid path encodings, and unsupported locations fail during initialization.
- A null protector is invalid. There is no plaintext-key fallback, hard-coded key, environment-variable fallback, or silent downgrade.
- The object is non-copyable because duplicating key ownership and lifecycle semantics is ambiguous. Moving should remain disabled unless a reviewed implementation preserves synchronization and secret-erasure guarantees.

### 3.2 Initialize

`Initialize()` is an explicit, idempotent state transition:

1. Validate constructor configuration and the platform protector.
2. Establish and verify the private parent directory using the platform path policy.
3. Acquire process-local and cross-process coordination for the key path.
4. If a valid protected key exists, read it with bounded I/O, validate its envelope/provider/version, unprotect it, and validate the exact required key length.
5. If no key exists, generate a fresh key using the operating system cryptographic random-number generator, protect it immediately, and publish the protected envelope atomically.
6. Flush file contents and the containing directory where the platform supports durable directory synchronization.
7. Transfer the plaintext key into protected in-memory ownership only after the persistent key has been successfully committed.
8. Release coordination and report success.

Repeated successful calls must not rotate or replace the key. Concurrent initialization by multiple threads or processes must converge on one committed key; it must never publish competing keys or overwrite a key another process has just created.

A missing key is not equivalent to an unreadable or corrupt key. Distinguish “not found” from permission errors, I/O errors, invalid envelopes, failed unprotection, wrong key length, and unsafe filesystem objects. Never silently regenerate over an existing corrupt or inaccessible key, because doing so could make previously authenticated configuration files permanently unverifiable.

### 3.3 IsInitialized

- Reports whether the object currently owns a validated usable key.
- Is safe to call concurrently with other public operations.
- Does not expose key presence, bytes, path contents, provider internals, or detailed secret-store diagnostics.
- Returns false after any explicit terminal shutdown/reset operation if such an operation is introduced later.

### 3.4 Sign

- Requires successful initialization and a valid key.
- Signs exactly the caller-supplied format version, metadata, and payload under the canonical envelope definition in §4.
- Returns a canonical, unambiguous tag encoding. If hexadecimal is used, it has a fixed length and a single canonical case/character set.
- Rejects unsupported format versions, invalid or oversized input, and impossible length calculations before allocating unbounded intermediate buffers.
- Does not mutate input views, persist payloads, log payload data, or return key material.
- Reports failures through `ConfigurationResult`; an empty-string success sentinel is forbidden.

### 3.5 Verify

- Requires successful initialization and the same canonical format version, metadata, and payload used for signing.
- Rejects malformed, non-canonical, wrong-length, unknown-version, or incorrect tags.
- Performs a constant-time comparison for equal-length valid tag encodings. Length and syntax checks may happen first; comparison must not stop at the first differing byte.
- Returns a generic authentication failure to untrusted callers. Detailed internal diagnostics may use a protected diagnostic path, but must never include the key, tag-derived secrets, or configuration values.
- Does not modify supplied content or accept an unkeyed digest as fallback.
- A failed verification is a security failure, not a recoverable parse warning. The store must not continue to parse or publish the unauthenticated payload as trusted state.

## 4. Cryptographic and canonical-envelope requirements

### 4.1 Algorithm

The target algorithm is **HMAC-SHA-256 with a uniformly random 256-bit key**, unless a future versioned format explicitly migrates to another reviewed MAC construction.

- Use a vetted, maintained cryptographic implementation or platform cryptographic provider for production security operations. A hand-written digest/MAC implementation must not be treated as production-grade solely because a known-answer test passes.
- Follow HMAC exactly and use the full 256-bit output unless a separately reviewed protocol version specifies truncation.
- SHA-256 without a secret key is only a corruption checksum. It cannot authenticate a file against an attacker who can rewrite both payload and checksum.
- Generate the key from the operating system CSPRNG. General-purpose PRNGs, timestamps, process IDs, UUIDs, or application configuration values are not key sources.

### 4.2 Canonical message

The authenticated message must be deterministic and unambiguous. Use a versioned domain-separation prefix and length-delimited fields; concatenating fields with an ordinary delimiter alone is insufficient.

At minimum, bind:
- a fixed product/module domain, such as `GPlatform.Configuration.AuthenticatedEnvelope`;
- the authentication-envelope protocol version;
- the serialized configuration format version;
- the stable store identity/binding supplied by the trusted store;
- the complete metadata bytes;
- the complete serialized payload bytes.

Specify byte order, integer widths, string encoding, length encoding, and treatment of empty fields. Check lengths for overflow and configured maximum sizes before allocation or MAC computation. Locale-sensitive formatting, platform-native structure layout, pointer values, and nondeterministic map iteration must not enter the canonical message.

The store identity binding must be stable across process restarts and distinguish stores not intended to share authenticated state. It must not rely on a path spelling that changes across equivalent canonical paths without a documented normalization rule. The binding is context, not a secret.

Changing any authenticated field—including format version, store binding, metadata, or one payload byte—must cause verification to fail.

### 4.3 Tag representation and parsing

The wire format carries an explicit authentication marker/version and one canonical tag representation. Parsing rejects duplicate markers, trailing garbage, ambiguous encodings, unsupported algorithms, invalid lengths, and truncated tags. The parser must not choose “the last valid tag” when multiple authentication trailers are present.

The authentication trailer is excluded from the bytes being authenticated, while the marker/version and algorithm identity are bound inside the canonical message or by an equally strong versioned envelope rule. Parsing and serialization must agree exactly on the authenticated byte range.

## 5. Key protection, storage, and lifecycle

### 5.1 Separation of duties

The authenticator owns the random HMAC key only while needed in memory. The configured `ConfigurationSecretProtector` protects that key at rest using the platform's native security facility.

- Windows: use the approved DPAPI-backed implementation and documented user/machine scope. Scope changes are format/lifecycle changes and require migration tests.
- Android: use the Android Keystore-backed implementation and its versioned authenticated-encryption envelope. JNI/Java bridge failures propagate as failures; there is no insecure native fallback.
- Other platforms: initialization fails until a reviewed native backend exists. A POSIX random source or file-permission helper does not constitute a complete secret-protection backend.

The protected key file is not an authorization database. Its access-control policy is limited to the intended application/user security boundary.

### 5.2 File safety and atomic creation

Key-file operations defend against path substitution and unsafe filesystem objects:

- reject directories, symlinks/reparse points, device files, and unexpected ownership/permissions;
- avoid following links when opening the final file;
- use restrictive permissions/ACLs from creation time, not only after writing;
- use a unique, unpredictable temporary file created exclusively in the same protected directory;
- flush protected bytes, atomically publish without replacing a concurrently created valid key, and flush the directory entry where supported;
- clean up temporary files on every failure path and report cleanup failures without masking the primary error;
- never use a shared predictable `.tmp` path without exclusive coordination;
- never truncate or replace an existing valid key during initialization.

A crash at any creation stage leaves either the previous valid key or no committed key, never a partially written key mistaken for valid state. Recovery distinguishes orphaned temporary files from the authoritative key.

### 5.3 Concurrency and lifecycle

The object is safe for concurrent `IsInitialized`, `Sign`, and `Verify` calls. Initialization serializes with itself and coordinates with other processes using the same key path. The key is never observed half-initialized.

Callers must not destroy the authenticator while another thread invokes a member. If asynchronous work is ever added, it must own a safe lifetime token rather than retaining a raw pointer.

Hold the in-memory key in a representation that minimizes copies. Erase it with a platform/compiler-supported secure-zero primitive that is not optimized away. Temporary plaintext key buffers, unwrapped protector results, sensitive intermediate MAC buffers, and failed initialization candidates are erased on every exit path, including exceptions. Ordinary `std::string::clear()` or a volatile loop cannot guarantee erasure of allocator, register, swap, crash-dump, or operating-system copies.

### 5.4 Rotation and recovery

Key rotation is an explicit versioned operation, not an incidental effect of `Initialize()`.

A production rotation design defines:
- key identifiers and the active signing key;
- a bounded set of retired verification keys;
- how existing snapshots are re-signed or migrated;
- how backups and recovery candidates remain verifiable during transition;
- behavior when a key is lost, revoked, corrupted, or unavailable;
- retirement of old key material;
- interaction between platform-protector key rotation and HMAC-key rotation.

Until a rotation protocol exists, fail closed when the protected key cannot be recovered. Do not generate a replacement and silently treat old authenticated data as unsigned or valid.

## 6. Integration with Configuration persistence

`FileConfigurationStore` is the only intended consumer of the authenticator in the persistence path.

Required load sequence:

1. Read the bounded candidate file through the store's safe-file path.
2. Identify envelope version and authentication marker without interpreting configuration values.
3. If the envelope requires authentication, require a configured, initialized authenticator.
4. Verify the exact serialized bytes and store binding.
5. Only after successful verification, validate the unkeyed corruption checksum and parse the snapshot structure.
6. Validate snapshot format, metadata, secret markers, and schema constraints.
7. Unprotect secret values through `ConfigurationSecretProtector`.
8. Return the candidate to `ConfigurationService`, which performs its own validation and authorized publication rules.

Required save sequence:

1. Build a deterministic serialized snapshot and metadata representation.
2. Compute the ordinary corruption checksum where the format requires it.
3. Compute the keyed authentication tag over the agreed canonical byte range.
4. Write the complete candidate to a unique same-directory temporary file.
5. Flush, publish atomically, and preserve/flush backup and directory state according to the store's durability protocol.
6. Report success only after the configured durability boundary is reached.

The authenticator never signs plaintext secret values as a side channel separate from the serialized snapshot. The authenticated payload contains protected secret envelopes and all metadata needed to interpret the snapshot. Secret plaintext exists only in the trusted in-memory load/save path and is erased according to the secret-value contract.

An authenticated store must not self-attest by overriding boolean capability flags. Trust is established by an opaque token tied to the exact live store instance and issued only by the trusted file-store factory. Wrapping a trusted token in another store must not transfer trust to that wrapper.

If authentication is required by production policy and the authenticator is missing, unavailable, uninitialized, or fails verification, persistence fails closed. There is no automatic fallback to SHA-only integrity.

## 7. Error and diagnostic contract

All operational failures are returned through `ConfigurationResult`. Expected categories include:

| Condition | Required result behavior |
|---|---|
| Empty path, missing parent, null protector | Invalid argument / invalid path |
| Unsupported platform backend | Security or unsupported-operation failure |
| CSPRNG unavailable | Security failure; do not create a key |
| Key file absent | Create only under the coordinated first-use protocol |
| Permission denied / unsafe file / symlink / reparse point | Security or I/O failure; do not follow or replace |
| Empty, malformed, truncated, or unsupported protected envelope | Corrupt/security failure; do not regenerate silently |
| Unprotect failure or wrong key length | Security/corrupt failure; remain uninitialized |
| Temporary write, flush, rename, or directory flush failure | I/O failure; clean up safely |
| Sign/Verify before initialization | Security failure |
| Unsupported envelope/format version | Explicit unsupported/corrupt failure |
| Malformed or mismatching tag | Generic authentication failure |
| Input exceeds configured bounds | Validation/invalid-argument failure |

Diagnostics may contain operation names, stable error codes, correlation IDs, and safe path identifiers. They must not contain key bytes, unwrapped plaintext, protected envelope contents, full secret-bearing payloads, or authentication tags if their disclosure would aid attacks. Do not leak whether a candidate tag was “almost correct” or which byte differed.

## 8. Threading and performance

- Concurrent signing and verification are safe and do not mutate shared key state.
- Avoid holding a global mutex during filesystem I/O or platform-protector calls when a state machine plus initialization coordination can provide the same safety.
- The key is immutable after successful initialization except during explicit, synchronized rotation.
- No I/O, key generation, protector invocation, or blocking lock acquisition occurs on latency-sensitive runtime or audio callbacks. Initialize during controlled startup.
- MAC work is linear in authenticated input size. The store enforces maximum serialized sizes before invoking it.
- Optimization never weakens canonicalization, constant-time comparison, random generation, or durability.

## 9. Required verification strategy

Tests validate behavior, not merely symbol or source-file existence. Deterministic test protectors are allowed only in isolated tests; an XOR/obfuscation test protector is not a production security provider.

### 9.1 Unit and cryptographic tests

- HMAC-SHA-256 known-answer vectors, including empty and multi-block messages.
- Independent cross-check against a vetted cryptographic implementation.
- Correct signing and verification for every supported envelope version.
- Mutation of each authenticated field independently: format version, store binding, metadata, payload, and tag.
- Empty, malformed, truncated, overlong, non-canonical, wrong-case, wrong-length, and duplicate authentication trailers.
- Constant-time comparison helper behavior for equal-length inputs and strict rejection of unequal lengths.
- Input-size limits and integer-overflow boundaries.
- Sign/Verify before initialization and after every failed initialization path.

### 9.2 Key lifecycle and filesystem security tests

- First initialization creates exactly one protected key; repeated initialization preserves it.
- Restart/reopen loads the same key and verifies previously signed data.
- Missing protector, CSPRNG failure, Protect/Unprotect failure, wrong key length, malformed envelope, and unsupported provider.
- Existing corrupt key is not overwritten or silently regenerated.
- Unsafe directory, symlink/reparse point, wrong owner, permissive permissions/ACL, non-regular file, and path traversal rejection.
- Temporary-file creation, write, flush, atomic publish, directory flush, and cleanup failure injection.
- Concurrent threads and separate processes racing first initialization.
- Process crash at every key-publication checkpoint.
- Secure-erasure paths for generated, unwrapped, temporary, and replaced key buffers.

### 9.3 Store integration and recovery tests

- Valid authenticated primary and backup load.
- Payload tampering with checksum recomputed still fails HMAC verification.
- Metadata, store identity, format-version, and tag tampering fail.
- Missing authenticator for authenticated data fails closed.
- Authenticator configured for an unsigned legacy file marks a controlled authentication-upgrade requirement; migration policy is explicit and never implies the legacy file was authenticated.
- Authentication is checked before snapshot values are parsed or published.
- Token self-attestation and token laundering/wrapping are rejected.
- Backup restore preserves verification semantics and cannot bypass revision, authorization, or schema checks.
- Crash/failure injection around store writes leaves a recoverable, verifiable primary or backup.

### 9.4 Concurrency, platform, and package tests

- Concurrent Sign/Verify calls during stable initialized lifetime.
- Initialization races across threads and processes.
- Windows DPAPI round-trip and access-scope behavior on supported Windows configurations.
- Android Keystore round-trip, alias loss, key invalidation, ciphertext tampering, rotation compatibility, JNI initialization order, and native-to-Java-to-native integration on real devices/emulators.
- Clean installed-package consumer can include the public header and link the exported target without private include paths.
- Unsupported platforms fail at configure time until a complete backend and tests exist.

Every active test is registered in the module's CMake test graph and classified in `Tests/TEST_MATRIX.md`. Archived legacy tests are historical material and are not evidence of current authenticator coverage. Test source presence or CTest registration is not proof that a test was built or executed.

## 10. Build, packaging, and public-header rules

- The public header is self-contained: include every standard and project type it uses directly rather than relying on transitive includes. Declarations using fixed-width integers and `std::string_view` require their direct standard headers.
- Keep implementation-only filesystem, OS, BCrypt, DPAPI, JNI, and file-format details out of the public header.
- Keep the public API ABI-conscious and avoid exposing platform-specific types.
- `GPlatformConfiguration` owns the source file and exports the canonical include root. Consumers link `GPlatform::Configuration`; they must not copy the header into another level or a repository-root include tree.
- Windows cryptographic libraries and platform secret-protector dependencies are linked by the owning target. Android Java bridge packaging and JNI dependencies are explicit and reproducible.
- The installed package includes the public header and all transitive public dependencies, but does not install private capability tokens or internal implementation headers.
- API or wire-format changes update the module README, technical contracts, compatibility decisions, CMake/package checks, and tests in the same change.

## 11. Non-goals and prohibited designs

The following designs violate this contract:

- using SHA-256 alone as tamper authentication;
- using a hard-coded, user-provided, password-derived, timestamp-derived, or weakly random HMAC key;
- storing plaintext HMAC keys in source control, configuration files, logs, environment dumps, or ordinary application data;
- silently replacing an unreadable/corrupt key and invalidating old authenticated snapshots;
- accepting an unauthenticated fallback when authentication is required;
- signing a non-canonical serialization or omitting security-relevant metadata;
- comparing tags with early-exit byte-by-byte equality;
- allowing custom stores to claim authenticated capability through booleans or copied tokens;
- treating successful HMAC verification as authorization, schema validation, confidentiality, or rollback protection;
- logging keys, plaintext secrets, full payloads, or sensitive tags;
- claiming platform support based only on compiling a partial POSIX code path;
- treating a test double, static source check, or unexecuted test target as proof of production cryptographic behavior.

## 12. Acceptance criteria

The header and implementation are ready for production use only when all are true:

1. The public contract is self-contained, documented, and stable.
2. Initialization is idempotent, race-safe across processes, crash-safe, and fail-closed.
3. The key is generated by the OS CSPRNG and protected by a real platform secret store.
4. HMAC uses a vetted implementation, canonical versioned input, strict parsing, and constant-time tag comparison.
5. The file store verifies before trusting or parsing authenticated state and signs exactly the same canonical representation.
6. Store capability cannot be forged or transferred to a wrapper.
7. Key loss, corruption, rotation, backup, and legacy migration have explicit policies.
8. Security, failure-injection, concurrency, platform, and package-consumer tests are implemented and actually executed on their claimed platforms.
9. Diagnostics and audit records are value-free and do not expose key or secret material.
10. Documentation reports implementation and test evidence honestly; planned capabilities are not described as completed behavior.

## 13. Related source map

| Path | Relationship |
|---|---|
| `include/GPlatform/Configuration/ConfigurationAuthenticator.hpp` | Public authenticator contract |
| `src/Security/ConfigurationAuthenticator.cpp` | Key initialization, canonical message, signing and verification |
| `include/GPlatform/Configuration/ConfigurationIntegrity.hpp` | Digest and comparison primitives; SHA-only integrity is not authentication |
| `include/GPlatform/Configuration/ConfigurationSecretProtector.hpp` | Platform key-protection abstraction |
| `src/Security/SecretProtector.cpp` | Versioned platform-protector envelope |
| `src/Platform/Windows/DPAPISecretProtector.cpp` | Windows native key protection |
| `src/Platform/Android/AndroidSecretProtector.cpp` | Android native bridge integration |
| `src/Platform/Android/java/com/gplatform/configuration/ConfigurationSecretBridge.java` | Android Keystore bridge |
| `src/Persistence/FileConfigurationStore.cpp` | Authenticated snapshot load/save integration |
| `src/Persistence/AuthenticatedStoreCapability.hpp` | Private instance-bound trust capability |
| `Tests/Security/ConfigurationAuthenticatorTests.cpp` | Authenticator and authenticated-store tests |
| `Tests/Security/ConfigurationSecretStorageTests.cpp` | Secret protector and secret handling tests |
| `Tests/TEST_MATRIX.md` | Active versus archived test classification |
| `Documentation/TECHNICAL_CONTRACTS.md` | Module-wide persistence, security, and lifecycle contracts |
| `Documentation/DECISIONS.md` | Recorded architecture decisions and compatibility constraints |
| `../FoundationSecurity/` | Separate platform authorization/session/audit foundation; not the authenticator's identity provider |

---

**Maintenance rule:** Update this document whenever the public signature, authenticated-envelope format, key-protection provider, store trust boundary, supported platform matrix, or security acceptance tests change. A documentation update describes the intended contract and separately identifies implementation gaps; it never converts an unimplemented requirement into a claim of current capability.
