# LegacyConfigurationSecurity.cpp — Target Architecture and Security Contract

> **Status:** Architecture specification for an archived implementation.  
> **Ownership:** Level 1 — Configuration.  
> **Classification:** Historical source; not an active production implementation.  
> **Canonical modern API:** `GPlatform::Configuration::ConfigurationSecretProtector`, `ConfigurationSecretValue`, `ConfigurationAuthenticator`, the configuration authorization/audit services, and the platform-specific secret-protection providers.  
> **Non-goal:** This document does not authorize reintroducing this archived translation unit into the active library target.

## 1. Purpose and security boundary

The historical `GPlatform::Core::ConfigurationSecurity` implementation combines several distinct responsibilities: Windows file ACL management, DPAPI protection/unprotection, sensitive-key classification, and diagnostic redaction. A production design must preserve the security intent while assigning each responsibility to one explicit owner.

The required outcome is a configuration system in which:

1. Secret values are protected by an operating-system-backed key facility and are never persisted as plaintext.
2. File and directory access is restricted to the identities required by the product's deployment model.
3. Secret disclosure is an explicit, authorized operation with a short and auditable lifetime.
4. Diagnostics, events, snapshots, audit records, errors, crash reports, and exports cannot disclose secret material.
5. Corrupt, unsupported, tampered, inaccessible, or unavailable protection state fails closed.
6. Windows and Android use their native secure-storage mechanisms behind the same platform-neutral contract.
7. Legacy data is migrated through a bounded, observable compatibility path; legacy implementation code is not a second source of truth.

This is a security contract, not a description of what the archived source currently implements.

## 2. Ownership and component boundaries

The responsibilities must remain separated as follows:

| Responsibility | Authoritative owner | Required boundary |
|---|---|---|
| Secret protection abstraction | `ConfigurationSecretProtector` | Platform-neutral Protect/Unprotect result contract |
| Windows secret encryption | Windows DPAPI provider | User- or machine-scope policy selected explicitly |
| Android secret encryption | Android Keystore-backed provider | Non-exportable key material and authenticated encryption |
| Secret value lifetime | `ConfigurationSecretValue` | Non-copyable, explicit reveal, best-effort secure erasure |
| Authorization | Configuration policy/service | Deny-by-default, principal-bound secret operations |
| Security audit | Configuration audit store | Record actor/action/resource/outcome without recording values |
| File persistence and atomicity | `FileConfigurationStore` and persistence layer | Atomic replacement, authenticated format where configured, recovery |
| Integrity/authenticity | `ConfigurationAuthenticator` | Keyed authentication; a plain checksum is not an authenticity control |
| Diagnostic redaction | Configuration diagnostics/serialization boundary | Schema-aware sensitivity metadata, with conservative fallback |
| Path selection | Configuration path/platform-path services | Canonical, platform-correct application data locations |

The archived `GPlatform::Core::ConfigurationSecurity` API must not become a parallel public security subsystem. If a required behavior is missing from the modern owner, implement it there and migrate callers; do not revive the archived class merely to avoid integrating with the current service model.

## 3. Secret protection contract

### 3.1 Platform-neutral interface

The public contract must return typed success/failure results and must not expose platform handles or platform headers:

- `Protect(plaintext)` returns a versioned opaque envelope or a typed error.
- `Unprotect(envelope)` returns plaintext only on successful authentication and decryption.
- Empty-value behavior is explicit and consistent across providers; it must not vary accidentally by platform.
- Input and output size limits are checked before allocation and conversion.
- Unsupported providers, versions, malformed encodings, authentication failures, unavailable keys, and access-denied conditions are distinguishable internally without leaking sensitive details to callers.
- The caller's output is not partially overwritten on failure.
- Provider exceptions are translated at the API boundary; cleanup still occurs before propagation.

The envelope is a storage protocol, not a security primitive. It must identify its format version and provider/key version, and may carry only the metadata required to select the correct decryptor. It must not contain plaintext, raw key material, or unnecessary personal/device identifiers.

### 3.2 Windows DPAPI

The Windows implementation must:

- Use DPAPI with `CRYPTPROTECT_UI_FORBIDDEN`; no interactive prompts are permitted in runtime configuration paths.
- Choose `CRYPTPROTECT_LOCAL_MACHINE` only when a documented service/multi-account deployment requires machine-wide decryption and compensating file ACLs are enforced. Otherwise use the current-user scope so ciphertext is not portable to arbitrary Windows accounts.
- Document account migration, roaming-profile, service-account, backup, restore, and machine-replacement consequences. DPAPI ciphertext must not be represented as universally portable.
- Check every Win32 return value and preserve the relevant error category for diagnostics without exposing plaintext.
- Validate DWORD conversions and impose a product-level maximum smaller than the API's theoretical maximum where appropriate.
- Zero temporary DPAPI output buffers before releasing them; use RAII wrappers for LocalAlloc/LocalFree-owned memory and handles.
- Avoid unsafe casts, stale output buffers, unchecked allocation growth, and undefined behavior for zero-length buffers.
- Treat decryption failure as a hard failure. Never silently return the original ciphertext or an empty secret as a substitute.

### 3.3 Android and other platforms

Android must use the authoritative Android Keystore-backed implementation with authenticated encryption and non-exportable key material. Its key alias/version lifecycle, authentication requirements, backup/restore behavior, invalidation, rotation, and V1-to-V2 migration must be explicit.

A test double is useful for deterministic unit tests but is not evidence that DPAPI, JNI, or Android Keystore works. Unsupported platforms must report an explicit unsupported/security error; they must not fall back to plaintext or a home-grown reversible encoding.

## 4. Envelope, versioning, and migration

The envelope format must be specified independently of any one source file:

- Stable magic/prefix and explicit format version.
- Explicit provider/key identifier sufficient for safe provider selection.
- Strict encoding validation, bounded decoded size, and rejection of trailing or malformed data.
- Authenticated encryption supplied by the platform provider; metadata that influences interpretation must be authenticated or otherwise protected against substitution.
- No plaintext fallback and no downgrade to an older algorithm merely because a newer envelope cannot be read.
- A documented compatibility reader for historical formats, including the old `dpapi:v1:` representation where migration policy still requires it.
- New writes always use the current format. Old formats are read-only during the migration window.
- Migration is transactional: decrypt, validate, write the new envelope, durably commit, verify the new representation, then retire the old representation according to the persistence contract.
- Migration failure preserves recoverable original data and reports a typed error; it must not leave a partially rewritten configuration file.
- Unknown versions/providers are rejected and surfaced for operator action rather than guessed.

Legacy plaintext imports require an explicit compatibility policy. The system must not assume that a key name alone proves a value is safe to import. Sensitive imported values must be protected before durable persistence, and the migration path must ensure plaintext is not left behind in backups, temporary files, diagnostics, or failed-write artifacts.

## 5. File and directory permissions

The security owner must apply permissions to the correct object and verify the resulting security descriptor.

### 5.1 Required policy

- Define the allowed principals by deployment mode: interactive user, service identity, SYSTEM, and administrators only where operationally required.
- Apply least privilege. Do not grant broad `GENERIC_ALL` access by default to every listed principal.
- Protect the DACL from unintended inheritance where required, while preserving explicitly documented parent-directory policy.
- Secure the containing directory as well as the file; a protected file inside a directory writable by an attacker remains exposed to replacement, deletion, and redirection attacks.
- Treat reparse points, symbolic links, junctions, path replacement, and time-of-check/time-of-use races as part of the threat model.
- Prefer handle-based operations and security-descriptor verification on the opened object over trusting a path string checked earlier.
- Define behavior for files that do not yet exist, directories that do not exist, read-only media, network shares, and access-denied conditions.
- Permission failure is a security failure. Do not continue as if the file were private.

### 5.2 Atomic persistence interaction

ACL application must be coordinated with the actual atomic-save protocol. A temporary file must be created securely in the intended directory, receive the intended permissions before sensitive bytes are written, and be replaced using the platform's safe atomic-replacement semantics. The final file's ACL and the directory's ACL must be verified after replacement.

The persistence layer owns temp-file uniqueness, cross-process coordination, flush/durability behavior, replacement, rollback, and crash recovery. The security provider must not invent a second save protocol.

## 6. Sensitive-data classification and redaction

Key-name heuristics are only a fallback. The authoritative classification must come from configuration schema/rule metadata, including sensitivity labels for nested paths and structured values.

The classification system must cover at least:

- passwords, passphrases, tokens, API keys, private keys, client secrets, credentials, connection strings, signing material, refresh/access tokens, and authentication cookies;
- nested arrays/objects and values copied into derived snapshots;
- aliases and legacy key spellings;
- custom schema-defined secret fields;
- secret-bearing error payloads and provider metadata.

Redaction rules:

1. Unprivileged diagnostics must not reveal secret values, ciphertext envelopes, key identifiers that are themselves sensitive, or partial prefixes/suffixes.
2. Audit records record the principal, action, resource path, outcome, reason code, correlation ID, and revision as permitted; never record the secret value.
3. Event payloads, watcher notifications, snapshots, serialization, export, crash reporting, and log formatting must all use the same sensitivity metadata.
4. Unknown/unclassified values crossing a diagnostic boundary must be handled conservatively where the schema or trust boundary requires it.
5. Redaction must be structural and path-aware; a string search for words such as `password` is not an adequate complete control.
6. Tests must prove that plaintext and protected envelopes do not leak through every supported diagnostic/export surface.

## 7. Authorization and disclosure lifecycle

Secret access must flow through the owning `ConfigurationService` and its policy:

- Secret writes require the configured write/apply capabilities.
- Secret reads require an explicit secret-reveal capability.
- Secret deletion requires erase capability and the appropriate apply/commit authorization.
- Production mode is deny-by-default and requires a fail-closed policy and durable audit store as defined by the Configuration contracts.
- Principal identity, tenant/organization scope, and correlation ID must originate from a trusted host boundary; client-provided claims are not sufficient.
- The audit decision required before disclosure must be durably recorded according to the audit contract. If the required pre-disclosure audit fails, the secret must not be revealed.
- Legacy overloads that omit a principal must not bypass policy or production-mode authorization.

The returned secret value must have a deliberately short lifetime. It must not be copied into ordinary configuration values, long-lived objects, UI state, telemetry, or caches. Reveal plaintext only at the point of use and wipe owned temporary buffers on scope exit where feasible.

Secure erasure in C++ is best-effort: copies may exist in allocator buffers, registers, crash dumps, or third-party library internals. The contract must minimize copies and document the limits rather than claiming mathematically guaranteed erasure.

## 8. Error handling and observability

Use typed error categories for invalid arguments, unsupported format/provider, corrupt envelope, unavailable key, access denied, protection failure, decryption/authentication failure, filesystem/ACL failure, and resource exhaustion.

Externally visible errors must be actionable but must not disclose plaintext, ciphertext contents, key material, account secrets, or unnecessary OS internals. Restricted diagnostic detail may include a sanitized platform error code and correlation ID.

Every failure path must:

- leave caller-owned output in a documented state;
- release handles, ACL allocations, and platform buffers through RAII;
- wipe temporary plaintext and decrypted buffers on all exits, including exceptions;
- avoid logging raw input/output;
- preserve the original file when a migration or atomic write fails;
- emit an audit/diagnostic outcome where required without recursively exposing secret material.

## 9. Threat model and required defensive properties

The design must address:

- offline theft of configuration files and backups;
- another local user attempting to read or replace protected configuration;
- unprivileged process access and compromised plugin/process boundaries;
- path traversal, reparse-point substitution, and directory replacement;
- malformed, oversized, truncated, replayed, or downgraded envelopes;
- wrong user, wrong machine, missing/rotated/invalidated key, and restore to a new host;
- crash or power loss during secret migration or atomic replacement;
- diagnostic, event, audit, export, and exception-based leakage;
- unauthorized secret reveal and forged principal/tenant claims;
- concurrent writers and races between permission changes and persistence.

DPAPI/Keystore protects key material and ciphertext at rest; it does not protect plaintext from a process already authorized to decrypt it. The host process, authorization source, memory lifetime, filesystem, backups, and diagnostic pipeline remain part of the security boundary.

## 10. Required test strategy

Tests must be registered with the active Configuration test targets and classified in `Tests/TEST_MATRIX.md`. Archived tests do not count as active coverage.

### Unit and contract tests

- Protect/unprotect round trips for valid non-empty values and the documented empty-value policy.
- Binary and UTF-8 payloads, boundary sizes, and rejected oversized inputs.
- Malformed prefix, unsupported version/provider, invalid hex/base encoding, odd-length payload, truncated payload, and trailing data.
- Wrong-user/wrong-key/provider mismatch and authenticated-data tampering.
- Output-state guarantees after every failure.
- Exception injection at allocation, encoding, platform call, and output assignment boundaries.
- Redaction of every schema sensitivity class, nested structure, alias, and unknown key fallback.
- No plaintext or ciphertext leakage in errors, logs, events, snapshots, exports, and audit entries.
- Authorization allow/deny, missing principal/correlation ID, tenant mismatch, and audit-store failure before reveal.
- Move/destruction and temporary-buffer wiping behavior for secret values.

### Windows integration and security tests

- Real DPAPI round trip under the supported user/service identity.
- Wrong-account and unavailable-profile/key behavior.
- ACL inspection for file and parent directory, including inherited entries and denied identities.
- Reparse-point/symlink and replacement-race tests where the platform harness supports them.
- Secure creation of temporary files and ACL preservation across atomic replacement.
- Access denied, read-only directory, missing path, and replacement failure.
- Legacy DPAPI envelope read-only compatibility and upgrade without plaintext residue.

### Android integration tests

- Real Android Keystore AES-GCM round trip on supported API levels.
- Tampering, unknown/missing/invalidated alias, rotation, V1-to-V2 read migration, and failure cleanup.
- JNI/native bridge tests for both Protect and Unprotect.
- Backup/restore and device migration policy tests.
- Instrumentation must run on a real device or emulator; host-only fakes are not platform verification.

### Failure recovery, concurrency, and stress

- Process termination at each migration/atomic-replacement boundary.
- Disk-full, flush failure, permission-change failure, and cleanup failure.
- Concurrent protection requests and concurrent configuration writers.
- Key rotation while readers are active, with deterministic old/new envelope semantics.
- Repeated large-value protect/unprotect cycles with bounded memory and no unbounded temporary allocation.
- Recovery verifies that each persisted state is either the previous valid version or the complete new version, never a partially written secret.

Every result must state the exact platform, identity, command, and whether the test actually ran. A test source file or a mocked provider is not proof of native platform security.

## 11. Build, packaging, and source classification

- The active Configuration library must compile only the modern provider and service implementation selected by its CMake platform conditions.
- Windows-only headers and libraries must remain behind Windows-specific source/target conditions.
- Android Java/JNI sources and packaging must remain in their authoritative Android integration path.
- Public headers must be self-contained and included in the installed package/export set.
- The archived `LegacyConfigurationSecurity.cpp` and `Tests/Legacy/Archive/LegacyConfigurationSecurityTests.cpp` remain excluded from active targets.
- Any behavior recovered from the archive must be implemented in the modern owner, with active tests and documentation updated in the same change.
- Never add the archived source to CMake simply to make an old test compile.

## 12. Completion and acceptance criteria

This architecture is acceptable only when all applicable conditions are demonstrated:

- One authoritative secret-protection abstraction is used by the real Configuration service and persistence path.
- Windows DPAPI and Android Keystore providers are selected through the platform factory with no plaintext fallback.
- Envelope version/provider validation, compatibility policy, and migration behavior are explicit and tested.
- File and directory permissions are least-privilege, race-aware, and verified after atomic replacement.
- Secret reads are principal-authorized, audited, and exposed only through the secret-value disclosure boundary.
- Schema-aware redaction protects every supported output/diagnostic path.
- Failure paths clean up native resources and sensitive buffers and preserve recoverable persisted data.
- Unit, native platform, integration, security, and failure-recovery tests are registered and executed on the platforms they claim to cover.
- Package consumers can use the supported public API without depending on archived `GPlatform::Core` symbols.
- No duplicate legacy security manager or parallel persistence implementation is introduced.

A passing unit suite alone does not establish production readiness. Platform execution, host identity, persistence integration, authorization, audit durability, and failure-recovery evidence are all required.

## 13. Relationship to the archived source

The archived source is retained as historical evidence of earlier behavior and compatibility requirements. Its API and implementation details are not normative. The current Configuration architecture and its public contracts are normative.

When investigating or migrating a historical behavior:

1. Identify the behavior and the consumer that still requires it.
2. Find the modern owning component and its contract.
3. Implement the behavior there, not in this archived translation unit.
4. Add active tests to the owning test target and update the test matrix.
5. Update compatibility documentation and remove obsolete call paths only when migration safety is established.
6. Verify Windows and Android separately where the behavior is platform-dependent.

## 14. Related authoritative files

- `include/GPlatform/Configuration/ConfigurationSecretProtector.hpp`
- `include/GPlatform/Configuration/ConfigurationSecretValue.hpp`
- `src/Security/SecretProtector.cpp`
- `src/Platform/Windows/DPAPISecretProtector.cpp`
- `src/Platform/Android/AndroidSecretProtector.cpp`
- `include/GPlatform/Configuration/ConfigurationAuthenticator.hpp`
- `include/GPlatform/Configuration/ConfigurationAuthorization.hpp`
- `include/GPlatform/Configuration/ConfigurationAudit.hpp`
- `src/Persistence/FileConfigurationStore.cpp`
- `Documentation/TECHNICAL_CONTRACTS.md`
- `Documentation/LEGACY_COMPATIBILITY.md`
- `Tests/TEST_MATRIX.md`
- `Tests/Security/ConfigurationSecretStorageTests.cpp`

---

**Interpretation rule:** This README specifies what a secure, maintainable configuration-security capability must be. It does not certify that every requirement is currently implemented or verified in GPlatform.
