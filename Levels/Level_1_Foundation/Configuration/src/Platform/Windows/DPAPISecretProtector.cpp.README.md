# DPAPISecretProtector.cpp — Windows Data Protection Contract

> **Document type:** normative architecture and security specification.  
> **Module:** `Levels/Level_1_Foundation/Configuration`  
> **Implementation:** `src/Platform/Windows/DPAPISecretProtector.cpp`  
> **Public abstraction:** `include/GPlatform/Configuration/ConfigurationSecretProtector.hpp`  
> **Platform:** Windows desktop  
> **Status semantics:** this document defines the required production contract. It must not be read as evidence that every requirement is already implemented or that a test has run.

## 1. Mission and security boundary

`DPAPISecretProtector.cpp` is the Windows-native implementation behind Configuration's platform-neutral `ConfigurationSecretProtector` contract. Its sole responsibility is to transform an already-authorized secret byte sequence into a Windows DPAPI-protected binary payload and to restore that sequence only when Windows DPAPI accepts the payload under the applicable Windows security identity and protection parameters.

The component is a cryptographic boundary adapter, not a general secret-management subsystem. It does not:
- decide whether a principal may write, read, reveal, export, or erase a secret;
- classify configuration keys as sensitive;
- parse configuration files, serialize snapshots, manage profiles, or perform backup/restore;
- authenticate a user independently of Windows or bypass the Windows logon/security model;
- provide cross-account or cross-machine portability for user-scoped data;
- replace file and directory ACLs, configuration-file integrity/authentication, process isolation, endpoint security, or secure bootstrap;
- guarantee that plaintext returned to a caller remains secret after the caller receives it.

The complete trust path is:

1. A registered Configuration schema marks a value as sensitive.
2. ConfigurationService authorizes the requested operation against a trusted principal and policy.
3. The persistence pipeline invokes the platform-neutral protector.
4. This Windows adapter invokes DPAPI and returns a protected byte payload.
5. The platform-neutral envelope layer identifies the provider/version and encodes the binary payload for storage.
6. The file store persists only the protected representation and separately applies its integrity/authentication and filesystem-protection policies.
7. On load, the envelope is validated and the provider is selected explicitly before DPAPI is asked to unprotect the payload.
8. Plaintext is published only to the trusted service path after successful native unprotection; normal reads, snapshots, events, diagnostics, exports, and audit records remain redacted.

Every step must fail closed. A failure at this layer must never cause Configuration to persist or return plaintext as a fallback.

## 2. Ownership, placement, and dependency direction

The source belongs to Level 1 Foundation Configuration at the exact path above. It is compiled only for Windows and is private implementation detail.

The dependency direction is one-way:

- Public callers depend on `ConfigurationSecretProtector.hpp`.
- The generic secret-protection adapter in `src/Security/SecretProtector.cpp` owns envelope parsing, provider identification, compatibility policy, and conversion between the public `ConfigurationResult<std::string>` contract and the private platform functions.
- This translation unit owns the Windows DPAPI calls and Windows-native allocation cleanup.
- Configuration persistence and service layers depend on the public abstraction, never on `windows.h`, `wincrypt.h`, DPAPI structures, or private helper declarations.
- No higher-level module may call `CryptProtectData` or `CryptUnprotectData` directly.

The Windows translation unit must not become a second envelope parser, policy engine, serializer, authenticator, or key manager. It must not duplicate the provider-prefix/version rules owned by the generic layer.

### 2.1 Private platform contract

The private platform seam is deliberately small:

- `SecretProtectorId() noexcept` returns the stable provider identifier used by the generic envelope layer.
- `ProtectSecret(plaintextBytes, protectedBytes)` transforms bytes using the current Windows protection policy.
- `UnprotectSecret(protectedBytes, providerId, plaintextBytes)` accepts only provider identifiers explicitly supported by the Windows implementation and performs the inverse transformation.

These functions are implementation details, not public SDK symbols. Their signatures, namespace, linkage, and behavior must remain consistent with `src/Security/SecretProtector.cpp`. Any change to the seam must update both sides and the relevant build/test contracts in the same change.

The provider identifier is a durable persisted-data contract. It must remain stable for the same provider semantics. If the protection scope, entropy policy, or payload interpretation changes incompatibly, introduce a deliberate versioned migration strategy rather than silently reusing an identifier with different meaning.

## 3. DPAPI protection policy

### 3.1 Native primitives

Use the Windows Data Protection API:
- `CryptProtectData` for protection;
- `CryptUnprotectData` for unprotection;
- `DATA_BLOB` as the native byte-buffer descriptor;
- `CRYPTPROTECT_UI_FORBIDDEN` for unattended application operations;
- `SecureZeroMemory` to clear DPAPI-owned temporary buffers before releasing them;
- `LocalFree` to release buffers allocated by DPAPI.

The implementation must check every native return value. A nonzero return from a native API is not sufficient by itself: validate the returned pointer and byte count before reading or copying the buffer.

### 3.2 Scope: user protection by default

The default product policy is user-scoped DPAPI protection. The implementation must not set `CRYPTPROTECT_LOCAL_MACHINE` merely to make configuration files readable by another Windows account or service identity.

User scope intentionally binds decryption to the applicable Windows user profile/security context. Copying a configuration file to another account, another machine, a clean installation, or an environment without the required user-profile DPAPI material is not expected to make its secrets recoverable.

Machine scope is a separate security decision with materially different access semantics. It must not be enabled as a compatibility workaround. If a future deployment genuinely requires machine scope, it requires:
- an explicit product threat-model decision;
- a separate, unmistakable protection-policy identifier/version;
- a documented service-account and ACL model;
- tests proving which local principals can decrypt;
- a migration and rollback plan;
- updated backup, restore, and incident-response documentation.

The absence of machine scope is a deliberate security property, not an implementation defect.

### 3.3 UI behavior

Pass `CRYPTPROTECT_UI_FORBIDDEN` to both operations. The protector must not display credential prompts, consent dialogs, or other interactive UI during load/save. A native operation that would require UI must fail and be reported as a sanitized security failure.

### 3.4 Optional entropy and application-purpose binding

DPAPI optional entropy is additional caller-supplied context; it is not a substitute for DPAPI key management and must not be treated as a password or stored secret.

If the product adopts optional entropy:
- define it as a stable, documented application/purpose binding;
- use exactly the same bytes for the corresponding protect and unprotect operations;
- do not derive it from mutable configuration values, user-controlled strings, file paths that legitimately change, or secret plaintext;
- do not generate random entropy per call unless that entropy is stored in authenticated metadata and can be recovered safely;
- version the policy and preserve historical read compatibility;
- test wrong-entropy rejection and migration behavior.

A description string passed to DPAPI is descriptive metadata only. It is not an authenticated application identity, access-control rule, key, or substitute for optional entropy. Never rely on the description text as the security binding.

Until a versioned entropy contract is explicitly adopted by the generic envelope and persistence layers, the implementation must use the documented no-entropy behavior consistently. It must not introduce an undocumented entropy value in only one direction.

## 4. Input and output contract

### 4.1 Bytes, not text

The public API currently transports values in `std::string`. At this boundary, a string is a byte container:
- do not assume UTF-8, ASCII, null termination, or printable characters;
- preserve embedded zero bytes;
- preserve every byte exactly across a successful round trip;
- use the explicit `size()` and DPAPI's explicit byte count;
- never use `strlen`, text normalization, locale conversion, or character-level transformations.

The platform adapter must not log, format, inspect, or include input bytes in diagnostics.

### 4.2 Empty values

The generic Configuration secret contract currently rejects empty secret values. The platform helper must follow that policy consistently: empty input is rejected without calling DPAPI, and an empty native output is never reported as a successful protected or unprotected result.

If the product later decides that empty secrets are meaningful, that is a public contract and envelope-policy change. It must distinguish a valid empty plaintext from a missing value and must add explicit round-trip tests. Do not independently relax only the Windows backend.

### 4.3 Length validation

Before converting `std::size_t` to DPAPI's `DWORD`, validate that the length is representable without truncation. Apply the Configuration module's documented maximum plaintext and envelope sizes before allocating or invoking DPAPI; the platform helper must still perform the `DWORD` representability check as defense in depth.

The maximum size is a module-level resource policy, not an arbitrary Windows-specific value. It must be:
- centrally documented;
- enforced before potentially expensive allocation/decoding;
- compatible with DPAPI output expansion and the generic envelope encoding;
- covered by exact-boundary and one-byte-over-boundary tests.

Reject oversize data before any narrowing cast or native call. Do not silently truncate, split, or chunk a secret.

### 4.4 Atomic output semantics

For both operations:
- clear the caller-provided output at entry;
- build the result in a local temporary;
- publish it to the output only after the complete native operation and all validation/copy steps succeed;
- leave output empty on every ordinary failure;
- never expose a partially copied DPAPI buffer as success.

The private helper may report failure through its boolean contract, but it must not convert allocation exceptions into success. Exception behavior must be consistent with the generic wrapper and documented at the boundary. Regardless of exception behavior, native buffers must be released and cleared by RAII cleanup.

## 5. Native buffer ownership and memory hygiene

DPAPI returns buffers allocated by the Windows local allocator. They must be released with `LocalFree`, never `delete`, `free`, `HeapFree`, or an allocator that does not match the native API.

The implementation should centralize this ownership in a small non-copyable RAII guard whose destructor:
1. checks whether the pointer is non-null;
2. clears the full allocated byte range using `SecureZeroMemory` when a valid nonzero length is present;
3. calls `LocalFree` exactly once;
4. nulls its owned pointer/state.

The guard must be active immediately after a successful API call, before any operation that can throw (including `std::string::assign`, allocation, or formatting). This ensures cleanup on normal return, early return, and C++ exception paths.

Validate the returned `DATA_BLOB` before copying:
- a nonzero byte count must have a non-null data pointer;
- a null pointer or inconsistent pointer/length pair is failure;
- the result length must satisfy the configured output bound;
- no pointer arithmetic or copy may occur until these checks pass.

For the DPAPI-unprotected output, wiping before `LocalFree` is mandatory best effort because it contains plaintext. For the DPAPI-protected output, wiping before release is also the required cleanup policy to reduce residual copies of sensitive material and maintain one uniform ownership discipline.

The input `std::string` is borrowed and must not be modified. Do not retain its pointer after the call. Avoid unnecessary intermediate plaintext copies. A `const_cast` used solely to satisfy a legacy Win32 signature must never be used as permission to modify the caller's bytes; prefer a local mutable input buffer if the API contract or static analysis requires writable storage.

### 5.1 Limits of secure erasure

`SecureZeroMemory` applies to the specific owned native allocation. It does not prove erasure of:
- the caller's original `std::string`;
- copies made by the compiler, standard library, allocator, crash reporter, or caller;
- memory pages, swap, hibernation images, dumps, or external instrumentation;
- values retained by downstream APIs or application code.

Do not claim complete process-memory sanitization. The public `ConfigurationSecretValue` RAII wrapper and service contract reduce plaintext lifetime at higher layers, but the caller remains responsible for copies it creates. The DPAPI adapter must clear only memory it owns and must not overstate what that achieves.

## 6. Failure handling and diagnostics

Every native failure is a failure, not a cue to downgrade.

The implementation must:
- capture `GetLastError()` immediately after a failed DPAPI call, before another Win32 call can overwrite it;
- map the failure through the generic Configuration error contract;
- expose only a sanitized, stable error category/message to callers;
- optionally preserve the numeric Win32 error code in a restricted diagnostic field if the existing error model supports it;
- never include plaintext, protected payload bytes, entropy bytes, native pointers, or key material in an error;
- never write secrets to logs, audit records, telemetry, tracing spans, crash annotations, or exception text.

The generic layer should distinguish invalid input, malformed/unsupported envelope, unsupported provider, and native protection/unprotection failure as appropriate. The platform helper must not invent its own incompatible persisted format or leak native implementation details through the public API.

A failed unprotect operation must not return partial plaintext. A failed protect operation must not permit the persistence layer to write the original plaintext. A missing user profile, unavailable DPAPI facility, identity mismatch, corrupted payload, or native denial must fail closed.

## 7. Provider identity and envelope ownership

This file returns/consumes the DPAPI binary payload only. The generic `SecretProtector.cpp` layer owns the durable envelope.

The current provider identifier is `windows-dpapi`. The generic envelope layer owns the outer format version and compatibility prefix. The complete persisted value is therefore not defined by this source file alone.

The following rules apply:
- New writes use the current generic envelope version and current provider identifier.
- The Windows helper accepts only the provider identifier(s) explicitly allowed by the generic compatibility policy.
- Unknown provider identifiers, unsupported envelope versions, malformed encodings, truncated payloads, and empty payloads are rejected before native unprotection.
- Legacy Windows DPAPI envelopes may be read only while an explicit compatibility path exists in the generic layer.
- Legacy compatibility is read-only: after a successful read and deliberate migration/save, new writes use the current envelope.
- Do not change the bytes behind an existing provider identifier without a compatibility plan.
- Do not embed the generic textual prefix in the DPAPI binary blob.
- Do not treat hexadecimal encoding as encryption or authentication; it is only a transport representation for binary data.

DPAPI protects the payload under Windows' identity and policy. The generic envelope provides format/provider identification. File HMAC/integrity and filesystem ACLs are separate layers and must remain separate.

## 8. Interaction with Configuration security and persistence

### 8.1 Authorization is outside this file

The protector must never decide whether a caller is trusted. ConfigurationService must authorize before a secret is revealed or changed. The platform adapter receives bytes only after the higher-level service and persistence pipeline have selected the operation.

No consumer may use the platform helper as a shortcut around:
- schema sensitivity classification;
- principal validation and deny-by-default policy;
- secret-specific read/write/reveal permissions;
- required audit behavior;
- public redaction rules.

### 8.2 Persistence invariants

For every sensitive value:
- only a DPAPI-protected envelope may cross the persistent storage boundary;
- a protection failure aborts the save and must not replace the last recoverable snapshot with plaintext or a partial snapshot;
- an unprotection failure aborts the relevant load and must not publish a partially restored snapshot;
- public snapshots and ordinary reads remain redacted;
- watcher events, diagnostics, audit events, profile exports, and error messages must not contain plaintext;
- backups and restore candidates preserve the protected representation and must be readable only under the intended Windows identity/policy;
- migration must preserve the original protected record until the newly protected representation has been successfully written and verified.

The protector does not provide file authenticity. Where Configuration uses HMAC-SHA256, its key lifecycle must remain independent of the file authenticator that consumes it: generate key material using the system CSPRNG, protect that key using the platform protector, and never create a recursive dependency in which authenticating the key requires the authenticator itself.

### 8.3 Backup, restore, and account migration

A user-scoped DPAPI-protected secret is not a portable backup credential. Backup systems must explain that:
- restoring the file under the same eligible Windows user/profile is the expected recovery path;
- restoring under a different account may make the secret unavailable;
- copying the ciphertext to another machine does not imply that it can be decrypted there;
- a supported account/machine migration requires an explicit trusted re-enrollment or secret re-provisioning workflow;
- no backup tool may weaken protection by changing to machine scope or exporting plaintext silently.

A restore operation that cannot decrypt a secret must report the failure and preserve the original backup. It must not silently replace the unavailable secret with an empty string, a default credential, or an unprotected value.

## 9. Thread safety and lifecycle

The Windows adapter should remain stateless: it should not cache plaintext, retain user tokens, store process-global keys, or maintain mutable per-secret state.

Concurrent calls may execute independently provided each call owns its input/output temporaries and DPAPI buffers. No shared mutable buffer may be reused across operations. If a future implementation adds caching or policy state, it must define synchronization, lifetime, invalidation, and shutdown semantics and add concurrency tests before that state is accepted.

The protector must not retain references to caller-owned strings after a call returns. It must not depend on a UI thread, message pump, window handle, or interactive desktop session.

## 10. Windows build and packaging contract

The Configuration CMake target must:
- add `src/Platform/Windows/DPAPISecretProtector.cpp` only under `WIN32`;
- link `Crypt32` for DPAPI symbols only on Windows;
- keep Windows headers out of public Configuration headers;
- keep the generic library API platform-neutral;
- avoid leaking private Windows link dependencies as public SDK requirements unless a consumer-facing symbol genuinely requires them;
- compile the Windows implementation with the module's supported C++ standard and warning policy;
- include the implementation in the installed library binary while exporting only the intended public headers.

The current module's Windows link set may contain other system libraries for unrelated platform-path functionality. Do not attribute those dependencies to this translation unit without evidence. The DPAPI dependency itself is `Crypt32`.

An installed-package consumer must be able to include `GPlatform/Configuration/ConfigurationSecretProtector.hpp` and use the factory without including `windows.h`, `wincrypt.h`, or any private platform header.

## 11. Required verification

Tests must exercise the real Windows DPAPI backend on Windows. A mock protector proves service behavior but does not prove DPAPI integration. A source file or test executable existing in the repository does not prove the test passed.

### 11.1 Unit/contract tests

- Provider ID is stable and non-empty.
- Empty input follows the documented rejection policy.
- Binary payloads round-trip exactly, including embedded NUL bytes and non-UTF-8 bytes.
- Inputs at the maximum supported size succeed where the platform permits; one byte over the limit is rejected before narrowing/allocation.
- Output is empty on every ordinary failure.
- No partial result is observable after native failure.
- The caller's input remains unchanged.
- Concurrent protect/unprotect calls do not cross-contaminate results.
- Exceptions during output allocation still release and wipe every DPAPI-owned buffer.

### 11.2 Windows native integration tests

Run on supported Windows versions and under a real user profile:
- Protect → Unprotect returns byte-for-byte identical input.
- Protected output is not equal to or a textual inclusion of the plaintext test fixture.
- The generic envelope carries the expected current provider identifier.
- The documented legacy envelope can be read when compatibility is enabled; new writes still use the current format.
- Tampered, truncated, empty, oversized, and malformed binary payloads fail closed.
- Wrong provider identifiers are rejected before the DPAPI call.
- User-scope behavior is documented and tested in an isolated second-user environment where reliable CI infrastructure exists.
- UI-forbidden behavior is verified in a non-interactive test environment.
- Native failure paths leave no output and release all allocated buffers.
- No plaintext is emitted to logs, diagnostics, audit records, or test artifacts.

### 11.3 Persistence and security integration tests

- Save a sensitive Configuration value and inspect the primary file: plaintext must not appear.
- Inspect backups, temporary files, audit records, watcher events, diagnostics, and exported profiles: plaintext must not appear.
- Force Protect failure and prove that the previous valid file remains recoverable and no plaintext fallback is written.
- Force Unprotect failure and prove that no partial snapshot is published.
- Verify that ordinary Get and public Snapshot remain redacted.
- Verify that unauthorized GetSecret/SetSecret operations are rejected before reveal/write.
- Verify backup/restore behavior under the same user identity and documented failure under an ineligible identity.
- Verify that file HMAC/authentication and filesystem ACL tests remain independent of DPAPI round-trip tests.

### 11.4 Failure, concurrency, and stress tests

- Repeated protect/unprotect cycles over varied binary inputs.
- Parallel calls from multiple threads with distinct inputs.
- Repeated construction/destruction of the factory-created protector.
- Simulated native failure and allocation failure at each ownership boundary.
- Large valid and over-limit inputs.
- Repeated corrupted-envelope loads without partial state publication.
- Process termination during a higher-level save must be covered by persistence/recovery tests; this translation unit alone does not provide atomic file replacement.

Security tests must be run on Windows. Android tests, mock-only tests, static source inspection, or a successful non-Windows build do not establish that DPAPI works. Record the exact OS/runtime, compiler, build configuration, test command, and result. If execution is unavailable, report the test as not run.

## 12. Acceptance criteria

The Windows backend is acceptable for production only when all of the following are true:

1. It uses DPAPI with an explicit, reviewed scope and unattended UI policy.
2. It preserves arbitrary input bytes and rejects unsupported lengths safely.
3. It has exception-safe ownership of every DPAPI allocation and clears native buffers before freeing them.
4. It publishes output atomically and never leaks partial plaintext.
5. It returns only sanitized failures and never logs secret material.
6. Its provider identity and compatibility behavior agree with the generic envelope layer.
7. It cannot bypass Configuration authorization, redaction, audit, or persistence invariants.
8. CMake compiles and links it only on Windows, without exposing native APIs through public headers.
9. Real Windows tests cover native round-trip, failure, tampering, identity behavior, concurrency, and persistence integration.
10. Test execution evidence is recorded honestly; source presence is never reported as a passing test.

## 13. Explicit non-goals

This source file is not responsible for:
- cross-device secret synchronization;
- exporting DPAPI master keys;
- moving secrets between Windows accounts;
- implementing a custom cryptographic algorithm;
- encrypting the entire configuration file;
- file-level HMAC or digital signatures;
- filesystem ACL creation or verification;
- schema registration, role policy, principal issuance, or audit-store durability;
- backup retention, atomic replacement, crash recovery, or profile migration;
- secure erasure of copies outside its ownership.

These responsibilities belong to the appropriate Configuration or host components and must not be pulled into the DPAPI adapter.

## 14. Change-control checklist

Any change to this file should be reviewed against the following questions:

- Does it preserve user-scope DPAPI by default?
- Does it change optional entropy, the DPAPI description, or the provider identifier? If so, is the persisted-data migration explicit?
- Are all DWORD conversions guarded?
- Are every native return value and output pointer/length validated?
- Is the DPAPI allocation guarded before any throwing operation?
- Are plaintext native buffers wiped before `LocalFree` on every path?
- Does every failure leave output empty?
- Can the change cause plaintext fallback, weaker scope, or a secret-bearing diagnostic?
- Are Windows-only build/link boundaries still correct?
- Have the real Windows tests and persistence/security tests been updated and run, or clearly marked not run?

A code review must reject any change that weakens the identity binding, skips cleanup, introduces a software fallback key, or makes success possible without a successful native protection operation.

---

**Source-of-truth note:** This document specifies the required architecture and acceptance contract for `DPAPISecretProtector.cpp`. The implementation, generic envelope layer, CMake target, Configuration security policy, persistence code, and test suite remain the executable sources of behavior. Any mismatch must be resolved in code and tests; documentation alone does not establish implementation completeness.
