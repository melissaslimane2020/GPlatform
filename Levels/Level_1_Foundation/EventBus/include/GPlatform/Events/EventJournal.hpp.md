# EventJournal.hpp — Durable Event Journal Contract

## 1. Document status and architectural ownership

This document defines the **normative product contract** for `EventJournal.hpp`: the behavior, guarantees, limits, failure semantics, and integration boundaries that a production-grade EventJournal must provide. It is a target-state specification, not an inventory of implementation gaps and not a claim that every requirement below has already been implemented or independently verified.

- **Product:** GPlatform
- **Level:** Level 1 — Foundation
- **Owning system:** EventBus
- **Public header:** `include/GPlatform/Events/EventJournal.hpp`
- **Implementation boundary:** `src/EventJournal.cpp`
- **Public namespace:** `GPlatform::Events`
- **Language baseline:** C++20
- **Primary role:** a bounded, checksummed, append-oriented durable record log used by EventBus persistence components.

EventJournal owns the physical journal format, record sequencing, append durability boundary, exclusive process ownership, validated replay, tail-recovery policy, atomic rewrite, backup/restore primitives, and storage-level metrics. It does not own event meaning, event schemas, delivery policy, business transactions, routing, consumer checkpoints, outbox semantics, or distributed exactly-once guarantees.

## 2. Product definition

EventJournal is the low-level durable byte-record substrate for EventBus components that need an ordered local history. It converts a sequence of typed opaque records into a recoverable on-disk stream and exposes a narrow API for appending, replaying, replacing, backing up, and restoring that stream.

The journal must be predictable under normal operation, process termination, partial writes, storage errors, malformed input, and concurrent access attempts. It must never turn corruption into a plausible successful replay, silently reuse a sequence, or report a durable commit when the storage system has not confirmed the required durability boundary.

The journal is deliberately not a general database. It provides no arbitrary indexed queries, multi-record transaction API, cross-file transaction, distributed consensus, encryption-at-rest, event dispatch, schema migration, or automatic retention policy. Higher-level stores compose these primitives and own their domain invariants.

## 3. Core invariants

A conforming EventJournal must preserve all of the following invariants:

1. **Single writer ownership:** at most one live EventJournal instance/process may own a given journal path for mutation or recovery at a time. Ownership is acquired before reading, repairing, appending, rewriting, or restoring.
2. **Monotonic contiguous sequence:** committed records have a one-based, contiguous sequence in physical journal order. A sequence is never silently reused after an uncertain append.
3. **Commit honesty:** a successful append means the record crossed the configured durable-storage boundary. An uncertain outcome is represented distinctly and makes the instance unavailable for further mutation until a controlled reopen/recovery.
4. **Record integrity:** every complete record is validated for magic, format version, lengths, sequence, and checksum before it is exposed to a replay visitor.
5. **Bounded resource use:** file and per-record limits are checked before unbounded allocation or write. Replay retains at most the current record's parser-owned type and payload buffers.
6. **Conservative recovery:** only a demonstrably incomplete final tail may be repaired automatically. A complete malformed record, checksum mismatch, invalid sequence, unsupported format, or oversized declaration is corruption and must fail closed.
7. **Recovery evidence:** destructive tail repair is preceded by a durable, non-overwriting backup of the original bytes, and the recovery report identifies the preserved artifact and recovered boundary.
8. **Atomic replacement:** rewrite and restore stage a complete validated replacement and publish it through an atomic filesystem replacement primitive supported by the platform.
9. **No hidden maintenance:** the journal does not create background threads, compact itself on arbitrary caller paths, or delete historical records according to an implicit policy.
10. **Opaque payload:** the journal validates its own envelope but does not interpret, deserialize, authorize, or sanitize the application payload.
11. **Explicit platform limits:** durability and replacement guarantees are documented per supported filesystem/OS; no stronger guarantee is claimed than the platform primitives can provide.
12. **No false distributed guarantee:** a local journal sequence is scoped to one journal file and is not a globally ordered event ID, distributed offset, or exactly-once side-effect guarantee.

## 4. Public data model

### 4.1 JournalRecord

A replayed record consists of:

- `sequence`: the one-based journal-local sequence assigned by the journal.
- `type`: a non-empty, bounded record-kind identifier.
- `payload`: opaque bytes owned by the returned record for the duration of the visitor call and copied/retained only according to caller behavior.

The type string is a record discriminator, not a schema registry entry. Its naming, versioning, payload encoding, privacy classification, and compatibility policy belong to the higher-level store that writes it.

Record payloads must be treated as untrusted bytes when they originate from disk, backup media, or another process. A valid journal checksum proves accidental-integrity consistency against the stored checksum; it does not authenticate the writer or establish payload safety.

### 4.2 JournalAppendStatus

The append result is a three-state durability contract:

| Status | Meaning | Required caller behavior |
|---|---|---|
| `Committed` | The complete record is written and the required durability operation succeeded. | The caller may advance its durable state using the returned sequence. |
| `NotCommitted` | The operation is known not to have committed. | The caller may correct/retry according to its own idempotency policy; the journal sequence is not consumed. |
| `DurabilityUncertain` | A write may have reached the file, but the durability/rollback outcome cannot be established safely. | Do not retry as a new logical record or continue mutating this instance. Reopen and reconcile by replaying the journal. |

A boolean convenience append must return true only for `Committed`. It must not collapse `DurabilityUncertain` into a normal retryable failure.

The optional sequence output is meaningful only when the append is committed. Callers must not inspect an unchanged or unspecified output value after any other status.

### 4.3 JournalRecoveryReport

The recovery report must communicate the facts needed for safe operations:

- whether repair occurred;
- original byte length;
- recovered byte length;
- last valid sequence before the incomplete tail;
- the durable backup path when repair occurred;
- a concise diagnostic explaining the repair boundary.

A report is evidence of a specific open/recovery operation, not a permanent health certificate for later writes. The backup path must not be represented as valid unless its creation and required flush operations succeeded.

### 4.4 JournalStorageMetrics

Storage metrics describe the journal file itself, not logical record age or process memory:

- `fileBytes`: current physical file size.
- `fileModifiedAtUnixMs`: filesystem modification timestamp expressed as Unix milliseconds, when available.

A file modification timestamp must never be presented as the creation time or age of the oldest record. The journal format does not inherently provide per-record timestamps.

### 4.5 Fault injection

Fault injection is a test seam for deterministic failure simulation. It must remain opt-in, must not change production behavior when absent, and must never become a general callback executed while exposing partially-mutated internal state. A fault injector must not be used as a runtime policy or security hook.

## 5. Append contract

### 5.1 Validation and admission

Before writing, the journal must validate:

- the journal instance is healthy;
- the record type is non-empty and representable in the format's length field;
- the payload does not exceed the configured per-record maximum;
- the current file plus encoded record will not exceed the maximum file size;
- the next sequence can be represented without wraparound;
- the exclusive process lease is still held.

Rejected input or an admission-limit failure must not create a partial record, consume a sequence, or modify the caller's durable state.

### 5.2 Serialization

The record envelope must use an explicitly specified, platform-independent binary representation. Integer widths, byte order, magic value, format version, header size, length fields, sequence field, checksum algorithm, and checksum coverage are part of the persistent format contract.

The checksum must cover the sequence and all record content whose corruption could alter interpretation, including the type and payload. The stored checksum field itself is excluded from its own checksum input. The exact format must be documented and covered by golden-byte tests.

The current format family is a fixed 24-byte little-endian header followed by the type bytes and payload bytes. The format uses a magic discriminator, a version field, bounded type/payload lengths, a 64-bit sequence, and CRC-32 integrity validation. Any future format change must use an explicit version/migration strategy; a reader must not guess the format from payload contents.

### 5.3 Durable commit boundary

The journal must distinguish successful stream writes from durable commits. Flushing a C++ stream buffer alone is not a durability guarantee. The implementation must use the appropriate platform file durability primitive and, when a new directory entry is created or a file is atomically replaced, synchronize the parent directory where the platform requires it.

The commit point is the successful completion of the documented durability sequence. If the record bytes may exist but the flush or directory synchronization fails, the result is `DurabilityUncertain`, not `NotCommitted`.

A failure before any bytes are written is `NotCommitted`. If a partial write occurs, rollback is permitted only when truncation to the previous length and the rollback durability operation both succeed. Otherwise the journal becomes unhealthy and reports `DurabilityUncertain`.

### 5.4 Sequence behavior

The first committed record receives sequence 1. Each later committed record receives the next integer. Sequences are contiguous within one physical journal history.

A failed-before-write append does not consume a sequence. An uncertain append must never be followed by another append on the same live instance. Reopening validates the bytes on disk and determines whether the candidate sequence is present. A rewrite creates a new compacted physical history and assigns contiguous sequences to the supplied record order; callers must therefore not treat pre-rewrite physical sequence values as globally stable identifiers.

## 6. Exclusive process ownership and concurrency

The journal path has one exclusive owner. A sidecar lock file may be used to hold the OS-level lease for the lifetime of the EventJournal object. The lease must be acquired before recovery or any other journal file access and retained through destruction.

The lock must remain stable when the journal file itself is replaced atomically. Locking the replaceable data-file inode alone is insufficient because a replacement can create a new inode while another process still holds the old one.

The contract must cover:

- a second process attempting to open the same journal;
- two EventJournal objects in one process;
- lock acquisition failure and permission errors;
- process termination and automatic OS release of the lease;
- child-process/fork/exec behavior where applicable;
- lock-file path permissions and symlink/path substitution concerns;
- lock release after normal destruction.

Within one instance, mutable operations and sequence state must be serialized. Replay, metrics, backup, rewrite, and restore must have documented synchronization semantics. The implementation must not expose data races between replay and mutation, nor call a visitor while holding an internal lock if that visitor can re-enter the same journal and deadlock. If a visitor is invoked under the journal lock, that restriction must be explicit and tested; the preferred design is to make callback reentrancy behavior deliberate rather than accidental.

A process lock is not a distributed lock and does not coordinate different paths, network filesystems with unreliable lock semantics, or independent machines.

## 7. Replay contract

Replay scans records in physical order and validates each complete record before invoking the visitor.

Required behavior:

1. Reject an empty visitor.
2. Reject files above the configured file-size ceiling before record allocation.
3. Read and validate the fixed header before allocating record-controlled buffers.
4. Validate magic, version, nonzero type length, payload ceiling, and expected sequence.
5. Distinguish an incomplete final header/record from a complete malformed record.
6. Read only the current record's type and payload.
7. Verify checksum before exposing the record.
8. Invoke the visitor only for a fully validated record.
9. Stop successfully when the visitor requests early termination, while distinguishing this intentional stop from parser failure.
10. Return a diagnostic for malformed data, I/O errors, unexpected file mutation, and incomplete tails.

Replay must not materialize the complete journal in memory or allocate a second payload-sized checksum buffer. Checksum calculation should be incremental over the sequence, type, and payload buffers already required for the current record.

The peak-buffer metric must define precisely what it counts. It should report parser-owned type-plus-payload bytes for the most recent replay, not process RSS, allocator overhead, visitor-retained copies, filesystem cache, or memory used by higher-level deserializers. A failed replay must still publish a meaningful measurement for the attempted scan.

A visitor returning false is an intentional early stop, not evidence that the underlying journal is corrupt. The API's return value and error output must make that distinction unambiguous.

## 8. Recovery policy

### 8.1 Automatically repairable condition

Only an incomplete final tail is eligible for automatic repair. Examples include:

- fewer bytes remain than the fixed header size;
- a valid header declares a record whose full body is not present before end-of-file.

The recovery algorithm must scan all preceding records completely and validate their checksums and contiguous sequence. The repair boundary is the byte offset immediately after the last fully validated record.

Before truncating, it must create a unique, non-overwriting backup of the original file and durably flush the backup and its directory entry as required by the platform. Only after backup durability is established may it truncate to the last valid boundary and durably flush the repaired journal.

### 8.2 Conditions that must fail closed

The following are not torn tails and must never be auto-truncated:

- bad magic or unsupported format version;
- empty/invalid record type length;
- payload length above the configured maximum;
- file larger than the maximum journal size;
- non-contiguous, zero, or otherwise invalid sequence;
- checksum mismatch in a complete record;
- read errors or evidence that the file changed during scanning;
- invalid backup or restore input.

A complete record with a checksum mismatch may represent bit rot or tampering. Truncating it would silently discard a record that was physically present and would hide the true integrity failure.

### 8.3 Recovery reporting

The recovery report must state the original and recovered byte counts, last valid sequence, backup path, and repair detail. If backup creation or required synchronization fails, recovery must stop without truncating the source. If truncation or its durability operation fails, opening must fail and report that the storage state requires operator attention.

The journal must not delete recovery backups automatically. Backup retention and cleanup are operational policies owned by the host/store.

## 9. Rewrite and compaction primitive

Rewrite replaces the journal with a caller-supplied ordered record set. It is a low-level replacement primitive, not a retention policy.

A conforming rewrite must:

- require a healthy, exclusively owned journal;
- validate every type and payload before publishing the replacement;
- validate the aggregate resulting file size;
- create a unique staging file in the same filesystem/directory as the destination;
- encode a complete new stream with contiguous sequences starting at one;
- flush and durably synchronize the staging file;
- atomically replace the active journal;
- synchronize the parent directory where required;
- update in-memory sequence state only in accordance with the replacement outcome;
- preserve the old active journal if staging or pre-replacement validation fails;
- report an uncertain post-replacement durability result distinctly and mark the instance unhealthy when the final directory durability cannot be established.

An empty record set represents an empty journal and resets the next sequence to one. The caller must ensure that the replacement snapshot preserves all domain-level state needed for recovery, tombstones, audit evidence, and idempotency.

The journal must not decide which records are obsolete. EventOutbox, EventCheckpointStore, EventDeadLetterStore, EventAuditStore, schema catalogs, and other owners define their own retention/compaction semantics before calling Rewrite.

## 10. Backup and restore

### 10.1 Backup

BackupTo creates a durable copy of the complete active journal at a caller-selected destination. It must refuse to overwrite an existing backup unless a separate, explicit API contract authorizes replacement. It must validate the source stream before treating the backup as a valid recovery artifact.

The operation must account for source/destination equality, cross-volume copy behavior, permissions, partial destination files, flush failures, and directory synchronization. A failed backup must not be reported as a usable backup.

### 10.2 Restore

RestoreFrom replaces the active journal from a supplied backup only after validating the entire backup stream, including all record envelopes, sequence continuity, size ceilings, and checksums.

Restore must stage the replacement, durably flush it, and atomically replace the active file. It must not partially overwrite the active journal while validating the source. The process lock must remain held throughout. The restored in-memory sequence must match the final validated record sequence.

The caller owns authorization, backup selection, audit logging, and coordination with higher-level in-memory indexes. A low-level restore does not automatically rebuild EventOutbox or checkpoint maps; those stores must replay the restored journal before accepting work.

## 11. Storage limits and resource governance

The journal must enforce finite limits before allocation and before append/rewrite. The public contract currently defines:

| Limit | Contract value |
|---|---:|
| Maximum journal file size | 8 GiB |
| Maximum payload per record | 64 MiB |
| Record type length | Non-empty and representable by the 16-bit format field |
| Header size | 24 bytes |

These are hard format/admission ceilings, not recommended default operational quotas. A host may impose lower limits at the owning store or deployment layer. It must not raise the hard parser ceiling without an explicit format, security, memory, and compatibility review.

The file-size ceiling is checked before replay allocations. The payload ceiling is checked before record buffer allocation and append. Arithmetic must be overflow-safe, including header + type + payload and current-size + new-record calculations.

The journal does not own aggregate quotas across multiple journal files, per-tenant quotas, disk reservation, free-space monitoring, or retention windows. Those belong to the relevant store/host.

## 12. Error and health model

Every public operation must have a deterministic failure contract. Boolean APIs must populate a useful error string when one is provided. Exceptions during construction must identify why the journal could not be opened safely, including lock acquisition, filesystem access, unsupported/corrupt data, and recovery failure.

The journal must distinguish at least:

- invalid caller input;
- admission/size limit rejection;
- lock contention;
- filesystem read/write failure;
- incomplete tail repaired successfully;
- complete-record corruption;
- unsupported format;
- known non-commit;
- uncertain durability;
- backup/restore validation failure;
- atomic replacement failure;
- post-replacement directory durability uncertainty.

The health state is fail-closed after an uncertain write or replacement outcome. A caller must reopen/replay and reconcile before further mutations. Health must not be reset by merely clearing an error string or calling a metrics function.

## 13. Security and privacy

EventJournal is a persistence boundary and must assume journal bytes can be malformed, stale, truncated, copied, or modified outside the process.

Security requirements:

- enforce size limits before allocation;
- reject invalid lengths, sequence gaps, unsupported versions, and checksum mismatches;
- avoid integer overflow and unsafe casts during parsing;
- use restrictive permissions for lock, staging, backup, and journal files where supported;
- avoid following attacker-controlled paths or symlinks in privileged storage locations;
- avoid leaking payload bytes or sensitive type names in diagnostic messages;
- do not log payload content, credentials, cryptographic keys, or secrets;
- do not claim CRC-32 provides authenticity, tamper-proofing, or encryption;
- require higher-level authorization before backup, restore, deletion, or access to sensitive journals;
- rely on host-managed encryption-at-rest and secret storage when confidentiality is required;
- treat backup files as sensitive copies with the same access controls and retention policy as the active journal.

The journal's process lock prevents cooperating writers from opening the same path simultaneously; it is not an authorization mechanism against a privileged or malicious process.

## 14. Ownership and dependency boundaries

EventJournal may depend on the C++ standard library and the narrow platform APIs required for file locking, durable flush, atomic replacement, and filesystem operations. Platform-specific details must remain private to the implementation.

It must not depend on:

- EventBus facade, dispatchers, queues, subscriptions, or callbacks as domain concepts;
- EventId generation or event ordering outside the journal-local sequence;
- schema registries or event serializers;
- EventRouter, retry policy, outbox, dead-letter, checkpoint, or audit business rules;
- Level 2 project/asset systems or any higher level;
- editor UI, rendering, audio, video, or application services;
- a hidden global runtime, service locator, or background worker.

Higher-level stores may depend on EventJournal. EventJournal must remain ignorant of the meaning of their record types.

## 15. Relationship to neighboring EventBus components

| Component | Responsibility relative to EventJournal |
|---|---|
| EventPersistenceStore | Thin compatibility facade for generic append/replay. |
| EventCheckpointStore | Owns scoped consumer cursors, monotonic checkpoint rules, and checkpoint compaction snapshots. |
| EventOutbox | Owns pending event state, ACK/tombstone semantics, idempotency retention, retry metadata, and outbox compaction. |
| EventDeadLetterStore | Owns failed-delivery records, payload redaction, retention, audit, and redrive lifecycle. |
| EventAuditStore | Owns audit record meaning, authorization, retention, and audit-history queries. |
| EventSchemaRegistry | Owns schema descriptors, compatibility history, and schema persistence policy. |
| EventRouter | Owns durable routing-policy snapshots and version/rollback semantics. |
| EventRecoveryManager | Coordinates domain-level replay/recovery; it does not replace journal validation. |

No higher-level component may bypass journal validation by parsing the file independently. All persistent record formats layered on top must define their own version, schema validation, compatibility, and migration behavior.

## 16. Public API contract map

The public interface is intentionally narrow:

| API | Contract |
|---|---|
| `EventJournal(path, faultInjector)` | Acquires exclusive ownership, validates/recoverable-tail checks the file, then establishes the last valid sequence; fails construction if safe opening cannot be established. |
| `Append(type, payload, sequence)` | Convenience API; true only for a committed durable append. |
| `AppendDetailed(type, payload, sequence)` | Returns the explicit three-state append durability outcome. |
| `LastAppendStatus()` | Returns the most recent append outcome for this instance. |
| `LastRecoveryReport()` | Returns the report from construction-time tail recovery. |
| `Replay(visitor, error)` | Validates and visits records in sequence order with bounded parser memory. |
| `Rewrite(records, error)` | Atomically replaces the stream with a newly sequenced ordered record set. |
| `BackupTo(path, error)` | Creates a validated, durable, non-overwriting backup. |
| `RestoreFrom(path, error)` | Validates and atomically restores a backup. |
| `StorageMetrics()` | Reports physical file size and modification time. |
| `LastSequence()` | Reports the highest valid sequence currently known to the instance. |
| `LastReplayPeakBufferedBytes()` | Reports parser-owned type+payload peak bytes for the most recent replay. |
| `Path()` | Returns the configured journal path by const reference; its lifetime is tied to the EventJournal object. |

The API must keep ownership and lifetime rules explicit. EventJournal is non-copyable in practice because it owns a process lease and synchronization state. Any move support, if introduced, must transfer the lease and all state atomically and must leave the moved-from object inert.

## 17. Operational lifecycle

A host using EventJournal should follow this lifecycle:

1. Select a stable journal path in a host-managed data directory with appropriate permissions and backup policy.
2. Construct the journal and treat construction failure as a startup/storage failure, not as an empty journal.
3. Inspect the recovery report and surface any repaired-tail event to operational diagnostics.
4. Replay and validate the complete record stream before the owning store accepts new writes.
5. Rebuild the owning store's in-memory indexes and verify domain-level invariants.
6. Append records and update higher-level durable state only after `Committed`.
7. On `DurabilityUncertain`, stop mutations, close/reopen, replay, and reconcile the logical operation by its domain identity.
8. Schedule backup/compaction/retention from an explicit maintenance service and a controlled window.
9. On restore, quiesce the owning store, restore under the exclusive journal lease, rebuild indexes, then resume.
10. During shutdown, stop higher-level writers before destroying the journal and releasing the process lease.

The journal itself does not decide when a host starts, shuts down, backs up, compacts, or restores.

## 18. Testing and verification requirements

The EventJournal contract must be tested directly and through its consumers. Tests must be deterministic, isolated in unique temporary paths, and clean up journal, lock, staging, and backup artifacts even when an assertion fails.

### 18.1 Format and validation

- golden-byte tests for header layout, byte order, version, lengths, sequence, and CRC coverage;
- empty type rejection;
- maximum and over-maximum type/payload boundaries;
- exact maximum file size and one byte over;
- arithmetic overflow and sequence exhaustion;
- zero, duplicate, skipped, and non-contiguous sequence rejection;
- unknown version and bad magic;
- checksum corruption in header-covered fields, type, and payload;
- truncated header and truncated body at every byte boundary.

### 18.2 Append durability and failure injection

- first append and multiple contiguous appends;
- known pre-write rejection does not consume a sequence;
- stream write/close failure and successful rollback;
- rollback failure becomes uncertain and poisons the instance;
- flush failure after complete bytes yields uncertain durability;
- uncertain outcome prevents later append/rewrite on the same instance;
- reopen determines the actual durable record set;
- output sequence is populated only for committed appends.

### 18.3 Recovery

- incomplete tail is backed up before truncation;
- backup is non-overwriting and durably flushed;
- repair preserves all complete preceding records;
- backup failure prevents truncation;
- repaired file can append and replay;
- complete CRC corruption is rejected without truncation;
- oversized declarations and oversized files are rejected, never repaired;
- recovery report byte counts and last sequence are exact.

### 18.4 Replay and memory

- empty journal and early visitor stop;
- visitor failure/exception behavior is explicit;
- large multi-record journal replay;
- parser peak buffer never exceeds one record's type+payload;
- no whole-file materialization or second payload-sized checksum buffer;
- file mutation/read failure during replay is detected;
- concurrent replay/mutation follows the documented locking contract.

### 18.5 Locking and process lifecycle

- second process cannot open an owned journal;
- lock is acquired before recovery;
- lock remains held across rewrite/restore atomic replacement;
- lock is released on normal destruction and process termination;
- lock contention is reported distinctly from corruption;
- child-process descriptor inheritance does not accidentally retain ownership;
- two objects cannot bypass the exclusive lease.

### 18.6 Rewrite, backup, and restore

- empty and non-empty rewrite;
- invalid/oversized record rejects without replacing source;
- staging write/flush failure preserves source;
- atomic replacement failure preserves or reports the exact outcome;
- directory sync failure after replacement is uncertain and poisons the instance;
- backup refuses overwrite and validates source;
- restore rejects corrupt, truncated, oversized, or unsupported backup;
- restore preserves backup and rebuilds the correct sequence;
- source/destination identity and cross-volume behavior are tested.

### 18.7 Integration and packaging

- EventPersistenceStore append/replay compatibility;
- EventOutbox ACK/expiry/compaction/restart behavior;
- EventCheckpointStore scoped cursor compaction and restore;
- EventDeadLetterStore retention and redrive audit behavior;
- EventRouter policy persistence and explicit rollback;
- all journal tests registered in `tests/CMakeLists.txt`;
- public header compiles in an isolated translation unit;
- C++20 build with supported MSVC and GCC/Clang configurations;
- install/export package exposes the public header without private source dependencies;
- sanitizer and stress profiles cover concurrency and parser safety where supported.

## 19. Compatibility and evolution

The on-disk format is a persistent compatibility boundary. Changes to magic, version, header size, integer widths, byte order, checksum algorithm, or checksum coverage require an explicit migration design.

A future reader may support multiple format versions, but it must select the parser from the explicit version field and reject unsupported versions clearly. A writer must emit one documented canonical version. Migration must preserve record order, payload bytes, and higher-level store invariants, and must be recoverable if interrupted.

Changing hard size ceilings requires coordinated review of parser memory, write admission, disk quotas, higher-level store limits, fuzzing, and operational policy. Raising a limit is not merely a constant change.

Public API changes must preserve source compatibility where practical and must document any change in exception behavior, lock semantics, callback behavior, append status, or sequence lifetime.

## 20. Acceptance criteria

EventJournal is production-ready only when all of the following are true:

- [ ] The public contract clearly separates known non-commit, durable commit, and uncertain durability.
- [ ] Journal-local sequences are contiguous and never silently reused.
- [ ] The persistent binary format is fully specified and covered by golden-byte tests.
- [ ] Record and file limits are enforced before allocation and write.
- [ ] Replay validates every record before exposing it and uses bounded parser memory.
- [ ] Only an incomplete final tail is automatically repairable.
- [ ] A durable backup exists before any tail truncation.
- [ ] Complete corruption and unsupported formats fail closed.
- [ ] Exclusive process ownership is acquired before any journal access and survives atomic replacement.
- [ ] Rewrite and restore use staged, durable, atomic replacement with explicit uncertain outcomes.
- [ ] Backup and restore never silently overwrite or accept invalid input.
- [ ] No implicit compaction, retention, background thread, or domain policy exists in the journal.
- [ ] Higher-level stores own their schemas, indexes, retention, idempotency, authorization, and audit rules.
- [ ] Diagnostics do not expose payloads or secrets.
- [ ] All boundary, fault-injection, process-lock, recovery, and integration tests are registered and pass.
- [ ] The installed public API remains self-contained and compatible with the EventBus C++20 target.

## 21. Related source and contract map

- `EventJournal.hpp` — public journal types and operations.
- `src/EventJournal.cpp` — binary format, locking, append, replay, recovery, rewrite, backup, and restore implementation.
- `tests/EventJournalTests.cpp` — journal format, append status, tail repair, bounded replay, corruption, size limits, and process-lock coverage.
- `EventPersistenceStore.hpp` — generic persistence facade.
- `EventCheckpointStore.hpp` — checkpoint-specific persistence and compaction.
- `EventOutbox.hpp` — durable pending-event and idempotency state.
- `EventDeadLetterStore.hpp` — dead-letter retention, redaction, and redrive.
- `EventAuditStore.hpp` — durable audit history.
- `EventRouter.hpp` — persistent routing-policy snapshots.
- `EventRecoveryManager.hpp` — higher-level recovery coordination.
- `EventBus/README.md` — EventBus product responsibilities and operational contracts.
- `EventBus/SECURITY.md` — distributed security and key-management boundaries.
- `EventBus/CMakeLists.txt` — production target, dependencies, installation, and exported interface.
- `EventBus/tests/CMakeLists.txt` — test registration and sanitizer/stress profiles.
- `../README.md` — Level 1 Foundation ownership and architectural boundaries.
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — cross-level ownership and dependency direction.
- `.gplatform-agent/03_ARCHITECTURE_AND_ENGINEERING_STANDARDS.md` — repository engineering standards.

---

**Governing rule:** EventJournal is the durable record mechanism, not the owner of the meaning of records. It must be strict about bytes, sequence, durability, recovery, and resource bounds, while remaining deliberately ignorant of the domain state that higher-level EventBus stores persist.
