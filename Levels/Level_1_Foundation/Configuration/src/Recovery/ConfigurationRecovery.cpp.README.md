# ConfigurationRecovery.cpp — Normative Recovery Orchestration Contract

> **Document type:** target-state architectural and behavioral specification. This document defines what this translation unit must guarantee when the Configuration subsystem is complete. It is not a claim that every requirement is implemented or verified today.
>
> **Module:** GPlatform / Level 1 — Foundation / Configuration  
> **Implementation unit:** `src/Recovery/ConfigurationRecovery.cpp`  
> **Public API:** `include/GPlatform/Configuration/ConfigurationRecovery.hpp`  
> **Primary persistence contract:** `ConfigurationStore.hpp` and `src/Persistence/FileConfigurationStore.cpp`  
> **Historical recovery points:** `ConfigurationBackupRepository.hpp` and `src/Recovery/ConfigurationBackupRepository.cpp`  
> **Service boundary:** `ConfigurationService.hpp`

---

## 1. Mission

`ConfigurationRecovery` is the explicit orchestration boundary for recovering a coherent, trustworthy Configuration snapshot when the normal persisted state may be damaged, incomplete, unavailable, stale, or left in an uncertain state by an interrupted write.

It must answer four different questions without conflating them:

1. **What recovery candidates exist and are eligible to be examined?**
2. **Which candidates are independently valid and trustworthy?**
3. **Which valid candidate should be selected under the declared recovery policy?**
4. **If requested, can the selected candidate be safely published as the repaired primary state without overwriting newer data or destroying the last known-good copy?**

The class is not a file parser, serializer, backup catalogue, schema engine, migration engine, authorization provider, or settings-application engine. It coordinates those established components through their contracts.

The governing principle is:

**Preserve valid data first; make every decision explainable; mutate persistent state only through an explicit, verifiable repair transaction.**

## 2. Architectural ownership and dependency direction

The component belongs to Level 1 Foundation. It must remain independent of higher-level Editor, Project, Player, Runtime, Rendering, Audio, Video, and Studio modules. Those modules may request recovery through the Configuration service/composition boundary; they must not depend directly on private recovery implementation details.

| Concern | Owning component | Recovery's relationship |
|---|---|---|
| Candidate discovery and recovery orchestration | ConfigurationRecovery | Owns policy coordination and report assembly |
| File reads, envelope parsing, integrity/authentication checks, secret unprotection | ConfigurationStore / FileConfigurationStore | Requests verified candidate loads; never reimplements the format |
| Atomic write, lock, staging, flush and replacement | FileConfigurationStore | Uses its supported persistence contract for repair |
| Historical snapshots, IDs, retention and restore previews | ConfigurationBackupRepository | May be an explicitly configured recovery source through a future provider contract |
| Snapshot structure and typed values | ConfigurationSnapshot / ConfigurationValue | Treats the returned snapshot as data, not as proof of validity by itself |
| Schema and semantic validation | ConfigurationSchema / ConfigurationValidator | Requires validation before the candidate is eligible for publication |
| Format evolution | ConfigurationSerializer / ConfigurationMigration | Requests supported migration; does not invent ad-hoc conversions |
| Authorization and audit | ConfigurationService / Authorization / Audit | Must be applied by the trusted service boundary for user-initiated or privileged recovery |
| Apply, observer notification and rollback | ConfigurationApply / ConfigurationService | Occur only after a verified persistence decision and under the service lifecycle |
| Platform secret protection | ConfigurationSecretProtector / platform protector | Uses the configured protector; never falls back to plaintext |

Recovery must not create a parallel persistence path or duplicate security policy. It must not instantiate a weaker store configuration than the active service uses. The store, authenticator, secret protector, path policy, and platform capabilities must come from the trusted composition/configuration boundary.

## 3. Public operation semantics

The public operations have distinct, stable meanings.

### 3.1 `RecoverDetailed(primary, backup)`

This is the inspection-and-selection operation.

It must:

- Validate the request and canonical relationship between the primary identity and the permitted adjacent backup candidate.
- Ask the trusted store to inspect candidates independently.
- Preserve per-candidate outcomes, including rejection reasons and revisions when safely known.
- Select only from candidates that pass all mandatory integrity, authentication, format, secret, structural, and semantic checks.
- Return a complete `ConfigurationRecoveryReport` containing the selected snapshot and safe diagnostic metadata.
- Perform no persistent mutation: no repair, rename, copy, deletion, migration write-back, backup rotation, journal truncation, or temporary publication.

A failed candidate must not prevent evaluation of another independent candidate unless the failure establishes that the entire storage boundary is unsafe (for example, an unsafe parent directory or a violated trust boundary).

### 3.2 `Recover(primary, backup)`

This is the compatibility/convenience operation.

It must use exactly the same candidate validation and selection policy as `RecoverDetailed`. It returns the selected `ConfigurationSnapshot` on success and a typed failure otherwise. It must not implement a weaker fast path, silently repair files, create defaults, or discard candidate diagnostics before the detailed operation has made its decision.

### 3.3 `RecoverAndRepair(primary, backup)`

This is the explicit mutation operation.

It must first complete the same detailed inspection. If no eligible candidate exists, it must leave all persistent candidates untouched. If the primary is already the selected, current, verified candidate, the operation should be idempotent and must not rewrite it without a defined upgrade or repair reason.

When repair is required, the operation must invoke the persistence layer's atomic commit protocol with a compare-and-swap/revision precondition. It must not implement its own ad-hoc file write, `std::ofstream` replacement, or direct rename sequence.

Success means that the repaired primary has crossed the platform's documented publication and durability boundary and has been reopened/revalidated. A successful selection alone is not a successful repair.

## 4. Candidate model and trust states

The baseline local candidate set is deliberately bounded:

1. **Primary:** the canonical active configuration file.
2. **Adjacent backup:** the exact backup path associated with that primary and produced by the file-store commit protocol.

Additional sources—historical BackupRepository snapshots, journal checkpoints, cloud copies, removable media, or externally supplied recovery packages—must be introduced through an explicit, typed, trusted provider interface. They must not be discovered by wildcard scanning or accepted because their filenames resemble known backups.

Every candidate has an identity, source kind, trusted storage scope, and validation result. Candidate identity must not be interpreted as an arbitrary filesystem path supplied by an untrusted caller.

Candidate processing must distinguish at least these states:

- **Discovered:** identified by an approved source.
- **Unavailable:** approved source could not be read or does not exist.
- **Rejected:** source exists but fails a validation requirement.
- **Eligible:** all mandatory validation stages passed.
- **Selected:** chosen by the deterministic recovery policy.
- **Published:** selected content was committed as the primary.
- **VerifiedAfterPublish:** the committed primary was reopened and passed verification.

The implementation must not collapse NotFound, AccessDenied, Io, Corrupt, Security, Unsupported, Conflict, and ResourceExhausted into one generic “invalid backup” outcome.

## 5. Candidate validation pipeline

A candidate is not trustworthy merely because it can be opened or deserialized. It must pass the complete validation pipeline owned by the relevant lower-level components.

### 5.1 Source and path safety

- Resolve the primary and backup from a trusted configuration identity and approved storage root.
- Enforce canonical path containment and reject path traversal.
- Reject symbolic links, Windows reparse points, unexpected hard links, device files, directories, and other disallowed file types.
- Protect against time-of-check/time-of-use races by validating and reading through stable handles or platform-equivalent safe operations.
- Do not follow a candidate path outside the configured storage scope.
- Apply private directory and file permissions before reading sensitive data.
- Bound the number of candidates and directory entries examined.

### 5.2 Bounded input

Before allocating or parsing, enforce maximum file size, envelope size, payload size, key count, string length, nesting depth, metadata count, and processing time. Arithmetic for offsets and lengths must be overflow-safe. A malformed file must not cause unbounded allocation, recursion, CPU use, or diagnostic output.

### 5.3 Envelope and integrity

The store must validate the exact supported envelope version and framing, declared lengths, mandatory fields, and canonical encoding.

A non-keyed checksum detects accidental corruption; it does not authenticate the producer and does not prevent an attacker from modifying both payload and checksum. Where authenticated integrity is required, the configured authenticator must verify the canonical authenticated bytes and relevant store context before payload is trusted.

Missing keys, unavailable authenticators, invalid tags, unsupported authentication modes, or failed verification must fail closed. Recovery must never downgrade a production candidate from authenticated validation to checksum-only acceptance.

### 5.4 Secret handling

- Use only the configured `ConfigurationSecretProtector` and platform backend.
- Never accept plaintext fallback when Protect/Unprotect fails.
- Treat failure to unprotect a required secret as candidate rejection, not as permission to substitute an empty/default value.
- Keep plaintext secret lifetime minimal and use the project's secure-erasure abstraction on owned temporary buffers.
- Do not include secret values, serialized payloads, keys, authentication tags, or decrypted snapshots in logs, errors, telemetry, or the public recovery report.
- Preserve secret-key metadata and provenance consistently with the values to which they apply.

### 5.5 Deserialization, format compatibility and semantic validation

- Deserialize through the canonical Configuration serializer/store path.
- Reject truncated, ambiguous, duplicate, malformed, or unsupported structures.
- Validate snapshot metadata, positive/known format version, revision representation, active profile, value-source metadata, secret-key metadata, and all structural invariants.
- Run the declared schema and semantic validation rules before a candidate becomes eligible for publication.
- If a legacy format is supported, use the registered migration chain. Every transition must be explicit, deterministic, bounded, and tested.
- Do not silently discard unknown fields or metadata. Preserve them where the format contract requires it, or reject the candidate with an actionable compatibility result.
- Do not write a migrated candidate back during inspection.

A candidate is **eligible** only after every mandatory stage succeeds. “Readable” and “eligible for restoration” are not synonyms.

## 6. Deterministic selection policy

Selection must be deterministic, documented, and independent of directory enumeration order, file modification time alone, or incidental implementation details.

The policy must follow these rules:

1. Reject every candidate that fails a mandatory validation requirement.
2. Prefer the highest trustworthy committed revision among eligible candidates, provided the revision belongs to the same configuration identity and storage lineage.
3. If the primary is the highest valid revision, select it; do not replace it with an older backup merely because the backup exists.
4. If the backup is the highest valid revision, it may be selected as the recovery source.
5. Equal revisions with equivalent logical snapshot identity may use a documented deterministic tie-break. Equal revisions with different logical content are a conflict/corruption condition; never choose arbitrarily.
6. A timestamp may be diagnostic metadata or a secondary tie-break only where the format contract explicitly permits it. It must not override a higher trustworthy revision.
7. A valid authenticated older snapshot is not automatically protected against malicious replay. Anti-rollback guarantees require a separate trusted monotonic anchor or equivalent policy; revision comparison alone must not be advertised as anti-rollback security.
8. If lineage, revision, or candidate identity cannot be established safely, return Conflict/NeedsOperatorDecision (or the closest existing typed error) rather than guessing.
9. If no candidate is eligible, return a failure that preserves the safe per-candidate reasons. Do not create an empty configuration or silently apply defaults as a substitute for recovery.

The policy must be covered by tests for primary-only, backup-only, both valid, primary newer, backup newer, equal revision/equal content, equal revision/different content, malformed metadata, unsupported versions, and no valid candidate.

## 7. Recovery report contract

The current report model is centered on `ConfigurationRecoveryReport` and `ConfigurationRecoveryCandidateReport` in `ConfigurationStore.hpp`. The complete target report must communicate enough information to explain the decision without becoming a secret-bearing diagnostic object.

At minimum it must represent:

- Selected candidate identity and source kind.
- Selection reason as a stable machine-readable code, with a safe human-readable explanation.
- Selected snapshot for trusted internal use.
- Every examined candidate and its accepted/rejected/unavailable state.
- Candidate revision when it was safely parsed and validated.
- Typed error category and safe reason for each rejected/unavailable candidate.
- Candidate format/envelope version when safely available.
- Whether migration, integrity upgrade, authentication upgrade, or secret re-protection is required.
- Whether repair was requested, skipped, published, or failed.
- Expected and observed revisions used by the repair compare-and-swap.
- Operation/correlation identifier, timing and platform durability capability where available.

The report must not expose raw file bytes, decrypted payloads, secret values, secret key material, authentication tags, or unrestricted filesystem paths. Diagnostic strings and report size must be bounded.

A report containing a decrypted snapshot is an internal trusted result. It must not be passed to plugins, extensions, UI logging, telemetry, or untrusted callers. Public diagnostics should use a separate redacted representation that excludes the snapshot.

## 8. Repair transaction and crash consistency

Repair is a transaction owned by the persistence boundary. Recovery decides *what* should be restored; FileConfigurationStore owns *how* a snapshot is durably committed.

The required logical sequence is:

`AcquireCommitLease → RevalidateCandidates → CheckExpectedRevision → PreserveKnownGood → PrepareUniqueStaging → WriteCanonicalEnvelope → FlushStaging → PublishAtomically → FlushDirectory → ReopenAndVerify → RecordOutcome → ReleaseLease`

The exact platform operations may differ, but the guarantees must be equivalent and documented.

### 8.1 Compare-and-swap and stale-state protection

- Bind repair to the exact primary identity and revision observed during inspection.
- Acquire the same cross-process coordination mechanism used by normal saves.
- Re-read the primary and backup while holding the commit lease.
- If either candidate set or expected revision changed since inspection, return Conflict and require a fresh recovery decision.
- Never overwrite a newer valid revision with a stale recovery snapshot.
- Never treat the existence of a `.lock` pathname as proof of lock ownership; use the operating system's lock state.
- Define lock timeout, cancellation, process death, and lock release semantics.
- Do not hold service locks while invoking external callbacks or publishing events.

### 8.2 Staging and publication

- Use a unique, exclusively created staging file in the same filesystem/volume as the destination whenever atomic replacement depends on that property.
- Never truncate or reuse a pre-existing staging path.
- Write the canonical current format, including required integrity/authentication and secret protection.
- Flush file contents and metadata according to the active platform durability contract.
- Preserve the last known-good candidate until the replacement has been published and verified.
- Publish using an atomic no-partial-visibility replacement primitive with explicit no-replace/replace semantics.
- Flush the containing directory where the platform requires it.
- Reopen the published primary and verify its envelope, authentication, revision, and semantic validity.
- Clean up only staging artifacts owned by the current operation.
- Keep backup and journal cleanup separate from successful primary publication.

A rename returning success is not, by itself, proof that data and directory metadata have reached stable storage. The implementation must state the exact guarantees of Windows and Android backends and report when the filesystem cannot provide the requested durability level.

### 8.3 Crash recovery

The design must define the observable state after process termination or power loss at every transaction boundary, including:

- Before staging creation.
- After staging creation but before the first write.
- During payload/envelope write.
- After write but before file flush.
- After file flush but before backup preservation/publication.
- After backup publication but before primary replacement.
- After primary replacement but before directory flush.
- After directory flush but before post-publication verification.
- During verification and cleanup.

After restart, the system must be able to identify incomplete artifacts, preserve all valid committed candidates, and deterministically select the highest valid committed state. Partial staging files must never be considered recovery candidates. An uncertain commit must be resolved by inspecting durable state, not by assuming that the last API call either wholly succeeded or wholly failed.

## 9. Revision, identity and lineage

A revision is meaningful only within its configuration identity and defined persistence lineage.

The recovery contract must ensure:

- A lower revision never replaces a higher valid committed revision without an explicit, separately authorized rollback policy.
- Reusing a revision for different logical content is rejected.
- Revision overflow is detected before any persistent mutation.
- The selected candidate's identity, revision, format version, and provenance remain associated with the returned snapshot.
- A migration does not silently reset or forge revision history.
- A backup from another configuration identity, tenant, organization, profile lineage, or environment cannot be substituted.
- Revision metadata parsed from untrusted bytes is not trusted until the envelope and candidate identity have been validated.

If intentional rollback is supported as a product operation, it must be a distinct service-level action with authorization, preview/confirmation, audit, and a new forward revision. Recovery must not disguise rollback as crash repair.

## 10. Relationship with ConfigurationBackupRepository

The adjacent `.bak` file and historical BackupRepository snapshots are different recovery mechanisms.

- The adjacent backup is part of the FileConfigurationStore commit protocol and protects the most recent durable write boundary.
- ConfigurationBackupRepository preserves independently addressable historical snapshots and owns their IDs, retention, listing, restore previews, and candidate construction.
- ConfigurationRecovery must not scan the historical repository directory itself or infer backup validity from a filename.
- If historical snapshots become recovery candidates, a provider must return typed candidate metadata and a verified snapshot through the same trust contract.
- Historical restore preview/commit must remain under ConfigurationService authorization and revision checks.
- Recovery must not bypass the BackupRepository's retention, scope, authentication, or lifecycle rules.
- A historical restore is not automatically a crash-repair operation; it is a user/administrator-directed state change with its own audit and apply semantics.

No duplicate backup catalog, retention algorithm, or independent backup file format belongs in this translation unit.

## 11. Service lifecycle, authorization, audit and apply

ConfigurationRecovery is below the service boundary. It must not independently publish decrypted snapshots as active runtime configuration.

For user-initiated or privileged recovery, the trusted service must:

1. Authenticate the principal and establish organization/tenant/configuration scope from trusted identity sources.
2. Authorize inspection and, separately, repair/restore permissions.
3. Record the attempt and decision using value-free audit records according to policy.
4. Request detailed recovery and validate the selected snapshot against the active schema/policy.
5. Recheck the expected active/persisted revision before mutation.
6. Commit through the file-store transaction.
7. Publish the new in-memory state only after the persistence result is verified.
8. Apply the new configuration through the normal transaction/apply coordinator.
9. If applying to consumers fails, execute the documented rollback/compensation policy without pretending that filesystem rollback and runtime rollback are the same operation.
10. Notify observers only after a coherent state transition and never while holding internal locks.

Audit records should include principal, scope, action, outcome, reason code, correlation ID, selected candidate identity, and revision where safe. They must never include configuration values or secrets. Audit failure behavior must follow the service's production policy; recovery must not create a silent privileged bypass.

## 12. Error semantics

Use `ConfigurationResult<T>` and the established `ConfigurationErrorCode` vocabulary. Preserve the most useful safe failure category.

| Condition | Expected semantic category |
|---|---|
| Empty/invalid primary identity or mismatched backup argument | InvalidArgument |
| Candidate absent | NotFound / unavailable candidate |
| File or directory permission violation, unsafe link or reparse point | Security |
| Malformed envelope, invalid lengths, failed checksum, truncated payload | Corrupt |
| Missing/invalid required HMAC, unavailable required key, secret unprotection failure | Security |
| Unsupported envelope/schema version or unavailable migration | Unsupported |
| Candidate set or revision changed after inspection | Conflict |
| Read/write/flush/lock/rename/directory sync failure | Io |
| Candidate, payload, memory, or processing limits exceeded | ResourceExhausted or the closest defined bounded-input error |
| No eligible candidates | Corrupt/recovery failure with safe candidate details |
| Unexpected internal invariant violation | Internal |

Do not turn authentication failures into NotFound, malformed content into defaults, conflicts into success, or cleanup errors into an unqualified success. Where publication already occurred but a subsequent durability/verification stage failed, the result must communicate the uncertain/published state precisely enough for a caller to re-inspect safely.

## 13. Concurrency and lifecycle

The implementation must define thread-safety and object lifetime explicitly.

Required scenarios include:

- Two concurrent RecoverAndRepair calls for the same primary.
- Normal Save racing with RecoverAndRepair.
- Load racing with primary replacement.
- Backup creation racing with repair.
- Two processes using the same configuration path.
- External replacement or tampering during candidate inspection.
- Service shutdown while recovery is pending.
- Cancellation or timeout while waiting for a lock.
- Authenticator/protector shutdown while an operation is active.

The commit lock must cover the revision recheck and publication protocol. In-process mutexes alone do not protect a shared directory across processes. The implementation must define lock ordering and avoid callbacks while locks are held. All asynchronous work, if later introduced, must own its dependencies for the full operation lifetime and must not retain references to temporary snapshots or caller-owned strings.

## 14. Platform contract

### Windows

The Windows implementation must use the established private directory/file ACL policy, reject reparse points, use safe handles and cross-process locking, flush file buffers, and perform an atomic replacement supported by the selected filesystem/API. It must document behavior on local and unsupported/network filesystems. DPAPI-backed secret protection and HMAC key lifecycle must be initialized before a candidate containing secrets is accepted.

### Android

The Android implementation must use app-private storage, the established native/Java bridge and Android Keystore-backed secret protector, and a documented cross-process policy appropriate to the application process model. JNI/Keystore unavailability is a hard protection failure for required secrets. The bridge must be initialized before loading protected configuration. File and directory durability semantics must be documented for supported Android filesystems.

### Unsupported platforms

Do not infer platform support from portable C++ code. Unsupported targets must fail configuration/build or return a clearly documented Unsupported result. Do not silently use a weaker generic fallback.

## 15. Diagnostics and observability

Provide bounded, structured, secret-free diagnostics for:

- Candidate count and source kind.
- Accepted/rejected/unavailable counts.
- Rejection categories.
- Selected candidate and stable reason code.
- Revisions and format versions when safe.
- Repair requested/published/verified/failed state.
- Lock wait, read, validation, staging, flush, publication and verification durations.
- Platform durability capability and any downgraded guarantee.
- Correlation ID and safe error category.

Metrics must not include raw paths, payloads, values, secrets, keys, authentication tags, or unbounded attacker-controlled strings. Logging must not convert a corrupt file's contents into diagnostic text.

## 16. Resource and denial-of-service controls

Recovery is a parser and filesystem trust boundary. It must impose and test limits for:

- Number of candidates and directory entries.
- Maximum file and payload size.
- Maximum keys, metadata entries, string lengths and nesting depth.
- Maximum migration steps and migration time.
- Maximum lock wait and total operation duration.
- Maximum report size and diagnostic reason length.
- Temporary disk space required for repair.

All length calculations must be overflow-safe. Limits must be configurable only through trusted policy and must have safe defaults. Resource exhaustion must leave persistent candidates unchanged.

## 17. Required test strategy

Tests must assert externally observable state and actual file contents. The existence of a test source file is not evidence that the test is built, run, or passing.

### 17.1 Unit and policy tests

- Primary valid, backup missing.
- Primary missing, backup valid.
- Primary corrupt, backup valid.
- Primary valid, backup corrupt.
- Both valid with primary revision greater.
- Both valid with backup revision greater.
- Equal revisions with identical logical snapshot.
- Equal revisions with divergent content.
- Invalid/missing/overflowing revision metadata.
- Unsupported format and missing migration.
- Invalid checksum and invalid HMAC.
- Missing authenticator/key when authentication is required.
- Secret unprotection failure.
- Schema-invalid snapshot.
- Invalid arguments and mismatched candidate identity.
- Deterministic selection independent of candidate enumeration order.
- Report completeness and secret redaction.
- Recover and RecoverDetailed policy equivalence.
- RecoverDetailed has no filesystem side effects.
- Recover is read-only.
- RecoverAndRepair is idempotent when the primary is already correct.

### 17.2 Persistence integration tests

- Exercise the real FileConfigurationStore and its actual serialization/authentication/protection dependencies.
- Verify repair uses the same store configuration and current canonical format as normal Save.
- Verify primary and adjacent backup remain independently readable after repair.
- Verify a repaired primary can be loaded by a fresh store/service instance.
- Verify revision and all snapshot metadata survive repair.
- Verify historical BackupRepository candidates are not silently mixed into the adjacent-backup protocol.
- Verify CMake links the production source and test target against the real module.

### 17.3 Failure-recovery and crash tests

Inject deterministic failures at every staging, write, flush, backup publication, primary replacement, directory flush, verification, audit, and cleanup boundary. For each point, inspect the actual directory after simulated restart and prove:

- No partial staging object is accepted as a candidate.
- At least one valid committed candidate remains whenever the protocol promises preservation.
- The highest valid committed revision is selected.
- A stale repair cannot overwrite a newer save.
- Retrying after an uncertain outcome is safe and idempotent.
- Cleanup removes only artifacts owned by the failed operation.

Process-kill tests and, where supported, power-loss/filesystem crash tests are required for claims about crash consistency. Unit fault injection alone does not prove hardware power-loss durability.

### 17.4 Concurrency tests

- Many concurrent readers while a repair is prepared and published.
- Concurrent Save and RecoverAndRepair from the same base revision.
- Two competing repair processes.
- Lock timeout, process death and lock release.
- External replacement during inspection.
- Backup creation/retention racing with recovery.
- No mixed snapshot, torn file, lost newer revision, or deadlock.

### 17.5 Security tests

- Path traversal, symlink, reparse point, hard-link and TOCTOU attempts.
- Oversized, truncated, malformed and deeply nested candidates.
- Payload tampering with and without digest recomputation.
- HMAC tampering, wrong key, missing key and key rotation.
- Secret metadata mismatch and secret-protection failure.
- Cross-tenant/configuration identity substitution.
- Diagnostic, audit and error redaction.
- No plaintext secret in primary, backup, staging, temporary files, logs or reports.

### 17.6 Stress and endurance

Run repeated recovery/save cycles, large snapshots near configured limits, many corrupt candidates within the bounded candidate policy, and concurrent read/write workloads. Measure peak memory, temporary disk use, validation time, lock wait and recovery latency. Publish numbers only with recorded platform, filesystem, build configuration and test command.

### 17.7 Test registration and evidence

The active Configuration test matrix and CMake test registration are authoritative for what is actually built. The existing backup repository tests are not a substitute for dedicated recovery-policy, repair-transaction, crash-consistency, and concurrency tests. A dedicated `ConfigurationRecoveryTests.cpp` suite should be added when those behaviors are implemented; it must be registered in `Tests/CMakeLists.txt` and listed in `Tests/TEST_MATRIX.md`.

Every report must distinguish **source exists**, **target registered**, **test built**, **test executed**, and **test passed**. Do not claim a test passed unless it was actually run and its result is available.

## 18. Build, packaging and integration requirements

- `src/Recovery/ConfigurationRecovery.cpp` must remain part of the `GPlatformConfiguration` target.
- The public declaration must remain under the module-owned include tree and be installed by the module's public-header install rule.
- Recovery must depend only on Level 1 Configuration contracts and lower-level platform facilities.
- No higher-level module may be introduced as a dependency.
- New source files or tests must be added explicitly to the relevant CMake target; do not assume recursive source discovery.
- Public API changes require review of all in-repository call sites, package consumers, and compatibility contracts.
- Windows and Android build behavior must be verified independently; an unavailable local toolchain must be reported as Not Run, not as a pass.

## 19. Non-goals

This translation unit must not:

- Implement another serializer or parser.
- Implement its own cryptographic primitives or key store.
- Store or print plaintext secrets.
- Invent defaults when all persisted candidates are invalid.
- Scan arbitrary directories for files that look like backups.
- Manage historical backup retention.
- Apply settings directly to Runtime/Editor/Player consumers.
- Bypass ConfigurationService authorization, audit, schema, transaction, or observer policy.
- Treat a successful rename as proof of durable storage.
- Claim anti-rollback protection from revision comparison alone.
- Silently downgrade integrity/authentication requirements.
- Delete the original candidates as part of inspection.
- Claim platform or crash guarantees that have not been demonstrated.

## 20. Completion criteria

The recovery subsystem is complete only when all applicable criteria below are demonstrated by implementation, active build integration, and executed tests:

- [ ] Candidate sources are explicit, bounded, identity-bound and trusted.
- [ ] Each candidate is independently validated through the canonical store pipeline.
- [ ] Integrity, authentication, secret protection, schema and migration requirements fail closed.
- [ ] Selection is deterministic, revision-aware and conflict-safe.
- [ ] Equal-revision divergent candidates are never resolved arbitrarily.
- [ ] Detailed reports explain all candidate decisions without exposing secrets.
- [ ] RecoverDetailed and Recover are read-only and share one policy.
- [ ] RecoverAndRepair is explicit, idempotent and compare-and-swap protected.
- [ ] Repair uses the FileConfigurationStore atomic/durable commit protocol.
- [ ] A stale repair cannot overwrite a newer save.
- [ ] Crash points and uncertain publication outcomes are defined and tested.
- [ ] Windows and Android guarantees are separately documented and verified.
- [ ] Service authorization, audit, schema, apply and observer lifecycle are preserved.
- [ ] Unit, integration, security, concurrency, failure-recovery and stress tests are active and executed.
- [ ] CMake, install/export, package consumer and test matrix are consistent.
- [ ] Documentation and reports distinguish planned, implemented, integrated, tested and verified behavior.

## 21. Repository inspection baseline and evidence boundary

The specification was prepared against the repository's `main` tree and a fresh read of the target implementation and its directly governing contracts: `ConfigurationRecovery.hpp`, its interface documentation, `ConfigurationStore.hpp`, `ConfigurationSnapshot.hpp`, `FileConfigurationStore.cpp` and its persistence contract, `ConfigurationBackupRepository.cpp` and its repository contract, `ConfigurationService.hpp`, the Configuration technical contracts, the module README, CMake source/test registration, the test matrix, and the active backup repository security test.

The repository tree contained 2,892 entries at inspection time. This focused review does **not** certify that every file in the entire repository was individually opened and reread. It also does not establish that any build or test was executed. The source files and active tests remain the implementation/evidence authorities; this document defines the target contract and must not be used as proof that the contract is already satisfied.

## 22. Change discipline

Any change to recovery policy, candidate identity, report schema, revision semantics, repair ordering, durability guarantees, platform support, or error mapping must update this document and the owning contracts together. Review at minimum:

- `ConfigurationRecovery.hpp` and this document.
- `ConfigurationStore.hpp` and `FileConfigurationStore.cpp` contract.
- `ConfigurationBackupRepository.hpp/.cpp` contracts when historical candidates or restore semantics change.
- `ConfigurationService.hpp` and service lifecycle/audit contracts.
- `Documentation/TECHNICAL_CONTRACTS.md` and `Tests/TEST_MATRIX.md`.
- CMake source/test registration and package-consumer coverage.

**Final invariant:** Recovery may identify and propose a trustworthy state; only the established persistence and service transaction boundaries may publish that state. No recovery path may sacrifice a newer valid configuration, bypass security policy, or turn an uncertain write into an unqualified success.
