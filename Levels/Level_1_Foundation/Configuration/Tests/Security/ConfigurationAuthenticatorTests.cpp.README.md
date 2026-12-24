# ConfigurationAuthenticatorTests — Normative Security Test Contract

**Owning system:** Level 1 — Foundation / Configuration  
**Test source:** `Tests/Security/ConfigurationAuthenticatorTests.cpp`  
**Public API under test:** `include/GPlatform/Configuration/ConfigurationAuthenticator.hpp`  
**Implementation under test:** `src/Security/ConfigurationAuthenticator.cpp`  
**Build registration:** `Tests/CMakeLists.txt` — `GPlatformConfigurationAuthenticatorTests`  
**Primary integration:** `FileConfigurationStore` and its private `AuthenticatedStoreCapability`  
**Related contracts:** `ConfigurationIntegrity`, `ConfigurationSecretProtector`, `PlatformPaths`, `ConfigurationBackupRepository`, `ConfigurationAuthorization`  
**Document status:** Normative target-state specification. This document defines the complete expected test contract; it is not proof that every listed test exists, runs, or passes.

> **Evidence rule:** A test source being present or registered is not a passing test. A README requirement is not implementation. Every claim of coverage must identify an active test, its execution result, and the platform/configuration on which it ran.

---

## 1. Mission and security boundary

`ConfigurationAuthenticatorTests` is the security-focused verification suite for the Configuration module's authenticated persistence envelope. It must demonstrate that the authenticator:

1. obtains a cryptographically unpredictable key from the operating system CSPRNG;
2. protects that key through the injected platform `ConfigurationSecretProtector` before persistence;
3. restores only a valid key of the required size;
4. authenticates an unambiguous, versioned representation of the exact metadata and payload;
5. rejects modified, truncated, malformed, wrongly-versioned, or incorrectly tagged data;
6. fails closed when initialization, key access, protection, verification, or storage authentication fails;
7. behaves safely under concurrent initialization, signing, verification, shutdown, and process restart;
8. integrates with the official file store without allowing a fake store or wrapper to claim trusted authenticated storage.

The suite verifies a cryptographic persistence boundary. It is **not** a test of end-user login, password verification, OAuth/OIDC, user identity proofing, role assignment, or authorization policy. Those belong to the host identity boundary and Configuration authorization tests.

A successful HMAC verification proves that the exact authenticated bytes match a tag made by a holder of the expected symmetric key. It does not identify the human or process that created the tag.

## 2. Component responsibilities and non-responsibilities

| Concern | Owner | What this suite must establish |
|---|---|---|
| Key creation, in-memory ownership, signing and verification | `ConfigurationAuthenticator` | Correct lifecycle, fail-closed behavior and byte-exact authentication |
| Cryptographic random bytes | Operating-system CSPRNG | No predictable fallback; generation failures propagate |
| Key confidentiality at rest | `ConfigurationSecretProtector` implementation | Only protected key material is persisted; platform integration is tested separately |
| SHA-256 and HMAC primitives | `ConfigurationIntegrity` | Known-answer vectors and correct tag comparison |
| File format, atomic persistence and backup recovery | `FileConfigurationStore` | Authenticated load/save integration and tamper rejection |
| Store provenance | `AuthenticatedStoreCapability` | A copied token or self-asserted capability cannot transfer trust |
| Principal identity and permission checks | Host identity / Configuration authorization | Explicitly outside this suite |
| Schema correctness | Configuration schema and validator | Explicitly outside the authenticator's cryptographic responsibility |
| Freshness and rollback prevention | Trusted monotonic state / host policy | A valid old HMAC is not proof of freshness |

The suite must not treat an unkeyed SHA-256 checksum as authentication. An attacker who can rewrite a payload and its ordinary digest can recompute that digest. Authentication requires the secret-keyed HMAC tag and the correct protected key.

## 3. Normative test principles

- Use a real test framework with independently reported test cases; do not make a single monolithic `main()` the only reporting unit.
- Keep assertions active in every build configuration. Prefer the framework's always-on assertions; if C `assert` remains, explicitly prevent `NDEBUG` from disabling it for the target.
- Every test owns a unique temporary directory. Never share a fixed global temp path between parallel test processes.
- Use RAII fixtures to create and remove files, directories, handles, subprocesses and test keys, including on assertion failure.
- Do not rely on test execution order. Each case must establish its own initial state.
- Inject deterministic failures at the protector and filesystem seams. Do not simulate production cryptography with a home-grown cipher and then call the result secure.
- A fake protector is permitted only as a deterministic test double for lifecycle and integration tests. It must be conspicuously test-only and must not be confused with DPAPI, Android Keystore, encryption, or production-grade cryptography.
- Keep all test secrets synthetic. Never use a real credential, developer key, user data, production profile, or repository secret.
- Do not print raw keys, plaintext protected values, complete sensitive payloads, or authentication tags in failure output.
- Test both positive and negative paths. A rejection test must verify the expected error category and that no state was partially committed.
- Test observable behavior through the public API wherever possible. Private headers may be included only for a narrowly justified internal trust-boundary test such as the authenticated-store token anti-laundering contract.
- Test doubles must not weaken the production API or create test-only bypasses in shipping code.

## 4. Required fixture and test-double design

### 4.1 Isolated filesystem fixture

The fixture must:
- create a cryptographically or process-uniquely named directory under the platform temporary root;
- prepare it with the production private-directory helper;
- verify the directory is private and is not an unexpected symlink/reparse point;
- create separate paths for the protected key, temporary key file, primary snapshot, backup snapshot, and fault-injection artifacts;
- close all streams and handles before cleanup;
- report cleanup failures without masking the original test failure;
- prove that one test cannot observe another test's files.

### 4.2 Instrumented secret protector

Provide a deterministic protector test double with:
- configurable Protect and Unprotect success/failure;
- call counters and captured non-secret metadata (never retain plaintext key material longer than needed);
- malformed-ciphertext, wrong-key-length and empty-result modes;
- controlled blocking gates for concurrency tests;
- a clear test-only name and documentation that its reversible transformation is not cryptographic protection.

The fake must permit the suite to prove that the authenticator calls the protector in the right direction and propagates errors. It must not be used as evidence that platform key protection is secure.

### 4.3 Fault-injectable filesystem boundary

Where production code permits injection, exercise:
- create/open failure;
- short write and write failure;
- flush/fsync failure;
- close failure where observable;
- atomic publish/rename failure;
- destination already exists;
- temporary-file collision;
- access denied;
- malformed, truncated, empty and oversized key files;
- symlink/reparse-point substitution;
- cleanup failure.

If a failure cannot currently be injected without changing production architecture, record it as a coverage gap and propose the smallest test seam. Do not claim that the path is covered by a test that merely observes a generic error.

### 4.4 Store capability doubles

Use distinct doubles for:
- a store that claims authenticated integrity through booleans but has no valid official token;
- a capability provider returning a null token;
- a wrapper that copies a token from the official store;
- a store with an expired owner token;
- a normal unauthenticated store;
- the genuine factory-created authenticated file store.

The expected outcome for every forged, missing, expired, mismatched or transferred capability is rejection.

## 5. Required test groups and acceptance criteria

### 5.1 Construction and initial state

Verify:
- a newly constructed authenticator is not initialized;
- an empty key path is rejected;
- a path without an explicit parent/private directory is rejected;
- a null protector is rejected;
- construction itself performs no unexpected key-file write;
- repeated `IsInitialized()` calls are stable and thread-safe;
- initialization is idempotent after a successful initialization;
- a failed initialization does not leave the object reporting initialized.

### 5.2 Cryptographic known-answer tests

The test suite must validate the HMAC-SHA-256 implementation against independently published, fixed known-answer vectors, including:
- the standard short-key known-answer vector;
- a key longer than the SHA-256 HMAC block size;
- empty message and empty key cases where the primitive contract permits them;
- binary data containing zero bytes and non-UTF-8 byte values;
- messages spanning block boundaries;
- multiple key and message lengths.

Expected outputs must be literal independently verified constants, not values generated by the same implementation during the test.

Test `ConstantTimeHexEqual` for:
- equal valid tags;
- one-byte differences at the beginning, middle and end;
- different lengths;
- upper/lowercase policy as explicitly defined by the format;
- empty and malformed strings.

Functional tests cannot prove constant-time execution. Timing-based microbenchmarks must not be presented as proof of constant-time behavior; source-level review and an appropriate cryptographic implementation policy are also required.

### 5.3 Key generation and persistence

Verify:
- first initialization generates exactly the required key size (currently 32 bytes for HMAC-SHA-256);
- randomness comes from the platform CSPRNG and has no time-, PID-, counter- or fixed-value fallback;
- the raw key is never written to the key file;
- only the protector's output is persisted;
- Protect failure prevents publication of a key file;
- empty or malformed protected output is rejected;
- a subsequent authenticator instance can unprotect the persisted key and verify a tag from the earlier instance;
- a corrupted or truncated protected-key file fails closed;
- an Unprotect error is propagated without replacing the file with a new key;
- an unwrapped key of any unsupported length is rejected;
- key bytes are wiped on failure paths and destruction to the extent guaranteed by the implementation and language/runtime;
- error messages do not contain key bytes or plaintext.

The suite must distinguish a fresh installation from a damaged existing key. Silently generating a new key when an existing key cannot be read or unprotected can make previously authenticated configuration unreadable and can conceal tampering; the required behavior is an explicit failure unless a separately designed recovery policy authorizes rotation.

### 5.4 Key-file filesystem security

Verify platform-specific requirements rather than assuming POSIX and Windows semantics are identical.

**Windows:**
- reject directory and reparse-point substitution for the key file;
- open and flush the intended file handle safely;
- verify the effective ACL/private-directory contract;
- ensure a path race cannot redirect writes to an attacker-controlled target;
- validate the behavior of atomic publication when the destination already exists;
- prove the selected flags and handle checks apply to the actual handle used for persistence.

**Android / POSIX-backed native path:**
- reject symlinks using no-follow semantics;
- verify regular-file type and expected owner;
- verify private permissions (at minimum the contractually required owner-only mode);
- use descriptor-relative operations where the platform path contract requires them;
- handle EINTR, short reads/writes, fsync and close errors correctly;
- ensure the directory entry publication is durable to the level promised by the platform contract.

A test on one operating system does not establish the behavior of the other platform. Platform-specific tests must run on the corresponding supported runner/device.

### 5.5 Crash consistency and atomic key publication

Inject termination/failure at every publication boundary:
1. before temporary-file creation;
2. after creation but before any write;
3. after a partial write;
4. after complete write but before flush;
5. after flush but before close;
6. after close but before rename/publication;
7. during publication;
8. after publication but before in-memory initialization is committed.

After each interruption, restart a fresh authenticator and establish one of two safe outcomes:
- the previous valid key remains available; or
- no valid key was published and initialization can safely retry without accepting a partial key.

Never accept a truncated key, silently substitute an unrelated key, or mark the object initialized before the durable key state is valid. Validate cleanup of abandoned temporary files and ensure stale temp files cannot overwrite a valid key.

### 5.6 Concurrent initialization and multi-process behavior

Run controlled tests with multiple threads and, where supported, multiple processes targeting the same key identity.

Acceptance criteria:
- exactly one durable key identity wins;
- all successful initializers load the same committed key;
- no initializer overwrites a valid key created by another participant;
- no process reads a partially written key;
- temporary names do not collide or cause destructive truncation;
- lock acquisition and timeout behavior are bounded and observable;
- a crashed lock owner does not permanently prevent recovery;
- sign/verify operations racing with initialization return deterministic documented results;
- destruction and concurrent calls obey a documented lifetime rule (the suite must not invoke methods on an object whose lifetime has ended).

A mutex protects only threads sharing one authenticator object. It does not serialize independent objects or processes. If the implementation promises cross-process safety, a real cross-process test is mandatory.

### 5.7 Canonical message and context binding

The authenticated message must be a versioned, byte-exact, unambiguous encoding. Verify that the MAC binds:
- the domain-separation prefix;
- envelope/format version;
- metadata length and exact metadata bytes;
- payload length and exact payload bytes;
- any store identity, tenant, organization, scope, file identity or path context that the persistence contract explicitly requires.

Mutation matrix:
- change only format version;
- change one metadata byte;
- change metadata length;
- change one payload byte;
- change payload length;
- swap metadata and payload;
- append or remove trailing bytes;
- include delimiter characters and embedded NUL bytes;
- use empty metadata or payload;
- use non-ASCII bytes;
- attempt ambiguous concatenations such as `("ab","c")` versus `("a","bc")`.

Every distinct logical envelope must have a distinct canonical byte representation under the defined encoding. The suite must not assume that a separator-only concatenation is unambiguous.

### 5.8 Signing and verification API

Verify:
- Sign before initialization fails with the documented security error;
- Verify before initialization fails closed;
- valid input produces a well-formed tag of the exact required encoding and length;
- a valid tag verifies after a new authenticator instance restores the same key;
- altered version, metadata, payload or tag is rejected;
- empty, truncated, oversized, non-hex and malformed tags are rejected;
- a tag produced by a different key is rejected;
- repeated signing of the same input is deterministic for HMAC;
- signing does not mutate caller-owned metadata or payload;
- failures do not expose key material;
- concurrent Sign/Verify calls are race-free under the documented API contract.

### 5.9 FileConfigurationStore integration

Use the official `CreateFileConfigurationStore` factory and exercise actual serialized files, not an in-memory imitation.

Verify:
- the factory configures the authenticator and returns a store that passes the official trust check only when all required conditions are met;
- saving a snapshot writes a valid authenticated envelope;
- loading the same snapshot succeeds and preserves all supported fields;
- changing the payload and recomputing only the unkeyed SHA-256 digest does not bypass HMAC verification;
- changing metadata, version, path binding or authenticated context invalidates the tag;
- missing authenticator, unavailable key, wrong key or invalid tag fails closed;
- malformed authentication trailers are rejected;
- authenticated files are not silently accepted by an unauthenticated store;
- unauthenticated legacy files follow only the explicitly documented migration/compatibility policy;
- a save failure does not publish a partially authenticated snapshot;
- a load failure does not return a partially populated snapshot.

### 5.10 Backup and recovery integration

Verify:
- a valid authenticated primary snapshot loads;
- a corrupt or missing primary can recover only from a separately valid authenticated backup when the store's recovery contract permits it;
- a backup with a modified payload and recomputed unkeyed digest is rejected;
- a backup authenticated by a different key is rejected;
- both primary and backup invalid results in a clear failure;
- recovery never silently downgrades to unauthenticated loading;
- the recovered revision and values are exactly those of the selected backup;
- backup creation, replacement and cleanup failures are surfaced;
- a valid older snapshot is recognized as authentic but is not automatically treated as fresh.

HMAC alone does not prevent rollback to an older valid file. Anti-rollback must be tested only if a trusted monotonic revision source is actually implemented and connected.

### 5.11 Authenticated-store capability anti-forgery

Verify that:
- a store cannot become trusted by returning `true` from self-asserted capability booleans;
- a null token is rejected;
- a token copied from the official store cannot be laundered through a wrapper;
- a token belonging to one store cannot authenticate a different store instance;
- expired owner state is rejected;
- a destroyed owner does not leave a reusable trust token;
- an ordinary memory store and an unauthenticated file store are rejected;
- only the official factory-created store with a live valid authenticator can pass;
- trust checking is null-safe, non-throwing, and performs no hidden I/O or initialization.

These tests prove store provenance within the process. They do not prove principal identity or authorization.

### 5.12 Error handling and diagnostics

For every injected failure, verify:
- a structured non-success result is returned;
- the correct error category is preserved (invalid argument, security, corruption, I/O or other documented category);
- no success-shaped default object is returned;
- no partially initialized state is committed;
- cleanup is attempted and cleanup failures remain observable;
- diagnostics are actionable but do not reveal key material, plaintext secrets, raw payloads or sensitive tags;
- subsequent calls behave according to the documented retry/recovery state machine.

## 6. Threat-oriented test matrix

| Threat / failure | Required stimulus | Required outcome |
|---|---|---|
| Key disclosure at rest | Inspect persisted key bytes | No raw key is present |
| Predictable key | CSPRNG failure injection | Initialization fails; no fallback |
| Key substitution | Replace protected key with another valid protected key | Old tag fails |
| Key truncation | Truncate protected file | Initialization fails closed |
| Key file symlink/reparse attack | Substitute path component or target | Unsafe target rejected |
| Concurrent first start | Many threads/processes initialize same path | One durable key identity |
| Crash during write | Terminate at each write/flush/publish boundary | No partial key accepted |
| Metadata tampering | Modify authenticated metadata | Verify fails |
| Payload tampering | Modify payload and recompute SHA-256 | HMAC verification fails |
| Version confusion | Change envelope version | Verify fails |
| Tag malformation | Empty, short, invalid alphabet, extra bytes | Verify fails |
| Capability forgery | Self-attesting fake store | Trust check returns false |
| Token laundering | Wrapper reuses official token | Trust check returns false |
| Backup substitution | Use a backup with wrong key or invalid tag | Recovery rejects it |
| Diagnostic leakage | Trigger failures with synthetic secrets | No secret bytes in diagnostics |

## 7. Test organization and naming

The source may remain at the current owner path, but the internal test suite should be divided into independently named cases or fixtures with clear intent, for example:

- `AuthenticatorConstructionRejectsInvalidDependencies`
- `AuthenticatorGeneratesAndPersistsProtectedKey`
- `AuthenticatorRestoresExistingProtectedKey`
- `AuthenticatorFailsClosedForCorruptKeyMaterial`
- `AuthenticatorUsesHmacSha256KnownAnswerVectors`
- `AuthenticatorBindsVersionMetadataAndPayload`
- `AuthenticatorRejectsMalformedAndTamperedTags`
- `AuthenticatorPublishesKeyAtomically`
- `AuthenticatorConcurrentInitializationConvergesOnOneKey`
- `AuthenticatorCrossProcessInitializationIsSafe`
- `FileStoreAuthenticatesPersistedSnapshots`
- `FileStoreRejectsRecomputedChecksumWithStaleHmac`
- `FileStoreRejectsUnauthenticatedAndForgedCapabilities`
- `FileStoreRecoversOnlyFromAuthenticatedBackup`
- `AuthenticatorDoesNotLeakSecretsThroughErrors`

These are recommended test-case names, not a claim that these cases currently exist.

## 8. CMake and test ownership

The active test belongs to Configuration because it verifies the Configuration authenticator and its owned persistence integration. It must:
- be registered exactly once by `Levels/Level_1_Foundation/Configuration/Tests/CMakeLists.txt`;
- link `GPlatform::Configuration`;
- remain part of the Configuration security test suite;
- keep assertions enabled in Release as well as Debug;
- use platform-conditional test setup only where the underlying contract differs;
- not compile production implementation files a second time into the test executable;
- not depend on archived legacy tests or obsolete root-level test targets.

The current CMake registration is named `GPlatformConfigurationAuthenticatorTests`. Any change to test source names, suite split, or directory placement must update CMake and the Configuration test matrix in the same change.

## 9. Execution strategy

Run the narrow test first, then the owning suite, then platform-specific integration:

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_CONFIGURATION_BUILD_TESTS=ON
cmake --build build --config Debug --target GPlatformConfigurationAuthenticatorTests
ctest --test-dir build -C Debug -R "^GPlatformConfigurationAuthenticatorTests$" --output-on-failure
ctest --test-dir build -C Debug -R "GPlatformConfiguration" --output-on-failure
```

Repeat in Release to ensure assertions and test checks remain active:

```powershell
cmake --build build --config Release --target GPlatformConfigurationAuthenticatorTests
ctest --test-dir build -C Release -R "^GPlatformConfigurationAuthenticatorTests$" --output-on-failure
```

For Android, run the equivalent native test target on each supported ABI/device or emulator, and add Android instrumentation tests for the real Keystore bridge. A host fake protector does not validate JNI, AndroidKeyStore alias lifecycle, device lock state, backup/restore behavior, or platform failure modes.

Where supported, add:
- AddressSanitizer and UndefinedBehaviorSanitizer;
- ThreadSanitizer or an equivalent race detector for concurrent tests;
- process-kill/restart tests for crash consistency;
- filesystem fault injection;
- repeated stress runs with randomized scheduling.

Record the exact command, generator, compiler, platform, build configuration, ABI/device, exit code and test output. Never report a test as passed because it compiled or because it is registered.

## 10. Current source observations — gaps, not normative limits

The source currently visible at the time this specification was written is a compact single-process executable test using C `assert`. It covers a useful baseline:
- a fake self-attesting store is not trusted;
- one HMAC-SHA-256 known-answer value;
- private-directory preparation;
- key initialization and reload through a test protector;
- successful sign/verify and metadata, payload and version mutation rejection;
- official file-store trust and token-laundering rejection;
- snapshot save/load and backup recovery;
- payload modification with recomputed unkeyed SHA-256 but stale HMAC;
- rejection by a file store without an authenticator.

The current test source does **not** by itself demonstrate the full target contract above. In particular, it does not contain dedicated concurrent-thread or cross-process initialization tests, exhaustive key-file fault injection, crash-window testing, platform-native DPAPI/Android Keystore instrumentation, a complete malformed-tag matrix, or timing-proof of constant-time comparison. The fake protector's reversible test transformation is a test fixture only and is not production cryptography.

The current authenticator implementation also uses a fixed `.tmp` key path and a thread mutex scoped to one object. Those facts make multi-object/process collision and crash-window behavior important review targets; this document does not assume those guarantees already exist. Platform-specific path and durability semantics must be verified independently.

## 11. Completion criteria

This test suite is considered complete only when all applicable criteria below have evidence:

- [ ] Each required test group in Section 5 has an active, named test.
- [ ] Known-answer vectors are independently sourced and include boundary/binary inputs.
- [ ] Key creation, protection, restoration, corruption and failure paths are tested.
- [ ] Filesystem permissions, symlink/reparse handling and atomic publication are verified per platform.
- [ ] Concurrent threads and independent processes converge safely on one key.
- [ ] Crash injection covers every key publication boundary.
- [ ] Canonical message encoding binds every required field without ambiguity.
- [ ] File store tampering, unauthenticated input and backup recovery are exercised end-to-end.
- [ ] Capability forgery, transfer, expiry and wrapper laundering are rejected.
- [ ] Secret leakage is checked in errors and diagnostics.
- [ ] Tests are registered once, assertions remain active, and the test matrix is current.
- [ ] Debug and Release results are recorded.
- [ ] Windows and Android evidence is reported separately; one platform's run is not generalized to the other.
- [ ] Any unsupported or untestable requirement is explicitly marked blocked or planned, never silently marked passed.

A single green unit test cannot establish production security. Completion requires the implementation, platform backends, file-store integration, and all relevant test evidence to agree with this contract.

## 12. Related source-of-truth documents

- `README.md` — Configuration system architecture and user-facing module contract.
- `Documentation/TECHNICAL_CONTRACTS.md` — module-level technical invariants.
- `Documentation/DECISIONS.md` — accepted design and compatibility decisions.
- `include/GPlatform/Configuration/ConfigurationAuthenticator.hpp` — public authenticator API.
- `src/Security/ConfigurationAuthenticator.cpp` — implementation.
- `include/GPlatform/Configuration/ConfigurationIntegrity.hpp` — SHA-256, HMAC and tag comparison primitives.
- `include/GPlatform/Configuration/ConfigurationSecretProtector.hpp` — platform key-protection abstraction.
- `src/Persistence/AuthenticatedStoreCapability.hpp` — internal store provenance capability.
- `src/Persistence/FileConfigurationStore.cpp` — authenticated snapshot persistence.
- `Tests/CMakeLists.txt` — active test registration.
- `Tests/TEST_MATRIX.md` — authoritative classification of active and archived tests.
- `Levels/TEST_OWNERSHIP.md` — repository-wide test ownership rules.

