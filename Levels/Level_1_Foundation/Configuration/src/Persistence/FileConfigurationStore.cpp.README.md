# FileConfigurationStore.cpp — Normative Persistence, Durability, Recovery, and Security Contract

**Module:** Level 1 — Foundation / Configuration  
**Implementation unit:** `src/Persistence/FileConfigurationStore.cpp`  
**Namespace:** `GPlatform::Configuration`  
**Primary abstraction:** `ConfigurationStore`  
**Primary consumers:** `ConfigurationService`, configuration transactions, recovery and backup services  
**Companion private capability:** `src/Persistence/AuthenticatedStoreCapability.hpp`

> **Document type — target-state contract.** This document specifies what the file store must guarantee as a production-quality component. It is not an implementation inventory, a defect list, or evidence that every guarantee is currently implemented or tested. A guarantee is complete only when the implementation, platform integration, active tests, and failure evidence establish it. The source file remains the implementation authority.

---

## 1. Mission and architectural identity

`FileConfigurationStore.cpp` is the durable local persistence adapter for the Configuration domain. It translates a validated, versioned in-memory `ConfigurationSnapshot` into a private, bounded, authenticated (when required), recoverable on-disk representation, and reconstructs a snapshot from that representation without exposing partially read, malformed, unauthenticated, or incompletely decrypted state.

It is not the Configuration system itself. It is the trusted file-system boundary beneath the service and transaction model.

The store must provide five inseparable guarantees:

1. **Correctness:** persisted values and snapshot metadata round-trip without type loss, silent coercion, or ambiguous interpretation.
2. **Durability:** a reported successful save survives the durability boundary promised by the active platform backend; an interrupted save leaves a recoverable committed state.
3. **Isolation:** concurrent writers cannot silently overwrite newer revisions or publish torn mixtures of snapshots.
4. **Security:** storage paths, file objects, secret envelopes, and authenticated bytes are validated before they are trusted or exposed.
5. **Recoverability:** corruption, process termination, and supported legacy formats produce deterministic, explainable outcomes rather than silent data loss or unsafe fallback.

The store must be conservative: when it cannot prove a required precondition or guarantee, it returns a typed failure and preserves the last known committed data. It must never convert an uncertain outcome into success.

## 2. Place in the Configuration architecture

The intended dependency and data flow is:

```text
Host / platform bootstrap
        |
        | resolves an explicit private storage location
        v
PlatformPaths
        |
        v
ConfigurationService
  - schema and value validation
  - revision and transaction policy
  - authorization and secret disclosure policy
  - publication of the active in-memory snapshot
        |
        | validated immutable snapshot + expected revision
        v
ConfigurationStore interface
        |
        v
FileConfigurationStore
  +-- private path and file-object validation
  +-- cross-process coordination
  +-- envelope parser / format compatibility
  +-- integrity and optional keyed authentication
  +-- secret protection and restoration
  +-- atomic commit and durability barriers
  +-- primary/backup candidate reporting
        |
        +--> ConfigurationSerializer / ConfigurationDeserializer
        +--> ConfigurationIntegrity
        +--> ConfigurationAuthenticator
        +--> ConfigurationSecretProtector
        +--> AuthenticatedStoreCapability (private proof)
        |
        v
Private configuration directory
  - primary snapshot
  - recoverable backup
  - stable lock object
  - uniquely named staging files
```

The file store is below the service, not beside it. Higher-level systems must not write its files directly, parse its private envelope, or bypass the Configuration service to publish state.

### 2.1 Ownership boundaries

| Component | Owns | Must not take over |
|---|---|---|
| `ConfigurationService` | Schema validation, authorization, transaction semantics, active snapshot publication, revision policy exposed to callers | Platform file I/O, private envelope parsing, raw secret file handling |
| `ConfigurationStore` | Stable persistence abstraction and typed load/save results | File-format implementation details |
| `FileConfigurationStore` | Local file lifecycle, envelope framing, path/file security, persistence ordering, durability, candidate inspection | Schema policy, UI, application identity, business defaults |
| `ConfigurationSerializer` | Deterministic typed value payload encoding | File I/O, encryption, HMAC, backups, revisions |
| `ConfigurationDeserializer` | Bounded typed payload parsing | Filesystem access, authorization, migration orchestration |
| `ConfigurationIntegrity` | Unkeyed digest primitives for corruption detection | Key ownership or authorization |
| `ConfigurationAuthenticator` | Key lifecycle and keyed authenticity verification/signing | Encryption of setting values, access control, rollback freshness |
| `ConfigurationSecretProtector` | Platform-backed confidentiality of secret material and protected key material | Snapshot selection or schema validation |
| `PlatformPaths` | Platform-specific trusted directory resolution and preparation | Choosing configuration values or persistence format |
| `ConfigurationRecovery` / `ConfigurationBackupRepository` | Recovery workflow, history, retention, preview and restore policy | Duplicating the primary file-store protocol |
| `AuthenticatedStoreCapability` | Private, unforgeable evidence tied to the exact live trusted store instance | Public extension self-attestation |

The store must not depend on Editor, Runtime, Project, Asset, Rendering, Audio, Video, or other higher-level modules. Those modules consume the Configuration service through stable public contracts.

## 3. Public contract and observable semantics

The public API remains the `ConfigurationStore` abstraction:

- `Load()` returns one complete snapshot or one typed error.
- `LoadWithReport()` returns a complete snapshot plus structured candidate-selection evidence.
- `Save(snapshot)` commits one complete snapshot or returns a typed failure.
- `RequiresAuthenticatedIntegrity()` declares whether this store requires an authenticated-integrity policy.
- `SupportsAuthenticatedIntegrity()` reports whether the configured authenticator is initialized and usable.

The file implementation must preserve the interface's substitutability. A caller using `ConfigurationStore` must not need to know the private envelope, operating-system APIs, temporary-file naming, or backup layout.

### 3.1 Load semantics

A successful load means all of the following are true:

1. The selected file object is a regular file in the intended private directory and satisfies the platform's ownership and access policy.
2. The complete file was read within the configured size bound; short reads, concurrent mutation, and trailing unexpected bytes are rejected.
3. The outer format is recognized and every length, integer, marker, version, and boundary is parsed without overflow or out-of-range access.
4. Required keyed authentication is verified over the exact canonical bytes and stable store binding before any parsed content is trusted.
5. The integrity digest is verified when present and required by the format.
6. The typed payload is decoded by the matching deserializer.
7. Metadata is validated, including profile identity, value-source entries, and secret-key references.
8. Every protected secret is successfully unprotected and its logical setting-path binding is verified.
9. No partial snapshot escapes on any failure path.
10. The resulting snapshot is returned to `ConfigurationService` for schema, policy, and publication checks.

The store must never treat successful byte parsing as proof of authorization or semantic validity.

### 3.2 Save semantics

A successful save means:

- the supplied snapshot passed the store-level structural and persistence preconditions;
- its revision did not overwrite a newer committed revision;
- the complete payload and metadata were serialized deterministically;
- every declared secret was protected successfully and no secret was persisted as plaintext;
- the required integrity and authentication envelope was produced;
- the staging file was completely written, flushed, and verified;
- the previous committed state was preserved according to backup policy;
- the new primary was atomically published;
- the platform durability barriers required by the contract completed;
- the resulting file object retained the required private permissions/ACL.

If a failure occurs before publication, the previous primary remains the authoritative committed state. If publication has occurred but a later durability or verification step fails, the result must explicitly represent an uncertain/failed commit and recovery must be able to determine the highest valid committed candidate. The implementation must not report success merely because a rename call returned success.

### 3.3 Errors

Failures must use `ConfigurationResult<T>` and meaningful `ConfigurationErrorCode` values. At minimum, distinguish:

- invalid arguments or impossible snapshot metadata;
- not found / no committed candidate;
- I/O and durability failures;
- malformed or unsupported format;
- corruption or integrity mismatch;
- authentication/key availability failure;
- secret-protection/decryption failure;
- unsafe path, ownership, ACL, link, or file-object rejection;
- revision conflict / stale write;
- injected or externally observed interruption.

Error messages and diagnostic context must not contain secret values, plaintext payloads, authentication keys, protected-key contents, or raw secret envelopes. Include a safe path or operation identifier only where that does not disclose sensitive filesystem information to an unauthorized caller.

## 4. Snapshot identity, revision, and metadata

A persisted snapshot is one logical unit. Its identity is not just the values map. It includes, as applicable:

- monotonically meaningful `revision`;
- positive `format_version`;
- typed configuration values;
- active profile identity;
- value-source provenance;
- explicit secret-key classification;
- format-upgrade, authentication-upgrade, and key-rotation state needed by the service migration lifecycle.

The store must persist the metadata necessary to reconstruct the same logical snapshot. It must not infer secret classification from key names, values, or string prefixes except for narrowly specified legacy migration recognition.

### 4.1 Revision rules

- A lower revision must never replace a higher valid committed revision.
- Reusing a revision with different logical snapshot content is a conflict.
- Repeating an identical save may be idempotent, but it must not hide a damaged/missing primary when the service expects repair.
- Revision comparison must consider both primary and backup candidates before a new commit.
- Integer parsing and incrementing must be checked for overflow.
- Revision freshness is a storage consistency rule, not a substitute for anti-rollback security. A valid old authenticated file can still be replayed by an attacker unless a separate trusted monotonic anchor exists.

The service owns the meaning and assignment of revisions. The store enforces the persistence boundary and refuses stale or contradictory commits.

### 4.2 Metadata canonicalization

Metadata must have a deterministic representation, unambiguous key namespaces, bounded entry count and total byte size, and strict type validation. Duplicate or conflicting metadata entries must be rejected rather than silently resolved. The metadata byte length must count encoded bytes, not Unicode code points or character count.

Unknown metadata keys must follow an explicit version policy: reject when the version requires strict interpretation, or preserve only when forward-compatibility rules explicitly define safe opaque preservation. Never silently discard security-relevant metadata.

## 5. On-disk envelope and format evolution

The current format family includes historical `GPCS1`, `GPCS2`, and `GPCS3` headers, with legacy text and legacy atomic-checksum forms handled through an explicit compatibility path. The target architecture must keep one canonical writer and a deliberately bounded set of readers.

### 5.1 Canonical current envelope

The current writer's GPCS3 representation is conceptually:

```text
GPCS3\n
<revision>\n
<snapshot-format-version>\n
<metadata-byte-length>\n
<deterministic-metadata-payload>
<deterministic-values-payload>
\nGPCS3-INTEGRITY-SHA256-V1=<lowercase-hex-digest>
[\nGPCS3-AUTH-HMAC-SHA256-V1=<authentication-tag>]
```

The exact framing, byte ranges, trailer order, encoding, integer grammar, and canonicalization rules must be specified and tested as a versioned wire contract. The digest covers the complete canonical envelope prefix before the integrity trailer. The HMAC covers the exact specified authenticated bytes and binds the format version and stable store identity/path through the authenticator contract. The authenticator, not this file, owns key generation, key storage, message construction, and MAC verification.

The format must remain unambiguous when payload values contain newlines or marker-like text. Length framing and exact byte boundaries—not heuristic substring parsing—must delimit payload sections. A parser must reject duplicate trailers, malformed hex, unexpected trailing data, impossible lengths, and integer overflow.

### 5.2 Integrity versus authenticity

These guarantees are distinct:

- SHA-256 without a secret key detects accidental corruption but does not stop an attacker from editing the file and recomputing the digest.
- HMAC-SHA-256 (or a future approved keyed construction) detects modification by parties that do not possess the protected key.
- Neither mechanism encrypts values.
- Neither mechanism grants authorization.
- Neither mechanism alone prevents replay/rollback of an older valid snapshot.

Production policy must require a successfully initialized authenticator for stores whose contract requires authenticated integrity. A missing key, failed key unprotection, malformed tag, or failed verification is a security failure; it must not trigger a plaintext or unkeyed fallback. Development compatibility must be explicit, isolated, and incapable of silently weakening production mode.

### 5.3 Compatibility and migration

Readers may accept only explicitly supported historical formats. Every accepted legacy format must have:

- a documented grammar and maximum size;
- deterministic rejection behavior for malformed input;
- a defined mapping into the current `ConfigurationSnapshot`;
- tests with representative fixtures and adversarial truncation/mutation;
- an explicit migration/upgrade signal;
- a safe rewrite path that preserves the last valid source until the new representation is durably committed.

A legacy checksum is not equivalent to modern authentication. If a legacy file lacks HMAC, the store may mark it for an authorized upgrade, but must not claim that the legacy file was authenticated. Migration must never discard unknown values or alter their types without a declared conversion rule.

The writer emits only the canonical current format. Do not add a second writer for a historical format.

## 6. Secret persistence and memory hygiene

The file store must preserve the boundary between ordinary configuration values and explicitly classified secret values.

### 6.1 Save path for secrets

For every key listed in `snapshot.secret_keys`:

1. Confirm the key exists and the classification is valid.
2. Encode the logical key together with the value in a bounded, deterministic protected payload.
3. Protect that payload through `ConfigurationSecretProtector`.
4. Replace the persisted representation with the protected envelope.
5. Fail closed if no protector is available or protection fails.
6. Ensure the final serialized file contains no plaintext secret representation.
7. Clear temporary plaintext buffers and temporary copies on all reachable success and failure paths to the strongest guarantees supported by the C++ and platform memory model.

Secret metadata is explicit and travels with the snapshot. The store must reject a secret marker referring to a missing value, a non-string protected envelope, malformed decrypted content, a key/value mismatch, or an unsupported protection envelope.

### 6.2 Load path for secrets

- Parse and validate the outer envelope before unprotecting individual secret values.
- Unprotect only keys explicitly classified as secret by trusted persisted metadata or a narrowly defined legacy migration rule.
- Bind ciphertext to the intended logical key/path (and, where the protector contract supports it, purpose and tenant/store context) to prevent swapping a protected value between settings.
- Reject malformed, truncated, unknown-version, wrong-key, or context-mismatched envelopes.
- Do not return a snapshot with a subset of secrets decrypted.
- Keep decrypted values inside the trusted service/store path; callers and extensions must not receive raw store snapshots without passing service authorization.
- Signal key rotation or envelope upgrade without exposing plaintext in diagnostics.

### 6.3 Memory and diagnostics

Temporary secret copies may exist during serialization and protection, but their lifetime must be minimized and cleanup must cover every return path. Use the established secure-erasure abstraction consistently; do not assume ordinary container destruction overwrites memory. Do not log secret values, decrypted payloads, keys, HMAC tags, or full serialized snapshots. Diagnostics should report the operation, safe error category, revision when safe, and candidate identity—not secret content.

## 7. Filesystem trust boundary

The storage directory is a security boundary, not a convenience path.

### 7.1 Directory requirements

- The caller supplies an explicit dedicated path resolved through the platform path contract.
- The parent directory must exist or be created through the approved private-directory preparation path.
- The final directory must be a real directory owned by the expected user/application principal and restricted to that principal.
- Reject symbolic links, Windows reparse points, unexpected file types, foreign ownership, unsafe hard-link counts where relevant, and path components that escape the trusted root.
- Do not silently fall back to a shared, temporary, current-working-directory, or public directory.
- Verify the opened directory/file handle itself where the platform supports handle-based validation; path-string checks alone are vulnerable to time-of-check/time-of-use races.

### 7.2 File requirements

Primary, backup, lock, and staging files must have predictable object types and private access controls. A pre-existing object must be inspected before it is opened or replaced. A path that resolves to a directory, device, symbolic link, reparse point, foreign-owned file, or disallowed hard-linked object must be rejected.

On POSIX-like platforms, use no-follow opens and verify ownership, regular-file type, link count, and restrictive mode through the opened descriptor. On Windows, validate the opened handle and security descriptor, reject reparse points, and verify the intended owner/DACL. The platform-specific implementation must document what it can prove and must fail closed when a required property cannot be verified.

Do not weaken permissions on an object until its identity and ownership are established. Permission repair must not become a mechanism for taking over an attacker-controlled path.

### 7.3 Stable path identity

The store path must be normalized and bound consistently for authentication and locking. Different textual aliases to the same underlying file must not accidentally create independent concurrency domains or inconsistent HMAC identities. The normalization policy must be platform-aware, deterministic, and compatible with legitimate relocation/restore workflows.

## 8. Concurrency and isolation

The file store must be safe under concurrent access from multiple threads and multiple processes.

### 8.1 Required coordination

- Serialize commits to the same logical store using a stable per-store lock object.
- Use an inter-process lock with a documented acquisition/release and crash behavior.
- Keep in-process synchronization scoped to the store identity; unrelated configuration stores must not block one another unnecessarily.
- Hold the commit lock across revision inspection, conflict decision, backup staging/publication, primary replacement, and the associated durability barriers.
- Define read consistency: a load must inspect a coherent candidate set and must not combine a primary from one commit with a backup from another without a documented selection rule.
- Avoid invoking external callbacks, policy providers, or user code while holding internal locks.
- Ensure lock handles are released on all exits and process termination releases OS-owned locks.

### 8.2 Conflict behavior

Two writers starting from the same base revision must not both overwrite one another silently. The second commit must observe the first committed revision and either fail with a conflict or proceed only through an explicit service-level merge/retry decision. The file store must not merge maps on its own because it does not own schema, policy, or conflict-resolution semantics.

### 8.3 Bounded waiting

Lock acquisition must have an explicit timeout/cancellation policy where the caller contract requires responsiveness. A timeout is a typed failure and must not be mistaken for lock ownership. The implementation must not spin indefinitely or leave stale lock files interpreted as permanent ownership; the OS lock state, not the mere presence of the lock pathname, determines ownership.

## 9. Atomic commit and crash consistency

A save is a protocol, not a single file write. The target protocol is:

1. Validate path, directory, existing primary/backup objects, snapshot metadata, and revision preconditions.
2. Acquire the stable per-store inter-process lock.
3. Re-read the authoritative candidate set while holding the lock.
4. Reject stale or same-revision/different-content snapshots.
5. Build the complete protected and serialized envelope in memory under size bounds.
6. Create a unique sibling staging file with exclusive creation and private permissions.
7. Write all bytes, handling partial writes and interruptions.
8. Flush the staging file to stable storage and verify its file object and permissions.
9. Preserve the previous highest valid committed snapshot as a staged backup.
10. Flush the backup staging file, atomically publish the backup, and flush the containing directory where required.
11. Atomically replace the primary with the fully written staging file.
12. Verify the published primary through a safe handle and validate its expected envelope/revision.
13. Flush the containing directory or use the documented platform-equivalent durability primitive.
14. Report success only after all required barriers and verification have completed.
15. Clean up owned staging artifacts without deleting another writer's files.

The precise order must preserve at least one valid committed candidate at every crash point. The backup must never be overwritten by an unverified or lower-revision candidate. A crash between backup publication and primary replacement must leave a valid old backup and a valid old or new primary; recovery must choose deterministically.

### 9.1 Unique staging names

Staging names must be collision-resistant and created atomically with exclusive-create semantics. Include sufficient process-local and process identity entropy/uniqueness; the name itself is not a security secret. Never open a pre-existing staging path for truncation. Cleanup must remove only artifacts created by the current save operation.

### 9.2 Durability claims

Atomic rename and durable persistence are different properties. A successful rename does not, by itself, prove that file contents and directory-entry changes have reached stable storage. Each platform backend must document the exact guarantees and required flush operations. If the platform or filesystem cannot provide the requested guarantee, the store must expose that limitation rather than advertise stronger durability.

## 10. Recovery and candidate selection

The primary and backup are independent candidates. Each candidate must be validated independently through the same strict path, file-size, format, integrity, authentication, deserialization, and secret-unprotection pipeline.

The selection policy must be deterministic:

1. Reject candidates that fail security, format, integrity, authentication, or complete decoding.
2. Among valid candidates, select the highest valid revision.
3. If revisions are equal, require equivalent logical snapshot identity or apply a documented deterministic tie-break; equal revision with different logical content is a conflict/corruption condition, not an arbitrary preference.
4. If only one candidate is valid, select it and report why.
5. If neither is valid, return a corruption/recovery failure with safe per-candidate reasons; do not invent defaults or silently create an empty configuration.

`LoadWithReport()` must return candidate identities, accepted/rejected status, revision where known, typed error category, selected candidate, and selection reason. Reports must not include secret values or raw envelope bytes.

Candidate selection and repair are separate operations. A load report may identify a recoverable backup without silently rewriting the primary. Repair belongs to an explicit recovery workflow that revalidates the source, stages a replacement, commits atomically, and records the result. This separation allows the service or host to decide whether automatic repair is permitted in the current lifecycle.

## 11. Authentication capability and production integration

A file store that requires authenticated integrity must say so through the store contract. A production service must not infer trust from a user-supplied boolean, a type name, or a provider's self-declared claim.

The private `AuthenticatedStoreCapability` is intended to provide an unforgeable, instance-bound proof that the exact live store was created by the trusted factory with an initialized authenticator. Its token must:

- remain private to the Configuration implementation;
- be bound to the exact store instance and expire when that instance expires;
- not be transferable to wrappers, decorators, or arbitrary providers;
- be created only by the trusted factory path;
- never expose key material or a signing oracle.

The service owns the production policy decision. The file store owns byte-level verification/signing. A valid capability is evidence of store construction/configuration, not proof that every operation succeeded or that a snapshot is fresh.

Authentication must bind the exact canonical bytes, envelope version, and stable store context. A missing tag when authentication is required, an invalid tag, an unavailable key, or a failed verifier must be a hard security failure. There must be no fallback to SHA-only acceptance in production.

## 12. Resource limits and hostile input

All persisted data is untrusted input until the complete validation pipeline succeeds—even when it resides in a private directory.

The implementation must enforce limits before allocation and throughout parsing, including:

- maximum total file bytes (the current implementation uses a 16 MiB ceiling; any change must be deliberate, versioned where relevant, and tested);
- maximum metadata bytes and entry count;
- maximum key/path length;
- maximum nesting depth and collection count as defined by the serializer/deserializer contract;
- maximum secret-envelope and decrypted payload size;
- maximum numeric token length and strict integer range;
- bounded error/report size and bounded recovery candidate count.

Reject integer overflow, length underflow/overflow, duplicate keys, invalid encodings, malformed trailers, impossible counts, unsupported value tags, excessive nesting, and trailing unconsumed bytes. Do not allocate from a file-provided length until it has been checked against both the file size and the configured maximum.

The parser must not perform filesystem operations, dynamic code loading, expression evaluation, or other side effects based on persisted content.

## 13. Migration, key rotation, and upgrade lifecycle

The store participates in migration but does not own the whole migration policy.

- `ConfigurationDeserializer` recognizes only explicitly supported legacy payload grammars.
- The store maps supported legacy content into a current snapshot and sets explicit upgrade flags.
- `ConfigurationService` decides when the loaded snapshot may be upgraded and saved under the current policy.
- A secret key rotation must decrypt using a supported historical key version, re-protect using the current key, and commit the new snapshot atomically.
- Authentication upgrade from an unkeyed legacy format must be explicit and must not retroactively label the old file authenticated.
- Migration must preserve revision semantics and provenance according to the service contract.
- A failed migration leaves the original readable candidate intact.
- Old format readers may be retired only through a declared compatibility policy and fixtures demonstrating the supported upgrade path.

Do not make the file store silently rewrite a legacy file during a read unless the service contract explicitly authorizes and coordinates that migration.

## 14. Failure injection and observable state transitions

The save protocol must expose deterministic internal checkpoints for failure-injection tests. Checkpoints are test seams, not public business APIs. The intended state transitions include:

- staging file created;
- staging bytes fully written;
- staging file flushed;
- backup copied;
- backup staging file flushed;
- backup published;
- backup directory flushed;
- primary replaced;
- primary directory flushed.

For each checkpoint, tests must prove:
- the returned result is correct;
- the old/new primary and backup state is understood;
- a fresh process can reopen the store;
- recovery selects the highest valid committed snapshot;
- no partial file is accepted;
- temporary artifacts are cleaned or safely ignored;
- no secret plaintext leaks;
- retrying the operation is safe and does not reuse an already committed revision incorrectly.

Failure injection must also cover short writes, interrupted system calls, permission changes, lock acquisition failure, disk-full conditions, flush failures, failed rename/replace, corrupted backup, and process termination at commit boundaries. A fault-injection callback must not be invoked under a lock if it can execute arbitrary user code; if checkpoints are deliberately internal and synchronous, their reentrancy and lock semantics must be documented and tested.

## 15. Diagnostics and audit boundary

The store should expose enough structured information for the service and host to explain persistence outcomes without leaking protected data.

Safe diagnostic dimensions include:

- operation (load, save, verify, recover, migrate);
- candidate role (primary, backup, staging);
- revision when known and safe;
- format version;
- typed error category;
- platform I/O code where useful;
- recovery selection reason;
- correlation identifier supplied by the owning service.

The store must not independently invent principal identity or authorization decisions. Authorization and security audit belong to `ConfigurationService` and its policy/audit components. The store may supply structured low-level outcome data, but must not duplicate audit records or expose raw secrets.

No logging or exception text may include plaintext values, protected key bytes, authentication tags, complete file contents, or decrypted secret payloads.

## 16. Performance and lifecycle

Correctness and confidentiality take priority over micro-optimizations. Within those constraints:

- Avoid serializing the same immutable snapshot repeatedly in one save.
- Bound memory amplification from simultaneous copies of the snapshot, protected values, serialized metadata, serialized payload, and final envelope.
- Avoid a process-global lock that serializes unrelated store paths.
- Keep lock and file-handle lifetimes lexical and exception-safe.
- Avoid unbounded retries and polling.
- Do not retain decrypted secrets in long-lived store members.
- Do not cache a loaded snapshot inside the file store unless cache invalidation and cross-process revision visibility are formally defined.
- Make store construction side-effect free; explicit operations perform path preparation and I/O.
- Ensure destruction releases handles and wipes owned sensitive buffers as far as the platform permits.

The factory should provide a clear ownership model for the secret protector and authenticator. A store must not unexpectedly substitute a weaker provider when an explicitly configured provider fails.

## 17. Platform contract

Platform-specific code must implement the same observable persistence semantics while using native primitives appropriate to each supported target.

### Windows

The backend must use safe handle-based file operations, reject reparse points, verify owner and DACL, use exclusive staging creation, flush file data, atomically replace/publish files with documented write-through semantics, and ensure lock handles are correctly acquired and released. ACL verification must prove the intended owner-only policy, not merely that an ACL exists.

### Android

The native file backend must operate only inside the application-private files root supplied by the host. Secret protection is delegated to the Android platform protector/Keystore bridge. Native persistence and Java bridge integration must preserve envelope compatibility, lifecycle, and error semantics. Source-parity checks do not prove device behavior; native/JNI/Keystore round-trip tests must run on a device or emulator.

### Other platforms

A platform is supported only after it has a complete path-resolution backend, secure file-object handling, inter-process locking semantics, atomic replacement and durability strategy, secret-protection provider where required, and native tests. Do not imply Linux/macOS support solely because POSIX code compiles or because a generic filesystem API exists.

## 18. Required verification strategy

The test suite must validate observable guarantees, not just helper functions or source patterns. Tests must use isolated temporary roots and deterministic fixtures, clean up reliably, and run against the modern public API.

### 18.1 Unit and format tests

- GPCS1/GPCS2/GPCS3 valid fixtures and exact round-trips.
- Every supported legacy text/atomic format and explicit upgrade signals.
- malformed header, missing newline, invalid/overflow revision, zero/invalid format version;
- malformed/overflow metadata length and truncated payload;
- duplicate or conflicting metadata keys and invalid metadata types;
- unsupported version, malformed digest/HMAC trailer, duplicate trailer, trailing bytes;
- maximum file size and one byte beyond it;
- typed value preservation for every supported `ConfigurationValue` alternative.

### 18.2 Persistence and durability tests

- first save, replacement save, identical revision idempotence, lower revision rejection, same-revision/different-content conflict;
- partial write and interrupted write handling;
- file flush and directory flush failure;
- backup staging/publish failure;
- atomic replace failure;
- reopen from a new store instance and a new process;
- exact permissions/ACL after first creation, replacement, and legacy migration.

### 18.3 Security tests

- symlink, hard-link, reparse-point, directory, device, foreign-owner, and unsafe-parent rejection where applicable;
- TOCTOU replacement attempts between path check and open;
- malformed/forged HMAC, modified metadata, modified revision, modified path binding, wrong key, missing key, and missing required tag;
- digest mismatch and truncated/corrupted envelope;
- secret protector unavailable/failing, malformed ciphertext, wrong key/path binding, rotation, and no plaintext on disk;
- secret redaction in errors and diagnostics;
- inability of an arbitrary wrapper/provider to forge the trusted authenticated-store capability.

### 18.4 Concurrency tests

- many threads saving the same store;
- independent stores saving concurrently without unnecessary cross-store serialization;
- multiple processes contending for one store;
- readers during replacement;
- stale writers starting from the same base revision;
- process termination while holding the OS lock;
- lock timeout/interruption and subsequent successful reacquisition.

### 18.5 Failure-recovery and stress tests

- terminate the writer after every save checkpoint;
- restart and inspect primary/backup candidates;
- corrupt primary while retaining valid backup;
- corrupt backup while retaining valid primary;
- both candidates invalid;
- backup newer than primary;
- equal revision with equal and unequal content;
- repeated save/reopen/recovery cycles under constrained disk space;
- repeated migrations and key rotations without data loss;
- bounded memory and execution time for maximum-size and adversarial files.

### 18.6 Integration and package tests

- `ConfigurationService` load/save with schema validation and revision policy;
- production-mode authenticated store requirement;
- secret access through authorized service APIs only;
- profile, backup, restore, and migration lifecycle;
- installed-package consumer using only public installed headers and exported CMake targets;
- Android bridge parity plus device-side Keystore/JNI verification.

A test source file is not proof of execution. A CTest registration is not proof of passing. A source-level script is not a native filesystem security test. Reports must state exactly which commands ran, on which platform, and which assertions passed.

## 19. Completion criteria

The file-store contract is complete only when all of the following are demonstrated:

1. One canonical current writer and bounded, documented compatibility readers.
2. Exact snapshot and metadata round-trip without type or provenance loss.
3. Production-required keyed authentication with no silent downgrade.
4. Secret confidentiality, path binding, and memory hygiene.
5. Private directory and file-object validation against platform-specific attacks.
6. Correct per-store thread/process coordination and stale-write conflict handling.
7. Atomic replacement with documented file and directory durability barriers.
8. Deterministic primary/backup candidate selection and explicit repair.
9. Crash/failure injection proving recoverability at every commit boundary.
10. Active unit, integration, concurrency, stress, security, and failure-recovery tests.
11. Correct CMake source inclusion, public/private header boundaries, and installed-package behavior.
12. Honest platform support declarations and actual native verification.

No single successful save/load test is sufficient evidence for this contract.

## 20. Explicit non-goals

This implementation unit must not become:

- a general-purpose database or distributed configuration service;
- a profile manager or backup-history UI;
- a schema registry or validation engine;
- an authorization or identity provider;
- a cryptographic library with its own parallel key store;
- a general filesystem/path utility library;
- a serializer for arbitrary application objects;
- a network synchronization or cloud replication protocol;
- a source of configuration defaults or environment-specific policy.

Those responsibilities belong to their designated components or to separately specified providers.

## 21. Engineering rules for future changes

Any change to this file must preserve the public `ConfigurationStore` contract and the dependency boundaries in this document.

Before changing the on-disk representation, update the format contract, compatibility fixtures, migration tests, and the corresponding serializer/deserializer expectations in the same change. Before changing commit ordering, add or update failure checkpoints and prove the state after every interruption boundary. Before changing platform security code, add native tests for the actual OS primitive and verify the opened object, not just its path string. Before changing authentication behavior, update the authenticator contract and production-policy tests. Before changing secret handling, prove that no plaintext reaches disk, diagnostics, or unauthorized callers.

Never claim that a feature is implemented because it is described here. Never claim tests passed unless they were executed and their results were observed. Documentation is the target contract; source code and executable evidence determine implementation status.
