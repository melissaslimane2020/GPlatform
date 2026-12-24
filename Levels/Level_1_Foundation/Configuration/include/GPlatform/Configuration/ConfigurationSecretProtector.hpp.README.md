# ConfigurationSecretProtector.hpp — Contract and Engineering Specification

> **Document type:** normative design specification for the public C++ secret-protection abstraction.  
> **Scope:** describes the contract this header and its implementations are required to provide. It is not a claim that every requirement below is already implemented.  
> **Module:** `Levels/Level_1_Foundation/Configuration`  
> **Public header:** `include/GPlatform/Configuration/ConfigurationSecretProtector.hpp`

## 1. Purpose and security boundary

`ConfigurationSecretProtector` is the platform-neutral cryptographic protection boundary used by Configuration when sensitive values cross a persistence boundary. It converts secret bytes into an authenticated, versioned protected envelope and restores them only when the envelope is valid and the correct platform identity/key material is available.

It is not:
- an authorization service (the Configuration service/policy decides who may read or write a secret);
- a secret manager or a general-purpose key-management API;
- a serializer, a configuration store, or an audit logger;
- a substitute for filesystem ACLs, Android application sandboxing, process isolation, or secure host bootstrap;
- a mechanism that makes plaintext safe after it has been returned to arbitrary application code.

The security boundary is the complete path: schema sensitivity classification → authorized service operation → protected in-memory/persistence representation → platform protector → authenticated envelope → protected store/backup. Every boundary must preserve the secret classification and fail closed.

## 2. Ownership and architectural placement

The public abstraction belongs exclusively to Level 1 Foundation Configuration. Its responsibilities are deliberately narrow:

1. Define a stable, platform-independent protection contract.
2. Hide native platform APIs from callers.
3. Identify the provider and envelope format needed to decode persisted values.
4. Return structured failures without disclosing plaintext, key material, or protected payloads.
5. Permit deterministic injection of test protectors without weakening production defaults.

Platform implementations belong behind this interface:
- Windows: DPAPI-backed implementation.
- Android: Android Keystore-backed implementation reached through the JNI bridge.
- Other platforms: unsupported until a reviewed native backend and its security tests exist.

Higher-level systems must use ConfigurationService and its authorization flow. They must not call native DPAPI/JNI routines, parse envelopes themselves, or persist sensitive strings directly.

## 3. Public API contract

The header should expose a small abstract interface with:
- a virtual destructor;
- a protection operation;
- an unprotection operation;
- a documented platform-factory entry point, if the module owns platform selection.

The existing public shape uses `ConfigurationResult<std::string>` and `std::string` inputs/outputs. While that ABI is retained, the contract must explicitly treat strings as byte containers, not assume UTF-8, and must never log or format their contents. A future API revision should consider byte spans and an owned secure buffer so callers can avoid avoidable plaintext copies; such a change must be versioned and migrated deliberately rather than silently changing the public ABI.

### 3.1 Protect

Given plaintext bytes, Protect must:
1. Validate the input length against documented platform and envelope limits without integer overflow.
2. Obtain/use only platform-managed key material; it must never generate or persist a software fallback key in ordinary configuration storage.
3. Use the platform's approved protection primitive.
4. Produce a self-describing envelope containing the format version, provider/algorithm identifier, key or key-version identifier where applicable, and all decoding metadata required by the chosen format.
5. Use authenticated encryption or an equivalent platform-authenticated protection primitive. Encryption without integrity/authenticity is insufficient.
6. Bind the ciphertext to the intended application/purpose and, where the storage contract supports it, the secret's logical context using authenticated associated data. Context binding must be stable across legitimate restore/migration operations and must prevent ciphertext substitution between unrelated purposes or tenants.
7. Return only the complete envelope after successful protection. Partial output must never be treated as success.
8. Clear temporary native buffers on every success and failure path to the extent the platform/runtime permits.

The operation must not silently downgrade algorithms, protection scope, key strength, or authentication guarantees. If the required platform facility is unavailable, locked, invalidated, or denied, return a security failure.

### 3.2 Unprotect

Given a stored envelope, Unprotect must:
1. Parse and validate the envelope before invoking a native API. Reject unknown versions, malformed lengths, invalid encodings, unsupported providers, and truncated metadata.
2. Apply strict upper bounds to envelope and decoded payload sizes to prevent resource-exhaustion attacks.
3. Select only the provider and key version explicitly named by the validated envelope and supported by the implementation. Never guess a provider or try unrelated keys indiscriminately.
4. Verify authenticity/integrity as part of the native unprotection operation before releasing plaintext.
5. Reject a wrong user/application identity, missing or invalidated key, altered authentication tag, wrong associated context, and provider mismatch.
6. Return plaintext only after the entire envelope has been authenticated and decoded successfully.
7. Clear partial plaintext and temporary buffers if any later step fails.
8. Preserve the original stored envelope when migration/re-protection fails. A failed migration must never destroy the only recoverable copy.

Legacy formats may be accepted only through explicit, documented, read-compatible migration paths. New writes must use the current format. Legacy decoding must not weaken the validation or authentication rules of the current format.

## 4. Envelope and format evolution

The persisted envelope is a durable data contract, not an incidental string prefix. Its specification must define:
- a stable magic/prefix and unambiguous version;
- provider and algorithm identifiers;
- key identifier/version (not the key itself);
- nonce/IV and authentication tag representation where the algorithm requires them;
- ciphertext length and encoding;
- any authenticated context/purpose identifier;
- canonical encoding and strict parsing rules;
- maximum supported sizes;
- migration and retirement policy.

The envelope must be binary-safe after decoding and must not contain plaintext, passwords, raw keys, key-store aliases that reveal sensitive deployment details, or diagnostic data derived from the secret. Metadata may identify a provider and key version but must not disclose key material.

Version changes are additive and explicit. A reader may support multiple approved historical versions; a writer emits only the current version. Key rotation must retain old keys for decryption until all required records are re-protected and verified. Retirement is allowed only after a migration inventory proves no retained record depends on the old key. Unknown versions fail closed.

## 5. Platform implementation requirements

### 5.1 Windows — DPAPI

The Windows implementation should use DPAPI with the documented user/machine scope selected deliberately by product policy. User-scoped protection is the default for per-user configuration; machine scope must not be enabled merely to make data portable between accounts.

Requirements:
- use `CryptProtectData` and `CryptUnprotectData` with UI interaction disabled for unattended application operations;
- define and consistently apply optional entropy/application-purpose binding where required by the envelope contract;
- reject empty/oversized or otherwise unsupported inputs according to the documented format limits;
- check every Win32 return value and validate returned buffers before copying;
- clear DPAPI-allocated plaintext/protected buffers with `SecureZeroMemory` before `LocalFree`;
- clear owned temporary copies on exceptions and all early-return paths;
- never fall back to Base64, XOR, reversible obfuscation, a hard-coded key, or plaintext;
- report a sanitized error code/message; do not include native buffer contents or secret values.

DPAPI's identity binding is part of the data lifecycle: moving a user-scoped configuration file to another Windows account is not expected to make its secrets readable. Backup/restore documentation must explain that constraint.

### 5.2 Android — Android Keystore

The Android implementation must use a non-exportable key held by Android Keystore and authenticated encryption (AES-GCM or a subsequently approved equivalent).

Requirements:
- create keys only through Android Keystore using approved purposes, block modes, padding, and key size;
- use a fresh cryptographically secure nonce/IV for every encryption operation; never reuse a GCM nonce with the same key;
- authenticate the envelope metadata/context as associated data where specified;
- keep key bytes non-exportable and never copy them into native code or configuration files;
- distinguish current write key from historical read keys during rotation;
- fail if the required alias/key is missing, invalidated, inaccessible, or incompatible; never create a replacement key while attempting to decrypt historical ciphertext;
- clear JNI byte arrays and temporary Java/native buffers in `finally`/RAII cleanup paths where possible;
- propagate JNI/Keystore failures as sanitized security errors and clear pending JNI exceptions correctly;
- do not return partially decrypted bytes.

The consuming Android host must package the bridge in the application source set and initialize it with the application context on a valid JNI thread before any store loads or saves secrets. Shutdown must release global references safely. Initialization order, application lifecycle, thread attachment, and bridge parity are integration contracts and require tests; merely compiling the C++ source does not prove the Keystore path works.

## 6. Factory and unsupported-platform behavior

The platform factory must select exactly one supported native implementation for the target platform. It must never silently return a weaker implementation. If the current factory signature cannot express construction failure, the returned object must fail every operation safely and the limitation should be addressed in a future API revision with an explicit result-bearing factory.

Unsupported platforms must produce an explicit unsupported/security error at configuration/build time or operation time, according to the module's published platform policy. A stub that returns plaintext, reversible encoding, a constant key, or unconditional success is prohibited.

The build system must link the required native libraries only for the relevant platform and must package Android bridge sources through the supported application integration path. Installed-package consumers must be able to include the public header without depending on private implementation headers.

## 7. Error model and information disclosure

Failures should map to stable `ConfigurationErrorCode` categories (normally Security, Corrupt, Unsupported, InvalidArgument, or Io as appropriate). Error messages must be actionable but sanitized.

Never include:
- plaintext or a fragment of it;
- ciphertext or authentication-tag contents;
- raw key bytes or key-store internals;
- a full secret-bearing serialized snapshot;
- a secret value in exception text, telemetry, audit events, or crash annotations.

Do not collapse all failures into success-like empty strings. Callers must be able to distinguish malformed data, unsupported format/provider, authorization failure at the service layer, and native cryptographic failure without receiving sensitive details. Authorization remains the ConfigurationService/policy responsibility and must occur before a secret is revealed to a caller.

## 8. Memory handling and lifetime

The protector should minimize plaintext lifetime and copies. All owned temporary buffers must be cleared on normal return, early return, and exception paths. Native allocations must be released with their matching allocator after clearing. JNI arrays must be cleared before releasing local references where feasible.

Memory clearing is best-effort within C++/Java/runtime constraints: documentation must not claim that it erases copies held by the compiler, allocator, garbage collector, operating system, crash dump, caller, or third-party library. The API must make ownership explicit and encourage secure-buffer/RAII patterns. Callers remain responsible for not logging, caching, capturing, or retaining revealed plaintext.

The protector does not decide whether a caller may reveal a secret. The service must authorize the operation first, audit it according to policy, and expose plaintext only at the narrowest necessary point.

## 9. Thread safety and lifecycle

Implementations must document whether they are stateless or internally synchronized. Concurrent Protect/Unprotect calls must not corrupt shared state, reuse nonces, race key initialization, or invalidate active operations during shutdown.

For Android, bridge initialization/shutdown and global JNI references require a defined synchronization and lifecycle policy. Shutdown must not race an active transform. If the implementation serializes operations, that serialization must be deliberate and measured; correctness takes precedence over throughput.

The factory-created protector should have a clear ownership lifetime (normally shared ownership by the file store/authenticator). It must not retain references to stack-owned JNI environments or short-lived application objects.

## 10. Integration with Configuration

The protector is an internal trust-boundary dependency of the Configuration persistence pipeline.

Required flow:
1. Schema declares sensitivity explicitly; sensitivity is never inferred from a key name.
2. ConfigurationService enforces the caller's Principal and secret operation permission.
3. Secret values remain distinguishable from ordinary values and are represented in snapshot metadata by explicit secret paths.
4. The persistence layer protects each declared secret before serialization and writes only the protected envelope.
5. Loading validates the serialized structure and envelope metadata, then unprotects secrets before the trusted service consumes the snapshot.
6. Any protection/unprotection failure aborts the relevant save/load; no plaintext fallback or partial snapshot publication is allowed.
7. Public snapshots, ordinary Get/Resolve, events, diagnostics, profiles, exports, and audit records remain redacted or metadata-only.
8. Backups use the same protection and integrity/authentication requirements as the primary store.
9. If file authentication (for example HMAC) is enabled, its key must itself be generated from a system CSPRNG and protected by this abstraction; the protector must not recursively depend on the file authenticator it enables.

The store and raw loaded snapshot are trusted internal components. Untrusted plugins and ordinary consumers must not receive a store handle or an unredacted loaded snapshot as a shortcut around ConfigurationService authorization.

## 11. Required verification strategy

Tests must prove behavior, not merely the existence of declarations or test files.

### Unit tests (injected deterministic protector)
- binary payload round-trip, including embedded zero bytes and non-UTF-8 bytes;
- empty-input policy and exact size boundaries;
- malformed prefix/version/provider/encoding/length;
- truncated and oversized envelopes;
- wrong provider and unsupported key version;
- authentication failure after bit flips in metadata, nonce, ciphertext, and tag;
- wrong purpose/context and ciphertext substitution between paths/tenants;
- native failure propagation and absence of partial output;
- temporary-buffer cleanup on success, failure, and exception paths where observable;
- concurrent calls and safe object lifetime.

### Windows integration tests
- real DPAPI round-trip under the current user identity;
- ciphertext does not contain plaintext;
- wrong-user/identity behavior where a reliable isolated test environment is available;
- malformed and tampered envelope rejection;
- UI-disabled operation and native error handling;
- legacy envelope read compatibility and current-format writes;
- secure cleanup of DPAPI buffers verified by code review/instrumentation where practical.

### Android instrumentation tests
- real Android Keystore AES-GCM round-trip on a device/emulator;
- fresh IV behavior and authentication-tag tampering rejection;
- missing alias, invalidated key, wrong historical alias, and key rotation;
- Java bridge input/output buffer cleanup;
- JNI initialization, thread attach/detach, repeated init/shutdown, and concurrent operation lifecycle;
- end-to-end C++ → JNI → Java Keystore → JNI → C++ round-trip (not Java-only bridge testing);
- packaged application bridge parity and installed consumer integration.

### Persistence/security integration tests
- no plaintext in primary files, backups, audit records, watcher events, diagnostics, exports, or crash-safe temporary files;
- protect failure prevents file creation/replacement;
- unprotect failure prevents snapshot publication;
- secret metadata and protected envelope survive save/load/recovery;
- backup/restore and atomic replacement preserve protected values;
- wrong provider/key version and corrupted envelope fail closed;
- no fallback to plaintext on unsupported platforms or missing Keystore/DPAPI facilities.

Concurrency, stress, failure-recovery, and security tests should be added where the platform lifecycle or persistence path requires them. A test is considered proven only after it is built and executed in the corresponding supported environment; source inspection alone is not a passing test result.

## 12. Build, packaging, and compatibility

- Keep the public header self-contained and include only public Configuration dependencies.
- Keep native headers and JNI implementation details out of the cross-platform public interface (the Android lifecycle header may be a separate platform-specific integration surface).
- Export/install the header with the Configuration package.
- Link Windows cryptographic/system libraries only on Windows.
- Compile Android JNI code only for Android and package the Java bridge in the host application as documented.
- Verify the installed package from an independent consumer target.
- Preserve explicit legacy-read compatibility only for formats that have a documented migration policy.
- Do not claim Linux/macOS support until native implementations, build integration, packaging, and platform tests exist.

## 13. Operational guidance for hosts

The host application is responsible for:
- selecting and initializing the correct platform integration before secret-bearing configuration is loaded;
- establishing trusted identity and authorization policy independently of the protector;
- deciding user-scoped versus machine-scoped Windows behavior;
- packaging the Android bridge and handling application lifecycle callbacks;
- defining backup portability expectations when keys are identity-bound;
- monitoring sanitized protection failures without recording secret material;
- planning key rotation and legacy-format retirement;
- preventing untrusted code from accessing raw stores or plaintext snapshots.

A missing platform service, unavailable key, failed initialization, or failed cryptographic operation must stop the secret-bearing operation. It must never trigger an insecure fallback.

## 14. Current source baseline and interpretation

The source currently defines a pure virtual `ConfigurationSecretProtector` with `Protect(const std::string&)` and `Unprotect(const std::string&)`, both returning `ConfigurationResult<std::string>`, plus `CreatePlatformSecretProtector()`. The module contains Windows DPAPI and Android Keystore/JNI implementation files, an Android bridge, and secret-storage tests.

The current source baseline must not be mistaken for full completion of this specification. In particular, the interface's string-based ownership model, envelope evolution/context-binding contract, factory failure reporting, end-to-end Android JNI verification, key-rotation lifecycle, and platform-specific negative-path coverage require explicit verification or further engineering. The module's technical-contract register also records broader Configuration security and integration work as partially implemented. This document therefore specifies the target contract and verification bar; it does not certify all requirements as implemented.

## 15. Acceptance criteria

This header and its implementations are ready for production use only when all of the following are true:

- [ ] The public contract is stable, documented, self-contained, and binary-safe.
- [ ] Every supported platform uses native, authenticated protection with no insecure fallback.
- [ ] Envelopes are versioned, bounded, authenticated, context-aware, and migratable.
- [ ] Key identity, rotation, and historical decryption behavior are explicit and tested.
- [ ] Plaintext and native/JNI temporary buffers are minimized and cleared on all owned paths.
- [ ] Errors are structured and sanitized.
- [ ] ConfigurationService authorization and redaction cannot be bypassed through public consumers.
- [ ] Primary storage, backups, recovery, exports, events, and diagnostics never expose plaintext.
- [ ] Windows and Android integration tests run successfully on their supported environments.
- [ ] The Android JNI end-to-end path and installed package consumer are verified.
- [ ] Concurrency, failure, tampering, and recovery tests demonstrate fail-closed behavior.
- [ ] Unsupported platforms fail explicitly and are not represented as supported.

**Non-claim:** the presence of this README, an interface declaration, a platform source file, or a test executable does not by itself prove that the corresponding runtime capability is complete or passing.
