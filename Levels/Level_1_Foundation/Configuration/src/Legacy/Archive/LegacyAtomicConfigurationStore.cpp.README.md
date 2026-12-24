# LegacyAtomicConfigurationStore.cpp — Architectural README

> **Status:** Archived historical implementation.  
> **Canonical source:** `src/Legacy/Archive/LegacyAtomicConfigurationStore.cpp`  
> **Document type:** Target-state contract and maintenance specification.  
> **Important:** This document describes the behavior and engineering guarantees that a production-grade atomic configuration persistence system must provide. It is not a claim that this archived implementation currently provides all of them, and it does not authorize reactivating the archived source in the modern build.

## 1. Purpose and architectural identity

`LegacyAtomicConfigurationStore.cpp` is a historical implementation of the former `GPlatform::Core::AtomicConfigurationStore` persistence boundary. Its intended responsibility was to persist a complete configuration generation, retain a recoverable previous generation, validate stored bytes, and recover from an interrupted or damaged primary file.

The enduring architectural responsibility is **durable, atomic, recoverable configuration persistence**. That responsibility belongs to the modern Configuration module's active persistence architecture, not to a second legacy store.

The archived source is useful for:
- understanding the historical `GPLATFORM_ATOMIC_V1` envelope;
- documenting compatibility expectations for old key/value configuration files;
- preserving the rationale for same-directory temporary files and generation backups;
- tracing the evolution from the former `GPlatform::Core` API to the current `GPlatform::Configuration` API.

It must not become a parallel persistence implementation.

## 2. Repository status and source-of-truth boundaries

The modern module is built from `src/Persistence/FileConfigurationStore.cpp`, together with the current serializer, integrity, authenticator, recovery, backup repository, secret-protection, and service components.

The module's `CMakeLists.txt` does **not** compile this archived source. The archived persistence test under `Tests/Legacy/Archive` is also excluded from modern test targets. The repository's `Documentation/LEGACY_COMPATIBILITY.md` and `Tests/TEST_MATRIX.md` explicitly classify archived C++ implementations and tests as historical reference material.

Consequently:

1. The modern public API under `include/GPlatform/Configuration` is authoritative.
2. The active `ConfigurationStore` abstraction and `CreateFileConfigurationStore` factory are the persistence integration points.
3. The modern file store is the only file-persistence implementation that product code should instantiate.
4. The archived class and its old headers under `GPlatform/Core` are not a supported modern API.
5. Historical file-format compatibility is a data compatibility promise implemented by the modern deserializer/store; it is not a promise to compile or execute the historical C++ implementation.
6. No application, plugin, runtime subsystem, or level may include this archived implementation to bypass the modern service boundary.

Do not move this file back into an active target merely to reuse an algorithm. Port the required behavior into the modern abstractions, add active tests, and update the compatibility contract and test matrix in the same change.

## 3. Responsibilities a production persistence system must satisfy

The system that owns this responsibility must provide all of the following, through the current Configuration contracts:

- **Snapshot persistence:** store a complete, internally consistent configuration snapshot rather than a sequence of independently visible key updates.
- **Deterministic serialization:** stable ordering and canonical encoding so equivalent snapshots have reproducible serialized representations.
- **Format identification:** an explicit, versioned envelope that can be parsed without guessing whether bytes are legacy data, a supported modern format, or a damaged modern envelope.
- **Integrity verification:** detect truncation, accidental corruption, malformed framing, and incomplete writes before publishing a snapshot.
- **Authenticity where required:** use a keyed authenticator or equivalent trust mechanism when the threat model includes an attacker capable of rewriting both payload and digest. An unkeyed checksum or hash is not authentication.
- **Secret protection:** encrypt secret values using the platform secret-protection provider, never silently fall back to plaintext, and never expose plaintext in diagnostics, audit events, or error messages.
- **Atomic publication:** construct and validate a complete new generation before it becomes the visible primary generation.
- **Durability:** flush file contents and the relevant directory/metadata operations to the degree promised by the supported filesystem and platform.
- **Recovery:** evaluate candidate generations, reject invalid candidates, select a valid generation deterministically, and report the reason for the decision.
- **Concurrency safety:** coordinate writers across threads and processes that target the same storage identity.
- **Crash consistency:** recover correctly when termination occurs at every persistence stage, including during temporary creation, write, flush, backup publication, replacement, and directory flush.
- **Access control:** validate the storage directory, file ownership, file type, link/reparse-point status, and restrictive permissions before reading or writing.
- **Bounded resource use:** enforce file-size, entry-count, key/value-size, nesting, and parser limits before allocating unbounded memory.
- **Observable outcomes:** return typed errors and structured reports rather than ambiguous booleans or success-shaped partial states.

A successful save means the complete new generation has crossed the documented commit point. It must never mean merely that a temporary file was opened or that some bytes were written.

## 4. Required save transaction

The modern persistence implementation should treat save as a transaction with an explicit commit protocol.

### 4.1 Prepare

1. Obtain a stable snapshot and its revision from the Configuration service boundary.
2. Validate the snapshot against the active schema and all applicable invariants.
3. Reject invalid paths, unsupported format versions, oversized data, invalid value encodings, and unauthorized operations before changing persistent state.
4. Serialize the complete snapshot deterministically.
5. Protect secret values using the configured platform protector. A protection failure aborts the save; plaintext must never be persisted as a fallback.
6. Build the complete versioned envelope, including format/version metadata, snapshot revision, payload length or framing, and integrity/authentication metadata as required by the active format.
7. Allocate a unique temporary file in the same trusted storage directory as the destination. Use exclusive creation and restrictive permissions from the instant the file is created.

### 4.2 Stage and verify

1. Write all bytes using a loop that handles short writes and retryable interruptions.
2. Treat zero-byte progress, write errors, flush errors, close errors, and verification errors as failures.
3. Flush the temporary file to stable storage according to the platform contract.
4. Re-open or otherwise independently verify the staged generation: framing, size, integrity/authentication, version, schema compatibility, and secret-envelope structure.
5. Never publish a staged file that has not passed complete verification.

### 4.3 Preserve the previous generation

Before replacing a valid primary, preserve the previous committed generation using the modern backup/recovery policy. The backup must itself be complete, verified, protected, access-restricted, and durably published before it is considered available.

Backup policy must define:
- whether backups are rolling, versioned, or both;
- retention count, age, and storage limits;
- behavior when backup creation fails;
- how stale temporary and backup files are identified and cleaned;
- whether backup metadata is authenticated and bound to the snapshot revision;
- how recovery distinguishes an older valid generation from a newer but invalid one.

A failed backup must not silently destroy the only known-good generation. The system must follow one explicit policy: abort before primary replacement, or proceed only where a separately documented durability policy proves that doing so is safe.

### 4.4 Commit and post-commit

1. Atomically replace the primary using a platform primitive with documented same-volume semantics.
2. Flush the containing directory or equivalent metadata boundary where supported and required by the durability contract.
3. Re-validate the committed primary and record its revision/generation.
4. Report success only after the commit point and required durability steps complete.
5. Clean up temporary artifacts without deleting the committed primary or the only recoverable backup.
6. Return a structured save report containing the committed revision, primary identity, backup outcome, and any non-fatal cleanup warning.

The implementation must define precisely whether a failure after atomic replacement but before directory durability is reported as committed, uncertain, or failed. It must not misreport an uncertain commit as a clean rollback.

## 5. Required load and recovery transaction

Loading must be non-destructive until a candidate has passed all validation.

1. Inspect the primary path safely without following symbolic links or Windows reparse points.
2. Enforce configured file-size and parser limits before reading the full payload.
3. Identify the envelope explicitly. A damaged modern header must never be reinterpreted as an old plaintext configuration file.
4. Decode and verify the candidate's framing, version, integrity/authentication, payload, secret envelopes, and schema.
5. Construct the candidate snapshot separately from the currently published in-memory state.
6. Publish the candidate to the service only after the entire candidate succeeds.
7. If primary validation fails, inspect eligible backups in the documented deterministic order.
8. Record every candidate's identity, revision, acceptance/rejection status, typed error, and selection reason in the recovery report.
9. Restore the primary only through the same safe staged-and-atomic commit protocol. Loading a backup successfully and repairing the primary are distinct outcomes.
10. If no candidate is valid, preserve all evidence and return a precise recovery failure. Do not silently replace data with defaults or an empty configuration.

The recovery decision must be deterministic. Candidate selection must use authenticated metadata and explicit revision/generation rules; filesystem enumeration order or filename lexicographic order alone is not sufficient.

## 6. Versioning and compatibility

The persistence format must have an explicit evolution policy.

- Each persisted snapshot must identify its format version independently of the application binary version.
- The snapshot revision must be persisted and validated; it must not be inferred from file modification time.
- Readers must distinguish supported old formats, supported current formats, unsupported future formats, and malformed/corrupt data.
- Migration must operate on an isolated candidate, validate each migration step, and preserve a recoverable source generation.
- Migration must be idempotent or otherwise guarded against accidental repeated application.
- A newer unsupported format must be rejected without destructive downgrade.
- Format upgrades must happen through the modern serializer/deserializer and store, not by invoking this archived class.
- Compatibility tests must exercise old bytes through the modern public API.

The historical `GPLATFORM_ATOMIC_V1` header is a compatibility identifier only. Its FNV-1a 64-bit checksum detects accidental changes but is not cryptographically secure and does not authenticate the writer. It must never be represented as equivalent to the modern integrity/authentication contract.

## 7. Secret handling and privacy

The persistence boundary is trusted internal infrastructure. A store may need to materialize protected values for the service to validate and publish them, but it must never become a general-purpose secret-reading API for plugins or untrusted consumers.

Required controls:
- use the platform-backed `ConfigurationSecretProtector` contract;
- bind secret protection to the intended platform/user security context;
- fail closed when a protector is unavailable, misconfigured, or unable to decrypt;
- never downgrade an encrypted value to plaintext;
- prevent secret values from entering logs, error strings, crash diagnostics, audit records, filenames, or telemetry;
- redact secret-bearing fields in recovery and backup previews;
- minimize plaintext lifetime and clear owned temporary buffers where the platform and language permit;
- avoid unnecessary copies during serialization, deserialization, migration, backup, and recovery;
- make secret classification explicit in schema metadata rather than relying solely on key-name heuristics;
- ensure backup, temporary, lock, and primary files inherit the same restrictive access policy.

A checksum does not provide confidentiality. Encryption does not by itself provide whole-snapshot authenticity. These are separate controls and must be documented separately.

## 8. Concurrency and isolation

The required concurrency contract covers both threads and independent processes.

- Serialize conflicting writes to the same canonical storage identity.
- Use a cross-process lock or an equivalent OS-coordinated transaction primitive; a process-local mutex is not sufficient.
- Canonicalize and validate the storage identity before lock acquisition to avoid aliases that bypass coordination.
- Define lock acquisition timeout, cancellation, ownership, stale-lock behavior, and failure reporting.
- Use unique temporary names with exclusive creation; uniqueness must not depend on timestamps alone.
- Prevent lost updates using snapshot revisions or compare-and-swap semantics.
- Define how a writer detects that the on-disk generation changed after its snapshot was read.
- Keep locks scoped to the transaction and release them on every success, error, and exception path.
- Ensure readers see either the prior committed generation or the new committed generation, never a partially written mixture.

Concurrency tests must use multiple threads and multiple processes contending for the same file and must verify monotonic revisions, absence of torn snapshots, backup consistency, and bounded lock behavior.

## 9. Filesystem and platform security

The storage root must be a dedicated private directory, not an arbitrary user-controlled path.

Before operating on a path, the implementation must validate:
- directory and file type;
- ownership by the expected principal;
- restrictive permissions/ACLs;
- absence of symbolic-link, hard-link, junction, and reparse-point escapes as applicable;
- canonical containment within the configured storage root;
- safe creation of temporary, lock, primary, and backup files;
- resistance to time-of-check/time-of-use races by using handle-based checks where the platform supports them.

Windows and Android are the explicitly supported Phase 1 targets in the module build contract. Platform-specific durability, path, locking, and secret-protection behavior must be implemented and tested on each supported target. Do not claim Linux or macOS support unless the module's platform policy, implementation, and tests are changed together.

## 10. Error model and diagnostics

The modern implementation must expose typed `ConfigurationResult` failures and structured recovery/save reports. Errors should identify the failed stage and safe corrective action without exposing secret material.

At minimum, distinguish:
- invalid or unsafe path;
- access denied / ownership mismatch;
- lock acquisition or conflict;
- unsupported format version;
- malformed envelope;
- size limit exceeded;
- integrity failure;
- authentication failure;
- schema validation failure;
- secret protection/decryption failure;
- temporary creation/write/flush/verification failure;
- backup creation/publication failure;
- atomic replacement failure;
- directory durability uncertainty;
- recovery candidate rejection;
- no valid generation;
- cleanup failure after commit.

Diagnostics must preserve the primary failure while attaching cleanup and rollback failures as secondary details. A helper that clears the entire issue collection while adding one issue can erase earlier, more useful causes; error aggregation must be deliberate and stable.

## 11. Observability and operational reporting

The persistence subsystem should emit value-free structured events and metrics for:
- load/save/recovery start and completion;
- selected candidate and revision;
- backup creation, retention, and restoration;
- migration and format upgrade;
- lock wait and contention;
- integrity/authentication rejection;
- stage latency and I/O failure;
- cleanup warnings and recovery-required states.

Events must include correlation identifiers and stable error codes, but never raw values or secret-bearing serialized payloads. Metrics should make it possible to detect repeated recovery, corruption, excessive lock contention, backup growth, and slow durable writes.

## 12. Required test strategy

Tests for the modern persistence contract must be active tests against the current `GPlatform::Configuration` API. The historical archived test is not evidence that the modern implementation passes these cases.

### Unit and format tests
- deterministic serialization of equivalent snapshots;
- envelope parsing and strict version discrimination;
- valid and invalid integrity/authentication metadata;
- truncated, oversized, malformed, and trailing-byte payloads;
- snapshot revision persistence and validation;
- schema failure without state publication;
- legacy format reads through the modern deserializer;
- unsupported future-version rejection without mutation.

### Persistence and recovery tests
- first save, replacement save, and verified backup creation;
- corrupt/missing primary with valid backup;
- corrupt primary and corrupt backup;
- restore failure while retaining the valid backup;
- backup failure before primary commit;
- migration failure with original bytes preserved;
- temporary-file cleanup and orphan handling;
- primary/backup permission enforcement;
- recovery report candidate ordering and rejection reasons.

### Failure-injection tests
Inject failure at every exposed persistence stage, including temporary creation, partial write, file flush, backup copy, backup flush, backup publication, backup directory flush, primary replacement, and primary directory flush.

For each injected failure, assert:
- which generation is committed;
- whether the prior generation remains readable;
- whether a backup is valid;
- whether the result is failed or commit-uncertain;
- whether in-memory state changed;
- whether temporary artifacts were cleaned or safely retained;
- whether diagnostics preserve the root cause.

### Concurrency and process tests
- simultaneous saves from multiple threads;
- simultaneous saves from independent processes;
- readers during repeated commits;
- stale revision / lost-update rejection;
- lock timeout and process termination while holding a lock;
- restart and recovery after termination at every commit stage.

### Security tests
- symlink/reparse-point and path-escape rejection;
- foreign ownership and permissive ACL/mode rejection;
- plaintext-secret persistence rejection;
- secret encryption/decryption failures;
- no plaintext in files, backups, temporary files, logs, reports, or audit events;
- tamper detection and authentication failure;
- malformed secret envelopes;
- bounded allocation against hostile input.

### Integration and package tests
- service-to-store wiring through `CreateFileConfigurationStore`;
- current serializer/deserializer and schema integration;
- backup repository and recovery coordinator integration;
- Windows and Android platform implementations;
- installed-package consumer build and runtime smoke test;
- test registration and source classification in `Tests/TEST_MATRIX.md`.

A test is evidence only when it is compiled, executed, and its result is recorded. A source file existing in the repository, a CMake configure step, or a static source-contract check is not proof of runtime behavior.

## 13. Performance and resource limits

The implementation must define and enforce maximum persisted bytes, number of settings, key/value sizes, backup count, total backup storage, and recovery scan work. It should avoid repeated full-snapshot copies and unnecessary serialization passes.

Performance optimizations must preserve:
- atomicity;
- durability guarantees;
- revision consistency;
- integrity/authentication;
- secret isolation;
- deterministic recovery.

Benchmarks should measure serialization, encryption, durable write, lock wait, backup publication, and recovery independently. Do not weaken flush or verification behavior solely to improve benchmark numbers.

## 14. Dependency and integration boundaries

The persistence layer may depend on the modern serialization, integrity/authentication, secret-protection, platform-path, and filesystem primitives. It must not depend on higher-level UI, project, editor, runtime, audio, video, or automation modules.

Higher-level GPlatform systems must consume configuration through the modern Configuration service and its public contracts. They must not:
- open configuration files directly;
- parse the legacy key/value format independently;
- depend on `.bak` naming conventions;
- call the archived `AtomicConfigurationStore`;
- bypass authorization to retrieve plaintext secrets;
- treat a successful low-level file write as a successful configuration apply.

The service owns policy, schema validation, authorization, revision management, and publication. The store owns durable persistence and safe recovery of serialized snapshots. These responsibilities must remain separated.

## 15. Relationship to adjacent module components

| Component | Required relationship |
|---|---|
| `ConfigurationStore` | Modern persistence abstraction; sole store boundary used by the service. |
| `FileConfigurationStore.cpp` | Active file-backed implementation; owns platform-safe file transactions. |
| `ConfigurationSerializer` / `ConfigurationDeserializer` | Canonical encoding, decoding, version recognition, and migration compatibility. |
| `ConfigurationIntegrity` | Corruption detection; not a substitute for keyed authenticity. |
| `ConfigurationAuthenticator` | Authenticated snapshot metadata/payload where the configured threat model requires it. |
| `ConfigurationSecretProtector` | Platform-specific secret encryption and decryption. |
| `ConfigurationRecovery` | Candidate evaluation, deterministic selection, and recovery reporting. |
| `ConfigurationBackupRepository` | Versioned backup retention, listing, preview, and controlled restore. |
| `ConfigurationService` | Authorization, schema, revision, transaction, and publication boundary. |
| `ConfigurationDiagnostics` | Value-free diagnostics and operational visibility. |
| `Tests/TEST_MATRIX.md` | Authoritative active-versus-archived test classification. |

This table describes responsibility boundaries, not a claim that every listed component calls this archived source.

## 16. Historical implementation observations (not target guarantees)

The archived source currently contains a Windows-specific implementation using the former `GPlatform::Core` API. Its observable historical design includes:
- a process-global mutex around save/load/restore;
- a `GPLATFORM_ATOMIC_V1` envelope with an FNV-1a 64-bit checksum;
- a unique sibling temporary filename using process ID, tick count, and an in-process sequence;
- `WriteFile` followed by `FlushFileBuffers`;
- `MoveFileExW` with replace-existing and write-through flags;
- a rolling `.bak` generation;
- DPAPI-oriented secret handling and post-write private-permission enforcement;
- fallback from an invalid primary to a checksum-verified backup;
- acceptance of older plain key/value files through the legacy parser.

These are observations of the archived source, not proof of a complete modern durability or security contract. In particular, the FNV checksum is not cryptographic authentication, a process-local mutex does not coordinate independent processes, and historical test sources are excluded from the modern test suite. The modern implementation must be evaluated against its own active code, contracts, and executed tests.

## 17. Maintenance and change policy

Any future work touching this responsibility must follow these rules:

1. Change the modern implementation and public contracts, not this archive, unless the change is strictly correcting historical documentation.
2. Do not add this source or its archived tests to active CMake targets.
3. Add or update active tests before claiming a behavior is supported.
4. Update the format compatibility document when accepted historical bytes or migration behavior changes.
5. Update the test matrix in the same commit as any test classification change.
6. Preserve backward readability where promised, but never weaken validation to accept malformed data.
7. Document any platform-specific durability limitation explicitly.
8. Do not claim crash consistency, cross-process safety, tamper resistance, or secret confidentiality without corresponding implementation and tests.
9. Keep the archived source compilable only if there is a deliberate archival-maintenance reason; it is not a supported product target.
10. If the historical source is eventually deleted, preserve the relevant compatibility knowledge and tests in the modern module before removal.

## 18. Acceptance criteria for the enduring persistence capability

The modern Configuration persistence capability is production-ready only when:
- a complete snapshot is validated before any visible commit;
- every committed snapshot has a persisted revision and explicit format identity;
- secrets are protected and never silently downgraded to plaintext;
- primary and backup generations are independently verifiable;
- atomic replacement and durability semantics are documented per platform;
- thread and process contention cannot produce torn or silently lost updates;
- every crash/failure injection point has a deterministic, tested outcome;
- recovery chooses a valid generation deterministically and explains the choice;
- unsupported newer formats are preserved and rejected safely;
- filesystem path and permission attacks are rejected;
- errors and telemetry are typed, structured, and value-free;
- all active tests use the modern API and are registered in CTest;
- Windows and Android behavior is validated on the corresponding supported environments;
- no product code depends on the archived class.

## 19. Scope and evidence note

This README was prepared from a fresh inspection of the current `main` snapshot, including the target source, its archived sibling sources, the modern file-store implementation, relevant public store/integrity contracts, module CMake configuration, legacy compatibility documentation, and the persistence/recovery test classifications and representative tests.

It is intentionally scoped to the target file and its direct Configuration-module dependencies. It does **not** claim that every file in the entire GPlatform repository was opened and reread, nor that a Windows/Android build, CTest run, crash-injection suite, or device test was executed during this documentation change.

---

**Architectural rule:** preserve the knowledge in this archive; preserve the behavior in the modern Configuration implementation. There must be one authoritative persistence path, one public service boundary, and test evidence that matches the guarantees actually claimed.
