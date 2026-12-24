# LegacyAtomicConfigurationPersistenceTests — Archive Contract and Modern Verification Specification

## 1. Purpose

This document defines the engineering role and the required behavioral contract of the archived source file:

`LegacyAtomicConfigurationPersistenceTests.cpp`

It describes the behavior that a trustworthy atomic-configuration-persistence test suite must establish. It is a normative specification, not a report that every listed capability is currently implemented or proven.

The source is retained as historical regression evidence for the former `GPlatform::Core` configuration facade. It is not a current public-API test, is not a product acceptance test, and must not be treated as evidence that the modern Configuration module passes the same scenarios.

## 2. Architectural ownership

The current owner is **Level 1 — Configuration**, through the `GPlatform::Configuration` contract.

The modern persistence responsibilities are separated:

- `FileConfigurationStore`: durable serialization, validation, integrity checks, private file handling, atomic publication, and loading.
- `ConfigurationService`: coordinated service lifecycle, schema validation, revision-aware commits, persistence integration, and publication of accepted snapshots.
- `ConfigurationRecovery`: selection and validation of recoverable candidates according to the current recovery contract.
- `ConfigurationBackupRepository`: versioned historical snapshots, retention, restore preview, and revision-bound restore preparation.
- `ConfigurationSerializer` / deserializer: deterministic typed representation and format compatibility.
- `ConfigurationAuthenticator`: keyed authenticity when configured; an unkeyed checksum alone detects accidental corruption but does not authenticate an adversarially modified file.
- `ConfigurationSecretProtector`: protection of values explicitly classified as secrets; persistence tests must never use plaintext secret fixtures as successful secure-storage cases.

The legacy source must remain excluded from modern build targets. Do not restore the removed `GPlatform::Core` facade, add compatibility headers, or link this source merely to make it compile. New or changed product behavior belongs in tests using `GPlatform::Configuration` and its current public contracts.

## 3. Required outcome

A correct persistence system must provide a clear commit boundary:

1. A candidate snapshot is fully prepared and validated before it can replace the committed generation.
2. Bytes are written to a unique temporary sibling on the same filesystem as the destination.
3. The temporary file is completely written, flushed, closed, and validated before publication.
4. The previous committed generation remains recoverable until the new generation has been durably published.
5. Publication uses the platform's atomic replacement/rename primitive with explicitly documented semantics.
6. Required file and directory metadata are flushed where the platform supports it and where the durability contract requires it.
7. Temporary artifacts are cleaned up on ordinary failures; crash leftovers are safely identified and handled on the next recovery.
8. A load returns only a complete, validated generation. It never exposes a partially written candidate.
9. Every failure is observable through a stable error/result contract without leaking secret values or sensitive filesystem details.
10. Concurrent writers cannot silently overwrite a newer committed revision or corrupt one another's files.

Atomic visibility and power-loss durability are distinct guarantees. Tests must identify which guarantee each assertion proves; a successful rename alone must not be described as proof of durable storage after sudden power loss.

## 4. Normative test scenarios

### 4.1 First save and replacement

- Saving into a new destination creates exactly one valid primary generation.
- A first save does not invent a previous-generation backup.
- Replacing an existing destination preserves the last committed generation according to the backup/recovery policy.
- The new primary can be loaded and is byte/semantically equivalent to the committed typed snapshot.
- Metadata such as format version, revision, schema/provenance metadata, and secret-key classification survives round-trip as required by the current format contract.
- A no-op or rejected service commit does not advance the durable revision.

### 4.2 Atomic publication and crash boundaries

Inject a deterministic failure or terminate a child process at every externally meaningful save boundary, including:

- before temporary-file creation;
- after temporary-file creation;
- during partial write;
- after all bytes are written but before file flush;
- after file flush and before close;
- after close and before backup publication;
- during backup publication;
- after backup publication and before primary replacement;
- during primary replacement;
- after primary replacement and before directory metadata flush;
- after the durable commit boundary but before the caller receives success;
- during cleanup of temporary or obsolete backup artifacts.

For every boundary, restart in a fresh process and prove that recovery selects a complete committed generation. A candidate that was not committed must never be mistaken for a committed generation. If the new generation was durably committed but the caller did not receive the success response, retry/reconciliation behavior must be deterministic and revision-safe.

Crash tests must use a child process and a parent verifier. In-process exceptions are useful for error-path coverage but do not substitute for process termination because destructors and cleanup handlers still run during ordinary exception unwinding.

### 4.3 Unique temporary files and concurrent writers

- Independent saves targeting the same destination use collision-resistant unique temporary siblings.
- A collision must be detected and handled without truncating another writer's temporary file.
- Concurrent threads must not share mutable serializer buffers or temporary paths unsafely.
- Cross-process writers must coordinate using the platform's supported lock/compare-and-swap strategy.
- The store must detect stale base revisions and conflicting writers rather than silently accepting last-writer-wins unless that policy is explicitly part of the contract.
- After contention, the primary and all retained backups must remain parseable and integrity-valid.
- Tests must verify the final revision and value set, not merely that every Save call returned success.
- Lock acquisition failure, abandoned/stale lock state, process exit while holding a lock, and lock release failure must have deterministic outcomes.

### 4.4 Recovery candidate selection

- A valid primary takes precedence when it is the newest committed candidate under the declared policy.
- A corrupt, truncated, oversized, unsupported, unauthenticated, or otherwise invalid primary is rejected before its contents are published.
- A valid backup may be selected only after it passes the same parser, format, integrity, authentication, and secret-protection requirements as a primary.
- Recovery reports the selected source and the reason rejected candidates were not selected, without exposing payloads.
- If both primary and backup are invalid, loading fails with a stable corruption/recovery error; it must not fabricate defaults or silently return an empty configuration.
- A recovered primary is repaired only after the candidate has been completely verified and the repair itself follows the atomic publication contract.
- Repeated recovery is idempotent: once a valid primary is restored, the next load selects the primary.
- Candidate ordering must use explicit revision/generation metadata and deterministic tie-breaking; filesystem enumeration order is not a valid ordering rule.

### 4.5 Backup repository and restore semantics

- Each backup is an independently readable snapshot with its own revision and identity.
- Retention removes only eligible old snapshots and never deletes the only verified recovery point before a replacement is safely committed.
- Listing a backup must validate its metadata and content; filename parsing alone is insufficient.
- Restore preview is read-only and reports the proposed change set.
- Secret values are redacted in preview, diagnostics, and audit output.
- A restore preview is bound to the base revision. Commit must reject a stale preview if the live configuration changed after preview.
- Selective restore validates every requested key and preserves unrelated current values.
- A restore candidate is not considered applied merely because it was produced in memory; service authorization, validation, apply, and durable save remain explicit steps.
- Retention and restore failures must not damage the current primary snapshot.

### 4.6 Format compatibility and migration

- Every supported historical format has an explicit versioned parser and bounded input size.
- Valid legacy data is converted without losing keys, types, or values that the compatibility contract promises to preserve.
- Invalid checksums, malformed records, duplicate/ambiguous keys, unsupported future versions, and truncated input are rejected deterministically.
- A read-only load of a legacy file must not modify its source unless the documented migration contract explicitly says otherwise.
- Migration writes the new format through the same atomic publication path as an ordinary save.
- The old source or a verified recovery copy remains available until the migrated generation is committed.
- Repeated migration is idempotent.
- Legacy plaintext secrets must be rejected by the generic store or migrated only through an explicitly authorized protection workflow; they must never be silently copied into a new unprotected file.

### 4.7 Integrity, authenticity, and secrets

- The parser verifies structural bounds and integrity before publishing a snapshot.
- A checksum detects accidental corruption; tests must not describe it as protection against a malicious party able to rewrite both payload and checksum.
- When an authenticator is configured or required by production policy, tampering with payload, metadata, version, or bound file identity/path must fail authentication.
- A signed/authenticated file must not be accepted when the required authenticator is absent or incorrect.
- Secret values are protected before persistence and unprotected only inside the trusted loading boundary.
- Secret classification metadata remains consistent across save, backup, recovery, and restore.
- No test output, exception, audit event, diagnostic, or temporary plaintext file may reveal a secret.
- Tests cover protector failure, authentication failure, key rotation/old-key reads where supported, corrupted envelopes, and cleanup of owned temporary secret buffers.

### 4.8 Filesystem security and platform behavior

- Storage directories and files are private to the intended owner according to the platform security contract.
- Symlinks, reparse points, hard-link surprises, foreign ownership, non-regular files, and path traversal are rejected where relevant.
- Temporary and backup files inherit or receive the required restrictive permissions before sensitive bytes are written.
- The implementation does not rely on a check-then-open sequence where a handle-relative or no-follow operation is required to prevent TOCTOU attacks.
- Windows and Android behavior must be tested on their supported platform paths. POSIX-only behavior must not be presented as proof of Windows behavior.
- Unsupported platforms must fail explicitly rather than silently using a weaker persistence backend.

### 4.9 ConfigurationService integration

- The public service path uses the modern store; tests must not instantiate a parallel persistence implementation that bypasses service validation.
- Invalid schema values, stale transactions, revision overflow, rejected apply consumers, or authorization failures do not publish or persist a partial snapshot.
- A successful commit advances revision exactly once and emits the corresponding lifecycle result only after the documented commit boundary.
- Load validates the candidate and completes required consumer application before publishing it to readers.
- Save/flush dirty-state behavior is revision-aware and does not lose writes committed while a previous revision is being persisted.
- Watcher callbacks run outside internal persistence locks and can re-enter the service without deadlock.
- Persistence errors update diagnostics with stable redacted error identifiers.

## 5. Test quality and evidence requirements

Every test must state the precondition, operation, expected durable state, and observable failure/result. Prefer isolated temporary directories with unique test identities and deterministic cleanup. Tests must not depend on wall-clock sleeps, directory iteration order, or shared fixed filenames.

A strong suite combines:

- deterministic unit tests for serialization, validation, backup selection, and error mapping;
- integration tests through `ConfigurationService`;
- concurrency tests across threads and processes;
- failure-injection tests at each persistence boundary;
- child-process crash/restart tests;
- security tests for path handling, permissions, authentication, and secret redaction;
- compatibility tests for each supported historical format;
- package/consumer tests proving the public module can be consumed without private implementation headers.

Assertions must inspect the actual bytes and metadata on disk as well as the reloaded semantic snapshot. A passing test executable is evidence only for the scenarios it actually executes. Static source checks, compilation, and CTest registration are not proof that crash recovery or platform durability passed.

## 6. Relationship to current active tests

The current test inventory classifies this source as **Archived** and excludes it from modern CMake/CTest targets. The active ownership map identifies these modern test sources as the closest current coverage owners:

- `Tests/Security/ConfigurationBackupRepositoryTests.cpp`: versioned backup snapshots, retention, selective restore, and revision-bound restore.
- `Tests/Unit/ConfigurationServiceTests.cpp`: modern service lifecycle and the broader persistence/recovery/concurrency/failure-injection scenarios implemented in that test source.
- `Tests/Compatibility/ConfigurationFormatMigrationTests.cpp`: reading supported legacy on-disk formats through the modern store.

The authoritative source classification is `Tests/TEST_MATRIX.md`; the archive policy is `Tests/Legacy/README.md`. Keep those records synchronized whenever a test is added, removed, migrated, or reclassified.

This mapping is an ownership statement, not a blanket assertion that every normative scenario in this document is already covered. Coverage must be checked against the active test source and its actual execution path.

## 7. Build and execution policy

- Do not add this archived file to `Tests/CMakeLists.txt`.
- Do not restore old public headers or old targets to satisfy the archived include.
- Build and run only the modern active targets on a supported host/toolchain.
- Run Windows-specific crash and filesystem assertions on Windows; run Android Keystore/device instrumentation on a real device or emulator where required.
- Preserve test logs, exit codes, platform/toolchain identity, and the exact commit tested.
- Do not claim a test passed because it exists, compiles, is registered, or is described here.
- CI/workflow execution is a separate action. A repository documentation commit does not authorize triggering or rerunning GitHub Actions.

## 8. Completion criteria for future persistence changes

A persistence change is ready only when:

1. The public contract and format/version implications are documented.
2. The modern implementation preserves the commit boundary and recovery invariants.
3. Relevant unit, integration, concurrency, failure-recovery, compatibility, and security tests are added or updated.
4. The test matrix and CMake registration agree.
5. Crash tests verify restart behavior in a separate process.
6. Windows and Android claims are backed by evidence from their respective supported environments.
7. No secret values appear in artifacts, logs, backups, or diagnostics outside the protected storage contract.
8. The change has been reviewed against the module's technical contracts and accepted decisions.

## 9. Explicit non-claims

This document does not claim that:

- the archived test is part of the current build;
- the former `GPlatform::Core` API is supported;
- every scenario above is implemented or covered;
- a checksum provides adversarial authenticity;
- atomic rename alone guarantees power-loss durability;
- a host-independent test proves Windows or Android behavior;
- a source-level check proves device execution;
- a successful save return alone proves all crash boundaries;
- documentation itself constitutes test evidence.

The authoritative product contract remains the current Configuration module documentation and public API. This file explains how the historical test's subject—atomic persistence—should be reasoned about and verified without reviving its obsolete API.
