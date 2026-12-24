# ConfigurationBackupRepository.cpp — Normative Backup, Restore, Retention, and Recovery Contract

**Owning system:** Level 1 — Foundation / Configuration  
**Implementation unit:** `src/Recovery/ConfigurationBackupRepository.cpp`  
**Public contract:** `include/GPlatform/Configuration/ConfigurationBackupRepository.hpp`  
**Namespace:** `GPlatform::Configuration`  
**Primary coordinator:** `ConfigurationService`  
**Persistence boundary:** `ConfigurationStore` / `FileConfigurationStore`

> **Document status — target-state architectural contract.** This document defines what this implementation unit is required to become and the guarantees a production implementation must provide. It is not a claim that every requirement below is implemented, integrated, or tested today. A method name, source file, test registration, or passing narrow test is not proof of a complete guarantee. Implementation and test status must be reported separately from this normative specification.

---

## 1. Mission and architectural identity

`ConfigurationBackupRepository` is the historical snapshot repository for the Configuration system. Its purpose is to preserve independently addressable, immutable, verifiable recovery points and to provide a controlled path for inspecting and proposing restoration from those points.

It must provide five inseparable properties:

1. **Historical correctness:** each published backup represents one complete, internally consistent Configuration snapshot at a known revision.
2. **Confidentiality and authenticity:** sensitive values are protected at rest, and the repository can detect unauthorized modification or substitution according to the host's mandatory security policy.
3. **Durability:** a backup is never reported as successfully published while only a partial or volatile staging file exists.
4. **Safe restoration:** a backup is validated before use; a restore is previewed, bound to a known base state, and committed at most once.
5. **Bounded lifecycle:** retention, temporary state, storage growth, concurrency, and cleanup have explicit limits and observable outcomes.

The repository is not a second Configuration service, a general-purpose database, a user-interface component, or an independent authorization provider. It is a focused recovery/persistence component beneath the service layer.

The repository must prefer a typed failure and preservation of existing valid data over a best-effort success that hides uncertainty.

## 2. Ownership and dependency boundaries

### 2.1 Responsibilities owned here

The repository owns:

- the lifecycle of historical backup objects within its configured storage scope;
- generation and validation of backup identities;
- creation and publication of complete backup snapshots;
- enumeration and metadata reporting for valid backups;
- validation of a selected backup before it can be used;
- deterministic full and selective restore-difference calculation;
- bounded, expiring, single-use restore-preview state;
- retention selection and deletion of expired/unneeded backups;
- cleanup of temporary files and sensitive temporary values created and owned by its operations;
- safe, typed reporting of repository, integrity, storage, and cleanup failures.

### 2.2 Responsibilities explicitly outside this class

The repository must not:

- define configuration schemas, defaults, profiles, layer precedence, or domain validation rules;
- authenticate a user, choose a principal, or grant permissions;
- decide whether a user may read, create, list, delete, or restore backups;
- write directly to the active configuration store during restore;
- publish configuration-change events or apply runtime effects;
- own the active in-memory configuration snapshot;
- bypass Configuration transactions, revision checks, auditing, or observer publication;
- implement a second file-envelope, encryption, or HMAC protocol independent of the canonical store/security components;
- synchronize or replicate backups to remote devices/cloud storage;
- expose raw backup payloads or secret values through diagnostics or metadata APIs.

The public entry point for privileged operations must remain `ConfigurationService`. The service is responsible for principal-aware authorization, tenant/organization/project scope, policy evaluation, audit records, schema validation, transaction orchestration, persistence of the restored snapshot, and application of the resulting configuration.

### 2.3 Dependency direction

The intended dependency direction is:

```text
Host / platform bootstrap
        |
        v
ConfigurationService
  - principal and authorization policy
  - schema and semantic validation
  - active snapshot and revision ownership
  - transaction, audit, and change publication
        |
        +----> ConfigurationBackupRepository
        |        - historical backup lifecycle
        |        - backup listing and verification
        |        - restore preview and candidate construction
        |        - retention and repository cleanup
        |
        +----> ConfigurationStore / FileConfigurationStore
        |        - canonical snapshot format
        |        - atomic persistence and recovery
        |        - secret protection and integrity policy
        |
        +----> ConfigurationAuthenticator
        +----> ConfigurationSecretProtector
        +----> PlatformPaths
        +----> ConfigurationSnapshot / ConfigurationPath
```

The repository belongs to Level 1 Foundation. It must not depend on Editor, Project, Player, Runtime, Rendering, Audio, Video, or other higher-level systems. Higher levels consume backup/restore capabilities through the service contract.

## 3. Core invariants

Every implementation and future change must preserve these invariants:

| ID | Invariant |
|---|---|
| BKR-001 | A published backup is complete, immutable, and independently identifiable. |
| BKR-002 | A backup identity can never be interpreted as an arbitrary filesystem path. |
| BKR-003 | A successful create result refers to a backup that has crossed the documented publication and durability boundary. |
| BKR-004 | The caller's input snapshot is never mutated by backup creation. |
| BKR-005 | Secret classification is explicit metadata; it is never guessed from key names or value contents. |
| BKR-006 | No plaintext secret is written to backup files, staging files, filenames, metadata, logs, or error text. |
| BKR-007 | Integrity/authentication checks occur before untrusted backup content is accepted for restore. |
| BKR-008 | A preview is tied to the exact base revision/state against which it was computed. |
| BKR-009 | A preview can be committed no more than once and expires after a bounded lifetime. |
| BKR-010 | A stale preview cannot overwrite or silently merge over a newer active configuration. |
| BKR-011 | Restore produces a candidate snapshot; only the service can validate, authorize, persist, and publish it. |
| BKR-012 | Selective restore changes only the explicitly selected logical paths and their path-scoped metadata. |
| BKR-013 | Retention never deletes a backup that is still required by an active operation or pinned by policy. |
| BKR-014 | Cleanup failures are observable and cannot be silently converted into full success. |
| BKR-015 | Concurrent threads and processes cannot publish duplicate identities, corrupt enumeration, or delete each other's active temporary files. |
| BKR-016 | Unknown, malformed, unsupported, unauthenticated, or corrupt backup content is never treated as a valid recovery point. |
| BKR-017 | Resource usage is bounded before parsing, decrypting, allocating, or retaining untrusted content. |
| BKR-018 | Every platform-specific filesystem guarantee is verified against the opened file object, not only a path string. |

## 4. Backup identity and metadata model

A backup is a versioned historical object, not merely a file whose name contains a timestamp.

### 4.1 Required logical metadata

The backup envelope must carry, or safely reference, at least:

| Field | Required meaning |
|---|---|
| BackupId | Opaque unique identifier; not a caller-controlled path fragment. |
| SnapshotRevision | Revision of the source Configuration snapshot. |
| CreatedAtUtc | Creation time in UTC with a defined precision and encoding. |
| BackupFormatVersion | Version of the backup envelope and metadata contract. |
| SnapshotFormatVersion | Version of the contained Configuration snapshot. |
| RepositoryScope | Stable application/repository/scope identity needed to prevent cross-scope substitution. |
| IntegrityMode | Required digest/authentication mode for this backup. |
| AuthenticationKeyId | Non-secret key identifier/version when keyed authentication is used. |
| PayloadLength | Exact encoded payload byte length. |
| PayloadDigest | Digest for corruption detection, distinct from keyed authenticity. |
| CreationReason | Bounded, non-secret reason/category when the host supplies one. |
| ProducerVersion | Optional product/build identity for compatibility diagnosis. |

Actor, tenant, project, or organization metadata must be included only where required by the host's scope and audit policy. Such metadata must be minimized, access-controlled, and treated as potentially sensitive. Do not embed personal data or secrets in a filename or unbounded free-form reason string.

### 4.2 Identifier requirements

Backup IDs must be generated from a cryptographically secure random source or an equivalently strong collision-resistant mechanism. Wall-clock time, snapshot revision, and a process-local counter are not sufficient as the sole identity source.

The storage filename may be derived from the opaque ID using a strict canonical encoding. Before any filesystem operation, validate the entire identifier against the one accepted grammar. Reject path separators, dot segments, alternate separators, drive prefixes, control characters, Unicode confusables if the encoding allows them, and any noncanonical spelling.

A collision must fail safely. It must never truncate or replace an existing backup. IDs must not be reused after deletion.

### 4.3 Immutability

After publication, a backup's content and security metadata are immutable. Updating an old backup in place is forbidden. Format conversion or re-authentication must create a new object or a separately specified atomic migration that preserves the original until the new object is independently verified.

## 5. Backup creation contract

The public creation operation must be a staged, failure-aware transaction.

### 5.1 Required sequence

1. Validate the input snapshot's structural invariants, format version, revision, key metadata, and configured size/complexity limits.
2. Confirm the repository scope and its private storage directory are configured and safe.
3. Confirm the active security policy. If authentication or secret protection is mandatory, missing or uninitialized providers cause a fail-closed result.
4. Generate a collision-resistant BackupId and reserve it without replacing an existing object.
5. Capture an immutable logical copy of the input snapshot. The caller's object and owned buffers remain untouched.
6. Validate secret-key metadata against the snapshot's actual value paths. Reject duplicate, malformed, or dangling secret declarations according to the snapshot contract.
7. Protect every declared secret using the configured `ConfigurationSecretProtector`. Any protection failure aborts publication; plaintext fallback is prohibited.
8. Serialize the snapshot using the canonical, versioned Configuration serializer/store format. The backup layer must not invent a competing value serialization format.
9. Construct a versioned backup envelope with bounded metadata, exact byte lengths, repository/scope binding, integrity digest, and required keyed authentication.
10. Create a uniquely named staging file inside the same trusted filesystem volume/directory as the final backup. The name must be unpredictable and opened with exclusive-create semantics.
11. Write all bytes with short-write and interruption handling. Enforce maximum file size and checked arithmetic for every offset and length.
12. Flush the file according to the selected platform durability contract; close it and check all errors.
13. Reopen the staged object through a safe handle, verify its type, size, envelope, digest, authentication, and parseability.
14. Publish it under its final ID using a no-replace atomic operation. A pre-existing destination is a collision, not permission to overwrite.
15. Flush the containing directory/metadata where the platform supports and the durability contract requires it.
16. Re-open the published object and verify the published identity and content if required by the configured assurance level.
17. Return metadata that identifies only the committed backup. Never return values or secret material.
18. Run retention as a distinct post-publication operation and report its outcome without misrepresenting whether backup publication succeeded.

### 5.2 Atomicity and uncertain outcomes

A partially written staging file must never appear in the valid backup listing. If any step before publication fails, the operation removes only its own staging object and preserves all previously published backups.

If publication succeeds but a later directory flush, verification, or retention step fails, the result must distinguish the already-published backup from the failed follow-up step. The API/result contract must not ambiguously claim either that no backup exists or that every requested operation succeeded.

The implementation should expose an explicit operation outcome (or equivalent structured result) that can represent:

- backup not published;
- backup published and durable under the selected contract;
- backup published but a post-publication verification/durability step is uncertain;
- backup published but retention/cleanup failed.

If the existing public return type cannot express this distinction, the API contract must be evolved deliberately rather than hiding the state in a log message.

### 5.3 Snapshot consistency

The service must supply a stable snapshot associated with a known revision. The repository must not call back into the service while holding its own locks, and it must not attempt to reconstruct a live snapshot by reading multiple mutable service fields.

When a backup is created before a primary save, the service defines and documents the ordering: which exact prior revision is backed up, what happens if primary save fails, and how recovery distinguishes the primary and historical copy. A historical backup is not a replacement for the file store's adjacent crash-recovery candidate.

## 6. Backup format, integrity, and confidentiality

### 6.1 One canonical snapshot format

The backup must reuse the Configuration snapshot serializer/deserializer and the canonical file-store semantics. It must not maintain an independent parser that can drift from the primary store or interpret values differently.

The backup envelope may add repository-specific framing and metadata, but its payload must remain versioned and unambiguous. Every field must have explicit encoding, byte length, maximum size, and compatibility behavior.

### 6.2 Distinguish integrity, authenticity, and secrecy

These are separate guarantees:

- **Digest/checksum:** detects accidental corruption. An attacker able to rewrite the payload can usually rewrite an unkeyed digest too.
- **Keyed authentication:** HMAC or a suitable signature proves that the content and authenticated metadata were produced by a trusted key holder and have not been modified.
- **Confidentiality:** platform-backed secret protection encrypts sensitive values. HMAC and checksums do not encrypt data.

Required authentication must cover the exact canonical envelope fields that affect interpretation: format version, repository/scope identity, BackupId, revision, timestamps, payload length, payload digest, and payload bytes. Any field excluded from the MAC must be explicitly justified as non-security-relevant and independently validated.

Use the established `ConfigurationAuthenticator` and `ConfigurationIntegrity` contracts. Do not implement private cryptographic primitives in this translation unit. Authentication comparisons must use the established constant-time verification implementation.

### 6.3 Fail-closed behavior

- Missing required authenticator: reject create/read/restore according to policy.
- Uninitialized or invalid key: reject; never downgrade to an unauthenticated backup silently.
- Invalid MAC/tag: reject the backup and do not expose parsed values.
- Unsupported mandatory format: return a typed unsupported-format error.
- Secret unprotect failure: reject the snapshot; do not substitute empty/default values.
- Wrong repository or tenant scope: reject even if the payload is otherwise valid.
- Legacy unkeyed backups: accept only through an explicit, bounded compatibility policy and mark them for upgrade; production policy must not treat them as equivalent to authenticated current backups.

### 6.4 Secret lifecycle

Secret classification must be explicit in `ConfigurationSnapshot::secret_keys` or its formally versioned successor. Key-name heuristics are prohibited.

Before storage, each declared secret must be protected and bound to its logical configuration path so that ciphertext cannot be transplanted to another key without detection. During restore, authenticate the envelope before unprotecting values, then verify each secret's path binding.

Plaintext secrets must never enter:

- final or staging backup files;
- backup IDs, names, or metadata;
- list results or preview diffs;
- diagnostics, telemetry, audit messages, or exception text;
- temporary serialization buffers that are not explicitly owned and securely cleared.

Wipe temporary secret-bearing values on success and every failure path. Recursive cleanup must cover strings, arrays, objects, and moved-from temporaries where ownership is local. Document the limits of secure erasure: copies made by callers, allocators, operating-system paging, crash dumps, or third-party libraries may be outside this component's control. Do not claim guaranteed erasure of memory the repository does not own.

## 7. Safe enumeration and backup inspection

Listing must be bounded, deterministic, and resistant to hostile directory contents.

### 7.1 Filesystem inspection

For each candidate:

- inspect the opened file object, not only the path;
- require a regular file and reject directories, symbolic links, Windows reparse points, devices, sockets, and other unexpected object types;
- prevent traversal outside the configured repository root;
- enforce owner, ACL, and private-directory policy;
- use no-follow/open-relative primitives where available to reduce TOCTOU exposure;
- reject temporary, partial, unknown, and noncanonical names;
- cap the number of directory entries inspected per operation or use a bounded index strategy;
- cap file size before reading or allocating;
- handle filesystem iteration errors explicitly.

A directory path that was safe at construction time is not proof that each later opened file remains safe.

### 7.2 Verify before trust

The filename is only a candidate locator. It is not proof of validity, revision, timestamp, or authenticity.

Before returning a backup as restorable, validate envelope version, lengths, scope, digest, keyed authentication, payload format, and snapshot metadata. Do not infer trusted revision or timestamp solely from a filename. If a metadata-only index is introduced, it must itself be authenticated or revalidated against the backup object before restore.

### 7.3 Listing semantics

The list result must contain only safe metadata, such as ID, snapshot revision, creation time, format version, integrity state, and a bounded status code. It must never contain configuration values, decrypted secrets, raw MACs, or protected key material.

Ordering must be deterministic and documented. A recommended order is newest creation time first, with a stable BackupId tie-breaker. Revision is useful metadata but must not be treated as a timestamp or globally unique order key.

The API must define whether corrupt candidates are omitted, returned with an invalid status, or cause a whole-list failure. Whichever policy is selected, callers must not mistake an unreadable backup for a valid restore point, and diagnostics must preserve enough safe information for repair.

## 8. Restore preview contract

A restore is a two-phase operation: inspect and calculate first; commit only after the service revalidates authorization and state.

### 8.1 Preview inputs

Preview must consume:

- a strictly validated BackupId;
- a stable current Configuration snapshot;
- an optional set of selected canonical configuration paths;
- the repository/security scope;
- a caller/service context sufficient to bind the preview to the authorized operation without storing secrets.

The selected path list must be canonicalized, validated, bounded, deduplicated, and checked for conflicting parent/child selections according to the ConfigurationPath contract. Empty selection must have one documented meaning (normally full restore); it must never be ambiguously interpreted.

### 8.2 Preview calculation

The preview is a deterministic comparison of the current snapshot and the authenticated backup snapshot.

For each in-scope key it must distinguish:

- present in both with unchanged value;
- present in both with changed value;
- newly introduced by the backup;
- removed by the backup;
- excluded because it was not selected.

The comparison must include relevant path-scoped metadata, not only the values map. This includes secret classification and value-source provenance. Profile identity and snapshot-global metadata require explicit full-restore/selective-restore rules; a selective restore must not accidentally replace unrelated global metadata.

The preview must accurately represent deletions. Absence in the backup is a real operation when a selected key currently exists.

### 8.3 Secret-safe preview

If a key is secret in either the current or backup snapshot, its before/after values must be redacted. The preview may report existence, change status, type, or other explicitly approved non-sensitive metadata, but must not reveal the value, ciphertext, digest, or secret length if that could leak information.

A secret becoming non-secret or vice versa must be represented as a security-relevant metadata change and revalidated by the service's policy. Preview must never downgrade classification silently.

### 8.4 Preview token and state

The preview ID must be opaque and generated with sufficient unpredictability. It must not be a simple sequential counter exposed to callers.

The server-side pending preview must bind at least:

- exact BackupId and authenticated backup identity/digest;
- base configuration revision and, where revision alone is insufficient, a stable base-state fingerprint;
- selected canonical paths;
- preview creation time and expiration;
- repository/scope identity;
- authorization/policy context or a reference that forces the service to reauthorize at commit;
- a single-use state.

Pending previews must have explicit count and age limits. Expired entries must be purged deterministically. Eviction must securely clear owned secret-bearing data. An eviction or expiration makes a later commit return a typed expired/not-found result, never a partial restore.

## 9. Restore commit contract

### 9.1 Candidate construction only

Committing a preview in this repository must consume a valid preview and construct a new candidate `ConfigurationSnapshot`. It must not write the primary configuration file, mutate the active service state, emit events, invoke observers, or apply runtime settings.

The service then performs, in order:

1. Reauthorize the principal for the exact restore scope and selected keys.
2. Confirm the backup remains valid and the preview has not expired or been consumed.
3. Confirm the active revision/base fingerprint still matches the preview.
4. Validate the candidate against current schemas, cross-key constraints, profile rules, and migration policy.
5. Assign the next valid revision with overflow protection.
6. Persist through the canonical `ConfigurationStore` transaction.
7. Publish the committed snapshot only after durable persistence succeeds.
8. Emit redacted audit/change records and invoke observers outside internal locks.
9. Return a result that distinguishes persistence, publication, and application outcomes.

If any precondition fails, no active configuration change occurs. A stale preview is rejected; it is not silently rebased.

### 9.2 Single-use semantics

The preview must be consumed atomically with commit validation. Two threads or processes attempting to commit the same preview cannot both succeed.

If the service's persistence fails after the repository has consumed the preview, the contract must define whether a safe retry token can be issued or whether the caller must create a new preview. Do not restore a preview to a reusable state if its backup or base state may have changed.

### 9.3 Revision and overflow

The candidate revision must be derived from the current active revision using checked arithmetic. Overflow is a typed failure. The backup's historical revision is provenance; it must not become the new active revision because that would move the active configuration revision backwards.

### 9.4 Selective restore rules

Selective restore must preserve every unselected key and its metadata. For selected paths:

- if the backup contains the key, restore its value and associated path-scoped provenance/classification;
- if the backup omits the key, remove its value and associated path-scoped metadata;
- if the selected key is secret in either snapshot, enforce secret read/write/restore authorization and retain explicit classification semantics;
- if the selected path violates a current schema or policy, reject the candidate rather than silently dropping it.

Full restore may replace snapshot-global metadata only according to an explicit service-level contract. It must still receive a new active revision and pass current validation.

## 10. Retention and deletion

Retention is a repository policy, not an incidental loop over directory entries.

### 10.1 Policy inputs

The policy should support, where configured:

- maximum number of backups;
- maximum total repository bytes;
- maximum individual backup size;
- maximum age;
- minimum number of valid restore points to preserve;
- pinned/manual/legal-hold backups;
- protected newest successful backup;
- explicit exclusions for active restore operations.

The public constructor's retention-count parameter is only one policy dimension. It must not be treated as a complete enterprise retention policy.

### 10.2 Selection

Retention operates only on validated backup identities and trusted metadata. It must define a deterministic ordering and deletion plan before deleting anything.

It must never delete:

- the only valid recovery point when policy requires at least one;
- a pinned or protected backup;
- a backup currently held by an active restore/read operation;
- a backup that is not safely identified as belonging to this repository;
- a backup merely because a metadata read failed.

When the repository contains fewer valid backups than expected, retention must not interpret corruption as permission to delete more data.

### 10.3 Deletion and cleanup

Deletion must be coordinated with concurrent readers and writers. Use an explicit tombstone/retiring state or a platform-safe open-handle strategy so a backup cannot disappear between preview validation and use.

Delete only companion artifacts whose ownership and naming relationship have been verified. Errors removing a backup, lock, journal, or stale temporary file must be recorded individually. Do not overwrite the first error with a later cleanup result.

Deletion should be recoverable or idempotent. A crash during cleanup must leave enough information to complete cleanup on the next repository initialization without treating an incomplete tombstone as a valid backup.

### 10.4 Retention result

Backup publication and retention are separate outcomes. A newly published valid backup must not be destroyed solely because an unrelated old-backup deletion failed. The caller must be able to tell that creation succeeded while retention is pending/failed, and diagnostics must identify the safe backup IDs involved.

## 11. Concurrency and process coordination

Thread safety must be defined per public operation.

### 11.1 In-process synchronization

Protect pending-preview state, identity reservation, retention planning, and repository lifecycle with narrowly scoped synchronization. Never hold the repository mutex while:

- performing arbitrary callbacks;
- calling ConfigurationService;
- invoking user-provided code;
- waiting for long-running filesystem operations unless the lock's purpose and latency are explicitly justified.

Do not expose references or iterators into mutable internal maps. Avoid lock-order cycles with FileConfigurationStore and ConfigurationService.

### 11.2 Cross-process coordination

If multiple GPlatform processes can use the same repository directory, a process-local mutex is insufficient. Use a stable, private lock/coordination primitive with documented Windows and Android behavior. Lock files must not be deleted while another process may hold or open them.

Cross-process coordination must cover identity reservation, final publication, retention, and backup retirement. Lock acquisition needs bounded timeout/cancellation behavior and a typed busy/timeout result.

### 11.3 Read/write races

A reader must either open a stable immutable backup object or detect that the object changed/disappeared and fail safely. Retention must not remove a backup while an active restore operation still depends on it. Publication must be no-replace and atomic. Temporary filenames must be unique across processes, not just threads in one process.

## 12. Filesystem and platform security

The repository directory must be created/resolved by the Configuration platform-path layer and remain private to the intended user/application scope.

Required defenses:

- reject relative or ambiguous repository roots where the platform contract requires absolute paths;
- prevent traversal through symlink/reparse-point components;
- use owner-only permissions/ACLs;
- validate each opened file handle's object type, owner, and security attributes;
- use exclusive file creation and no-follow flags where supported;
- avoid path-check-then-open TOCTOU patterns;
- keep staging and final objects on the same filesystem when atomic rename is required;
- handle Windows sharing modes, reparse points, and file replacement semantics explicitly;
- handle Android app-private storage and scoped application identity explicitly;
- do not assume that `std::filesystem::rename` alone supplies all required durability or security properties.

Platform-specific code belongs in established platform abstractions. If a platform cannot provide a required guarantee, report the limitation and fail closed when that guarantee is mandatory.

## 13. Error model and observability

All public operations return typed `ConfigurationResult<T>` outcomes. Error codes should distinguish at least:

- invalid BackupId, path, selection, or policy;
- not found / expired preview / consumed preview;
- I/O, disk-full, flush, rename, or directory-sync failure;
- corrupt or truncated envelope;
- unsupported backup/snapshot format;
- digest mismatch or authentication failure;
- unavailable/invalid key or secret-protection failure;
- unsafe filesystem object or permission violation;
- scope/tenant mismatch;
- stale revision/base conflict;
- retention/cleanup failure;
- lock timeout or concurrent-operation conflict;
- resource-limit violation.

Diagnostics should include a correlation/operation ID, safe BackupId, operation phase, platform error category, and whether publication occurred. They must not include secrets, plaintext payloads, cryptographic keys, authentication tags, or unredacted configuration values.

The component should expose counters/timings for create, verify, list, preview, commit-candidate, retention, and cleanup. Metrics must be bounded-cardinality and must not label by arbitrary configuration key or secret value.

A failure in logging must not corrupt repository state. Conversely, a required audit record must be coordinated by ConfigurationService and cannot be replaced by a best-effort debug log in this class.

## 14. Resource limits and denial-of-service resistance

Before allocating or decoding untrusted data, enforce configurable hard limits for:

- number of directory entries scanned;
- number of backups returned;
- maximum backup file size;
- maximum envelope metadata size;
- maximum payload size;
- maximum number of configuration keys;
- maximum nesting depth and collection length;
- maximum selected keys per preview;
- maximum pending previews and preview lifetime;
- maximum concurrent verification/decryption operations;
- maximum retention work per invocation.

Use checked arithmetic for all lengths, offsets, counts, and revision increments. Avoid loading every backup payload into memory merely to list its metadata when an authenticated index or bounded metadata reader can safely satisfy the contract.

Cancellation and timeouts must leave no published partial object and must clean only resources owned by the cancelled operation.

## 15. Compatibility and format evolution

The backup envelope and snapshot payload have independent version identities. Both must be checked.

- Maintain one canonical current writer.
- Keep a bounded set of documented compatibility readers.
- Reject unknown mandatory fields and unsupported major versions.
- Preserve or explicitly migrate safe optional metadata according to version rules.
- Never silently drop secret classification, provenance, profile identity, or integrity metadata.
- Do not rewrite the only copy of a legacy backup in place.
- Validate old backups before migration and publish a new verified representation.
- Record migration provenance without exposing secret values.
- Keep fixture files for every supported historical envelope/snapshot version.
- Retire legacy readers only through an explicit compatibility policy and test update.

Authentication-key rotation must allow only explicitly supported historical keys and must not silently downgrade authentication. The key identifier is metadata, not the key itself.

## 16. Lifecycle and shutdown

The repository must define construction, operation, and destruction semantics.

- Construction validates immutable configuration and does not perform hidden destructive cleanup.
- Initialization/recovery of repository metadata is explicit or safely idempotent.
- Destruction prevents new operations, waits for or cancels in-flight work according to contract, and securely clears owned pending preview data.
- No asynchronous task may outlive the repository or its providers.
- Shared protector/authenticator objects must remain alive for the duration of every operation using them.
- Shutdown during create, verify, preview, commit, or retention must not publish partial state or free resources still in use.
- Repeated initialization and shutdown behavior must be documented and tested.

## 17. Public API semantics

The public header currently establishes these conceptual operations; their final contract must remain explicit:

| Operation | Required observable behavior |
|---|---|
| Constructor | Bind a repository root, retention policy, secret protector, and authenticator with explicit lifetime and policy semantics. |
| `SupportsAuthenticatedIntegrity()` | Report usable authenticated-integrity capability, not merely a non-null pointer or stale initialization flag. |
| `CreateSnapshot(snapshot)` | Publish one immutable backup or return a typed outcome that states whether publication occurred. |
| `ListSnapshots()` | Return deterministic, safe metadata for valid/recognized candidates without exposing values. |
| `PreviewRestore(id, current, selectedKeys)` | Verify the backup, calculate a redacted diff, and create a bounded, expiring preview bound to the base state. |
| `CommitRestore(previewId, current)` | Atomically consume a valid preview and return a candidate snapshot with a new revision; never persist it directly. |
| `ApplyRetention()` | Execute a deterministic, concurrency-safe deletion plan and report every relevant failure. |

Any API extension must preserve clear separation between repository candidate construction and service-owned persistence/publication. Avoid adding convenience methods that bypass authorization, validation, audit, or transaction boundaries.

## 18. Required test strategy

A test source existing in the tree is not evidence that it was built or run. A CMake target is not evidence of a passing test. The following matrix defines the required behavioral proof.

### 18.1 Unit and contract tests

- deterministic envelope metadata and byte-length encoding;
- valid and invalid BackupId grammar, including traversal and alternate separators;
- unique ID generation under high concurrency and simulated collisions;
- snapshot immutability during create;
- full snapshot round-trip with types, revision, format version, profile, value sources, and secret metadata;
- secret values protected before persistence and redacted in all metadata/preview/error surfaces;
- malformed, truncated, oversized, duplicate-field, unknown-version, and trailing-byte rejection;
- digest and MAC tampering, metadata substitution, wrong scope, and wrong key rejection;
- preview diff for additions, modifications, deletions, and unchanged values;
- selective restore preserving every unselected value and metadata field;
- selected secret and secret-classification transition behavior;
- stale base revision/fingerprint rejection;
- preview expiration, capacity eviction, and single-use consumption;
- revision overflow and duplicate commit behavior;
- deterministic listing and retention ordering.

### 18.2 Integration tests

- ConfigurationService authorization before list/create/preview/restore;
- tenant and organization isolation;
- service audit records for allowed and denied operations;
- backup-before-save ordering and failure recovery between backup and primary save;
- restore candidate schema validation before persistence;
- restore persistence through the canonical ConfigurationStore;
- no active snapshot publication when persistence fails;
- observers/events invoked only after durable commit and outside locks;
- installed-package consumer can use only the supported public API.

### 18.3 Concurrency tests

- parallel create operations with identity collision injection;
- concurrent list/create/retention;
- simultaneous preview and retention;
- two commits for one preview;
- parallel preview creation and capacity eviction;
- cross-process lock acquisition, timeout, and release;
- reader behavior while a backup is being retired;
- shutdown while operations are active;
- ThreadSanitizer or equivalent where the toolchain supports it.

### 18.4 Failure-recovery and durability tests

Inject failure after every boundary:

1. directory validation;
2. ID reservation;
3. secret protection;
4. serialization;
5. staging-file creation;
6. partial write;
7. file flush;
8. staging verification;
9. atomic publication;
10. directory metadata flush;
11. post-publication verification;
12. retention planning;
13. each individual deletion;
14. preview persistence/registration;
15. preview consumption;
16. candidate construction;
17. service primary save;
18. observer/event publication.

Terminate the process at selected boundaries and restart. Verify that every visible backup is either complete and valid or explicitly rejected, that previously valid backups remain available, and that stale temporary/tombstone state is safely reconciled.

Simulate disk full, permission changes, locked files, corrupt sectors/bytes, missing keys, interrupted writes, clock rollback, timestamp collisions, and concurrent process exit.

### 18.5 Security tests

- symlink and reparse-point traversal;
- path replacement between validation and open;
- malicious directory entries and hard-link scenarios where relevant;
- cross-tenant backup substitution;
- secret ciphertext moved to another logical key;
- secret plaintext scanning of final files, staging files, logs, errors, and preview results;
- malicious lengths/depth/counts and decompression/resource bombs if compression is introduced;
- replay of an old but valid authenticated backup and the documented anti-rollback policy;
- unauthorized create/list/preview/restore/delete attempts;
- timing-safe authentication comparison through the shared authenticator contract.

### 18.6 Stress and endurance

- thousands of create/list/preview/commit cycles within configured limits;
- large but permitted snapshots;
- repeated retention under concurrent reads;
- bounded memory use during list and verification;
- no unbounded pending-preview growth;
- recovery after repeated interrupted operations;
- repository performance under many historical files.

### 18.7 Test evidence reporting

For every run, report exact command, platform, compiler/toolchain, configuration, exit code, and relevant test summary. Distinguish source inspection, static checks, compilation, unit execution, integration execution, concurrency/stress execution, security execution, and device/platform verification. Do not infer one category from another.

## 19. Build, packaging, and integration requirements

- Keep this implementation in the owning Configuration target.
- Keep the public header installed and the implementation private.
- Ensure the module's CMake target includes the source and all required platform/security dependencies.
- Keep tests registered with CTest and classified in the Configuration test matrix.
- Do not introduce a second backup library or duplicate source-of-truth.
- Ensure Windows and Android compile against their real platform protection/path implementations.
- Unsupported platforms must be reported as unsupported rather than accidentally compiling against incomplete stubs.
- The installed-package consumer must be able to link the public Configuration target without relying on private source-tree paths.

## 20. Non-goals

This translation unit must not become:

- a general database or arbitrary object archive;
- a cloud backup/synchronization client;
- a distributed replication protocol;
- a profile manager or settings UI;
- an authorization or identity system;
- a schema engine or defaults registry;
- a second primary persistence engine;
- a cryptographic implementation library;
- a runtime apply engine;
- an event bus or audit database.

Those responsibilities belong to their designated systems and are composed through stable contracts.

## 21. Completion criteria

The repository contract is complete only when all of the following are true and supported by evidence:

1. A versioned, immutable, canonical backup format exists.
2. Backup creation is atomic, durable under a documented platform contract, and collision-safe.
3. Integrity, authentication, scope binding, and secret confidentiality are enforced without silent downgrade.
4. Enumeration verifies actual filesystem objects and bounds resource use.
5. Full and selective restore previews are deterministic and redact secrets.
6. Preview state is opaque, bounded, expiring, single-use, and bound to the exact base state.
7. Restore candidate construction is separated from service authorization, validation, persistence, audit, and publication.
8. Retention is deterministic, concurrency-safe, pin-aware, and reports partial failures.
9. Thread and cross-process behavior is defined and tested.
10. Crash/failure injection covers every publication and restore boundary.
11. Active tests prove security, integration, concurrency, stress, and recovery properties on supported platforms.
12. CMake, package installation, public headers, and test inventory remain consistent.
13. Operational diagnostics expose safe, actionable outcomes without disclosing values or secrets.
14. Every claimed platform guarantee has platform-specific execution evidence.

No single create/list/restore happy-path test is sufficient proof of this contract.

## 22. Repository inspection baseline and evidence boundary

The documentation change is based on a fresh inspection of the remote `main` tree at commit:

`2294a528f4a6b3de99dc179e78e267e37282a19c`

The recursive tree contained 2,891 tracked paths and was not truncated. The Configuration subtree contained 217 tracked paths. The target implementation, its public header and header contract, the Configuration module README and CMake target, the backup repository test source and test registration, the Configuration test matrix, the file-store contract, recovery entry points, snapshot/secret contracts, platform path and authenticator implementations, repository engineering rules, and all four workflow definitions were inspected for this task.

This was a focused architecture review of the target and its direct contracts. It was **not** a fresh line-by-line reading of all 2,891 files in the entire repository. No claim of whole-repository exhaustive reading is made.

The inspected active backup-repository test source exercises a small set of scenarios: creating three snapshots, count-based retention, listing the two retained revisions, selective and full restore candidate construction, redaction in a secret preview, stale-revision rejection, and a ConfigurationService restore path. Its test protector is a test double and is not production cryptography. The test source and CMake registration establish that a test target is defined; they do not establish that the target was built or executed in this task.

The source currently includes the target in the Configuration CMake library. This document does not assert that every normative behavior above is implemented by the current source.

## 23. Change discipline

Any future implementation change must:

1. preserve the ownership and dependency boundaries in this document;
2. update the public API contract when observable semantics change;
3. update envelope/snapshot compatibility fixtures before changing formats;
4. add failure injection for every new persistence boundary;
5. prove secret non-disclosure across disk, memory ownership, diagnostics, and previews;
6. prove thread and process coordination for shared-directory behavior;
7. update the active test matrix and CMake registration in the same change;
8. record actual commands and results without claiming tests that were not run.

**The source code is the implementation authority. This README is the normative target contract, not proof of implementation or verification.**
