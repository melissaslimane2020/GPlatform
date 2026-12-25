# EventJournal.cpp — Durable Journal Engine, Recovery, and Filesystem Contract

> **Document status:** Normative target-state engineering specification. This document defines what the implementation is required to guarantee. It is not a claim that every requirement has already been implemented, tested, or verified.
>
> **Owning product:** GPlatform  
> **Architecture level:** Level 1 — Foundation  
> **Owning subsystem:** EventBus  
> **Implementation:** `src/EventJournal.cpp`  
> **Public contract:** `include/GPlatform/Events/EventJournal.hpp`  
> **Public namespace:** `GPlatform::Events`  
> **Language baseline:** C++20  
> **Persistent format family:** EventJournal format version 1

---

## 1. Mission and architectural position

`EventJournal.cpp` is the storage-engine implementation behind the public `EventJournal` abstraction. Its responsibility is to translate the public journal contract into safe, deterministic filesystem operations on supported platforms.

It owns the physical record encoding and decoding, journal-local sequence assignment, exclusive process ownership, append commit boundary, integrity validation, streaming replay, incomplete-tail recovery, atomic replacement, backup and restore primitives, and physical storage metrics.

The implementation is intentionally lower-level than EventBus persistence services. It stores opaque typed byte records; it does not decide what an event means or whether an event should be delivered.

### 1.1 What this implementation owns

- Stable, explicitly encoded on-disk record framing.
- Bounded input admission and overflow-safe file-size accounting.
- One-writer ownership for a journal path across processes.
- Serialization of operations performed through one live journal object.
- Honest distinction between committed, definitely-not-committed, and uncertain writes.
- Validation of every record before replay exposes it to a caller.
- Conservative repair of a demonstrably incomplete final tail, with preservation of the original bytes.
- Staged and atomic replacement for rewrite and restore.
- Backup creation and storage-level diagnostics.
- Platform-specific filesystem durability operations and their documented limits.

### 1.2 What it must never own

The implementation must not become an event database, event router, schema registry, consumer checkpoint manager, outbox, retry scheduler, audit policy engine, or distributed coordination service. It must not interpret payload bytes, perform business validation, dispatch callbacks, infer event identity, promise exactly-once side effects, or silently delete history.

Retention and compaction policy belong to the higher-level store that supplies a replacement record set to `Rewrite`. Event identity and idempotency belong to the relevant EventBus component. Schema evolution belongs to the serializer/schema owner.

## 2. Dependency and ownership boundaries

### 2.1 Direct implementation dependencies

The implementation may depend on:

- `EventJournal.hpp` for public data types, limits, API signatures, and object state.
- C++20 standard-library facilities for paths, streams or file handles, spans, containers, synchronization, atomics, errors, and clocks.
- The supported operating-system APIs for exclusive file ownership, durable flush, and atomic replacement.
- The C runtime/POSIX file APIs where required by the supported non-Windows platform contract.

Platform-specific code must remain isolated behind narrow compile-time branches. Windows headers must not leak into the public header. Platform branches must implement equivalent public semantics even when the underlying primitives differ.

### 2.2 Higher-level consumers

The journal is a substrate for components such as:

- `EventPersistenceStore`: persists typed event records and delegates physical sequence/durability to the journal.
- `EventOutbox`: records outbox mutations and rebuilds pending/acknowledged state by replaying record types.
- `EventAuditStore`: owns audit semantics, authorization, retention, and audit record interpretation.
- `EventCheckpointStore`: owns checkpoint identity, checkpoint payload validation, and checkpoint lifecycle.
- `EventRecoveryManager`: coordinates recovery at the EventBus service boundary and reports replay outcomes.

These consumers own their record-type names, payload serialization, payload schema/version, retention, authorization, and state reconstruction. The journal owns only the common envelope and its physical integrity.

### 2.3 Dependency direction

The implementation must remain independent of Level 2 and higher engine/editor systems. It must not include project, scene, asset, renderer, editor, game-session, or UI headers. Higher-level systems may consume EventBus APIs, but EventBus must not depend on them.

## 3. Public API responsibilities mapped to implementation

| Public operation or type | Required implementation responsibility |
|---|---|
| `EventJournal(path, faultInjector)` | Validate path, acquire exclusive process lease before any journal access, recover only an incomplete tail, validate the remaining complete journal, and initialize the next sequence state. |
| `~EventJournal()` | Release owned OS resources through RAII; never throw. |
| `Append` | Convenience wrapper returning true only when `AppendDetailed` returns `Committed`. |
| `AppendDetailed` | Validate, encode, append, establish durability, update sequence only under the specified commit rules, and classify uncertain outcomes. |
| `LastAppendStatus` | Return the most recent append result under the object's synchronization contract. |
| `LastRecoveryReport` | Return immutable facts from the most recent constructor recovery attempt. |
| `Replay` | Validate and stream records in physical order; invoke the visitor only after a record has passed integrity checks. |
| `Rewrite` | Validate and encode a complete replacement in a staging file, durably publish it atomically, and reset journal-local sequence values to the new physical history. |
| `BackupTo` | Validate the source and publish a non-overwriting backup without modifying the journal. |
| `RestoreFrom` | Validate the backup, stage it beside the journal, and atomically replace the active journal only after validation and required flushes. |
| `StorageMetrics` | Report physical file size and best-effort filesystem modification time without inventing logical event timestamps. |
| `LastSequence` | Return the last sequence established by validated replay or a committed/uncertain append according to the contract. |
| `LastReplayPeakBufferedBytes` | Report parser-owned type-plus-payload buffer peak for the most recent replay attempt. |
| `Path` | Return the configured path without transferring ownership. |

The implementation must not expose a public operation whose apparent success is weaker than the contract documented here.

## 4. Persistent record format

The format is a platform-independent byte sequence. Native structure layout, compiler padding, host endianness, and raw object serialization must never be used.

### 4.1 Version 1 envelope

The current version-1 envelope is a fixed 24-byte header followed by the type bytes and payload bytes.

| Byte offset | Width | Field | Encoding |
|---:|---:|---|---|
| 0 | 4 | Magic | Unsigned little-endian; value `0x4A455047` |
| 4 | 2 | Format version | Unsigned little-endian; value `1` |
| 6 | 2 | Type length | Unsigned little-endian; must be non-zero |
| 8 | 4 | Payload length | Unsigned little-endian; at most `MaxRecordPayloadBytes` |
| 12 | 8 | Sequence | Unsigned little-endian; starts at 1 and is contiguous |
| 20 | 4 | CRC-32 | Unsigned little-endian |
| 24 | type length | Type bytes | Exact byte sequence; not null-terminated |
| 24 + type length | payload length | Payload bytes | Opaque byte sequence |

The total encoded size is:

`HeaderBytes + typeLength + payloadLength`

All additions and conversions must be checked before allocation, stream-size conversion, offset advancement, or file mutation.

### 4.2 Checksum contract

CRC-32 uses the reflected IEEE polynomial `0xEDB88320`, an initial state of `0xFFFFFFFF`, and final bitwise complement. Its input is the eight little-endian sequence bytes, followed by the exact type bytes and payload bytes in order. The stored checksum field is excluded from its own input.

The checksum detects accidental corruption. It is not a message authentication code, signature, authorization check, or defense against a malicious party able to rewrite the file and recompute the checksum.

The implementation must calculate the checksum incrementally. It must not build an additional payload-sized concatenation buffer merely to calculate CRC. Golden-byte tests must pin the exact version-1 encoding and checksum behavior.

### 4.3 Format evolution

A future incompatible format must receive an explicit version and a documented reader/migration strategy. A reader must reject unknown versions rather than guessing. A migration must preserve the original journal until the replacement is fully validated and durably published. Existing version-1 bytes must remain readable for as long as the repository's compatibility policy promises.

## 5. Input validation and resource bounds

Before writing or allocating from a disk-controlled length, validate all relevant bounds:

- Journal path is non-empty.
- Type is non-empty and fits the 16-bit type-length field.
- Payload is no larger than `MaxRecordPayloadBytes` (64 MiB).
- Journal size is no larger than `MaxFileBytes` (8 GiB).
- Header, type, payload, offset, and aggregate-size arithmetic cannot overflow.
- Sequence increment cannot wrap.
- The instance is healthy and still owns its exclusive lease.
- Every file operation reports errors without converting them into successful defaults.

The 8 GiB and 64 MiB values are hard admission ceilings, not performance targets. A valid file near either ceiling must not cause unchecked allocation or integer narrowing.

Replay must allocate only the fixed header plus the current record's type and payload. The parser's own retained data must be bounded by one maximum-size record. It must not load the entire journal into memory.

A caller may intentionally retain copies of replayed records. Such caller-owned retention is outside the parser peak-buffer metric and must not be misreported as journal memory usage.

## 6. Exclusive process ownership and object concurrency

### 6.1 Cross-process lease

A journal path has one exclusive live owner. The implementation must acquire an OS-level exclusive lease before checking file existence, scanning, repairing, replaying during construction, appending, rewriting, or restoring.

A stable sidecar lock path (journal path plus `.lock`) is appropriate because the data file may be replaced atomically. Locking only the replaceable data-file inode is insufficient: after replacement, another process could lock a new inode while the first process still owns the old one.

The lease must:

- Fail fast when another owner holds it.
- Remain held for the entire `EventJournal` lifetime.
- Be released automatically on normal destruction and process termination.
- Be represented by a non-copyable RAII owner.
- Close all OS handles/descriptors on every construction-failure path.
- Avoid descriptor/handle inheritance into child processes where the platform supports close-on-exec or equivalent behavior.
- Report permission, path, and OS acquisition failures distinctly enough for diagnosis.

The lock file must not be deleted as routine cleanup. Deleting a lock file while another process has it open can split ownership across different inodes. Stale lock-file existence alone does not prove a live lock; the OS lease is authoritative.

The process lease is local to the host/filesystem semantics. It is not a distributed lock and must not be advertised as safe coordination across machines or unreliable network filesystems.

### 6.2 In-process synchronization

Every operation touching mutable journal state or the file must have a documented synchronization rule. At minimum, append, rewrite, restore, replay, backup, metrics, sequence queries, and status/report queries must not race on object state.

The lock order must be simple and stable: acquire the object mutex only after the process lease has been established, and never acquire another EventBus service lock from inside the journal while holding its mutex.

Callbacks and fault-injection functions are arbitrary caller code. Their reentrancy behavior must be explicit. The implementation should avoid invoking arbitrary callbacks while holding an internal mutex. If the visitor is invoked under the journal mutex for a consistent scan, the public contract must clearly forbid re-entering the same journal from that visitor and tests must cover the restriction. A future API redesign may instead use a snapshot/independent read handle to permit safe reentrancy; it must not silently change the existing synchronization contract.

No background thread, hidden timer, or asynchronous maintenance task belongs in this translation unit.

## 7. Append and durability semantics

### 7.1 Admission and encoding

Append must validate the record and current file size before opening the file for mutation. It must calculate the next sequence without modifying the stored sequence state. It must encode the header fields explicitly in little-endian order and write the exact type and payload bytes.

The optional sequence output is meaningful only after `Committed`. For `NotCommitted` or `DurabilityUncertain`, callers must not treat its value as a committed sequence.

### 7.2 Three-state result

| Result | Required meaning | Required state transition |
|---|---|---|
| `Committed` | The complete record is present and the documented durability sequence succeeded. | Advance `lastSequence_`; publish the sequence output. The caller may advance its durable state. |
| `NotCommitted` | The operation is known not to have committed. | Do not consume a sequence. The caller may retry only under its own idempotency rules. |
| `DurabilityUncertain` | Some or all bytes may exist, but durable commit or rollback cannot be proven. | Mark the live instance unhealthy; do not permit further mutation; require reopen and replay reconciliation. Never invite a blind retry as a new logical record. |

The boolean `Append` helper must return true only for `Committed`. It must not collapse an uncertain result into an ordinary false result that higher-level code might retry without reconciliation.

### 7.3 Durable commit point

A successful C++ stream write or `flush()` only establishes transfer to the underlying stream/file buffering layer. It does not alone prove stable-storage durability.

The platform implementation must use the documented file durability primitive (for example, `FlushFileBuffers` on Windows and `fsync` on POSIX). When the journal file is newly created, the containing directory entry must also be synchronized on platforms/filesystems where that is required for crash durability.

The commit point is reached only after all required operations succeed. If a write fails after bytes may have been emitted, rollback to the previous file length is allowed only if truncation and the rollback durability operation both succeed. Otherwise return `DurabilityUncertain` and poison the live instance.

A failure to open the file or a fault injected before any write is `NotCommitted`, provided the implementation can prove that no bytes were written.

### 7.4 Sequence invariants

The first record is sequence 1. Every later committed record is exactly the previous sequence plus one. Rejected inputs and known pre-write failures do not consume a sequence. Sequence wraparound is rejected.

After an uncertain write, the instance must not append again. Reopen must validate the on-disk journal and determine whether the candidate sequence is present. Sequence numbers are local to one physical journal history, not globally unique event identifiers.

## 8. Streaming replay

Replay must scan the file in physical order and validate each record completely before invoking the visitor.

Required algorithm:

1. Reject an empty visitor with a clear error.
2. Determine the file size and reject a file above the global limit before allocating record buffers.
3. Read exactly one fixed-size header.
4. Decode each field using explicit little-endian helpers.
5. Validate magic, supported version, non-zero type length, payload ceiling, and expected contiguous sequence.
6. Check that the complete declared record fits in the remaining file bytes using overflow-safe arithmetic.
7. Allocate only the current record's type and payload.
8. Read exact byte counts; distinguish I/O failure or concurrent mutation from an ordinary short final tail.
9. Calculate and compare CRC incrementally.
10. Invoke the visitor only after all envelope and checksum checks succeed.
11. Stop when the visitor returns false, and distinguish that caller-requested stop from malformed data.
12. Publish parser peak-buffer metrics for the attempted replay.

A visitor must never observe a record with a bad checksum, invalid header, unsupported version, or incomplete payload. A record that fails validation must not be partially delivered.

### 8.1 Replay result semantics

The public boolean result and error string must make the following outcomes distinguishable:

- Full successful replay.
- Successful intentional early termination requested by the visitor.
- Invalid visitor.
- Incomplete tail.
- Corrupt complete record.
- Unsupported format.
- File-size violation.
- Filesystem read error.
- Evidence that the file changed during scanning.

An incomplete tail discovered during ordinary replay is not silently accepted as a complete journal. Constructor recovery is the only automatic repair path. Replay on an already-open instance must report the incomplete state as an error.

### 8.2 Buffer metric

`LastReplayPeakBufferedBytes` measures the maximum parser-owned sum of current record type bytes and payload bytes for the most recent replay attempt. It does not measure RSS, allocator overhead, stream buffers, filesystem cache, visitor-owned copies, or higher-level deserialization memory.

The metric must be reset or replaced for every replay attempt, including failed attempts. It must use atomic access consistent with the header's declared `noexcept` accessor.

## 9. Startup validation and incomplete-tail recovery

Construction must acquire the process lease first. It must then inspect the journal and recover only a provably incomplete final record. After recovery, it must perform a complete validated scan to establish `lastSequence_`.

### 9.1 Repairable cases

Only an incomplete final tail is repairable:

- Fewer than 24 bytes remain for the final header.
- A syntactically valid header declares a type/payload body that extends beyond end-of-file.

All preceding records must be complete, contiguous, and checksum-valid. The recovery boundary is the byte offset immediately after the last complete valid record.

### 9.2 Non-repairable cases

The following must fail closed and preserve the original bytes:

- Wrong magic.
- Unsupported format version.
- Zero type length.
- Payload length above the configured maximum.
- File larger than the global maximum.
- Zero, skipped, repeated, or non-contiguous sequence.
- CRC mismatch in a complete record.
- I/O error or unexpected mutation while scanning.
- Invalid or incomplete backup/restore source.

A complete corrupt record is not a torn tail. Truncating it would hide evidence of corruption and discard data that was fully present.

### 9.3 Recovery transaction

Before truncating an incomplete tail:

1. Select a unique backup path that cannot overwrite an existing artifact. Timestamp-only naming is insufficient unless collisions are detected and resolved.
2. Copy the complete original byte stream to that path.
3. Flush the backup file durably.
4. Synchronize the backup directory entry where required.
5. Only after the backup is confirmed durable, truncate the active journal to the last valid boundary.
6. Flush the repaired journal durably.
7. Populate the recovery report with original bytes, recovered bytes, last valid sequence, backup path, and a precise reason/boundary.

If any backup step fails, do not truncate. If truncation or its durability step fails, fail construction and report that operator intervention may be required. Never delete recovery evidence automatically.

## 10. Rewrite and compaction primitive

`Rewrite(records, error)` is a low-level physical replacement operation. It must not decide which records should be retained.

Required sequence:

1. Clear the output error.
2. Require a healthy journal and the existing exclusive process lease.
3. Validate every record type, payload length, aggregate size, and sequence capacity before publishing.
4. Create a unique staging file in the same directory/filesystem as the target.
5. Encode records in the supplied order with new contiguous sequences beginning at 1.
6. Flush and durably synchronize the staging file.
7. Atomically replace the active journal with the staging file using the platform's supported replacement primitive.
8. Synchronize the containing directory where required.
9. Update `lastSequence_` only when the replacement's state is known.
10. Clean up abandoned staging files on every pre-publication failure, without deleting the active journal or a previously published backup.

If the atomic replacement succeeds but the directory durability step fails, the method must return failure with an explicit “replacement occurred, durability uncertain” diagnostic and mark the instance unhealthy. It must not claim that the old file is still active.

Rewrite renumbers records. Callers must not depend on the old journal-local sequence values surviving compaction. If a higher-level component needs stable identity, it must persist a separate domain identifier in the payload.

## 11. Backup and restore

### 11.1 BackupTo

Backup must:

- Reject an empty destination and a destination equal to the source.
- Validate the active journal completely before copying it.
- Never overwrite an existing backup.
- Stage the copy at a unique temporary path on the destination filesystem.
- Flush the staged backup and publish it atomically without replacement.
- Synchronize the destination directory where required.
- Leave the active journal unchanged.
- Remove only its own unpublished temporary artifact on failure.

If the active journal does not exist, behavior must be explicitly defined and consistent. A successful empty backup may be useful, but it must be represented as an intentional empty journal rather than silently conflated with a failed source read.

### 11.2 RestoreFrom

Restore must:

- Reject an empty source or the active journal path itself.
- Acquire/retain the active journal's process lease before any replacement.
- Validate the entire backup, including bounds, format, sequence, and checksums.
- Stage the source beside the active journal to preserve same-filesystem atomic replacement.
- Durably flush the staged file.
- Atomically replace the active journal.
- Synchronize the parent directory where required.
- Update `lastSequence_` and health only after the replacement state is known.
- Preserve the source backup.
- Return a precise error if replacement succeeded but final durability is uncertain.

Restore must never copy unvalidated bytes directly over the active journal.

## 12. Filesystem paths and security

The journal path and backup path are filesystem trust boundaries. The implementation must account for:

- Empty paths and invalid path encodings.
- Missing parent directories and permission failures.
- Symlink and reparse-point behavior.
- Path replacement and time-of-check/time-of-use races.
- Lock-file substitution and lock-file permissions.
- Backup destination collisions.
- Temporary-file name collisions.
- Cross-volume rename failures.
- Disk-full and quota exhaustion.
- File-size changes between inspection and read/write.
- Filesystem semantics that weaken advisory locks or durability guarantees.

Temporary files must be created safely and exclusively. They should be placed on the same filesystem as the destination whenever atomic rename/replacement is required. Never use predictable temporary names without exclusive creation. Never follow an untrusted path into an unintended directory without an explicit caller policy.

Journal payloads may contain sensitive event data. The journal must not print payloads, tokens, credentials, or full record contents in diagnostics. CRC is not encryption. Encryption-at-rest and key management are outside this class and must be provided by an explicitly owned storage/security layer if required.

## 13. Error handling and health state

All filesystem failures must be propagated as an explicit status, exception, or error string according to the public method's existing signature. Do not silently ignore errors from file-size inspection, flush, close, truncate, rename, directory synchronization, or cleanup when those errors affect correctness.

The `healthy_` state is a mutation-safety gate, not a general operating-system health metric. Once an operation leaves the durable file state uncertain, further mutation must be rejected until the object is reopened or successfully restored under a documented recovery procedure.

Diagnostics should identify the operation and relevant path/OS error code without exposing payload contents. Error strings must not be treated as stable machine-readable identifiers; callers needing programmatic classification require typed error codes in a future API revision.

Destructors must not throw. RAII cleanup must release descriptors and handles even when constructor work fails partway through.

## 14. Fault injection contract

Fault injection exists only to make failure windows deterministic in tests. It must be absent or inert in normal production construction.

Each fault point must have a precise location in the write state machine. At minimum, tests must cover:

- Failure before any write.
- Failure after bytes are written but before durable flush.
- Write/close failure and rollback success.
- Write/close failure and rollback failure.
- File flush failure.
- New-file directory synchronization failure.
- Staging-file flush failure.
- Atomic replacement failure.
- Parent-directory synchronization failure after replacement.
- Backup creation/flush/publication failure.
- Restore validation/staging/replacement failure.

Fault callbacks are untrusted caller code. Their exceptions must be caught and converted into the documented failure state. Reentrancy and lock behavior must be documented; fault injection must not be allowed to corrupt internal state or escape as an uncaught exception from an operation that promises status-based failure.

## 15. Observability and metrics

The implementation should make the following facts observable without exposing payload data:

- Current physical file size.
- Best-effort modification timestamp.
- Last committed/known journal sequence.
- Last append status.
- Most recent recovery report.
- Most recent replay parser peak buffer.
- Operation-specific error context.

Metrics must be cheap, bounded, and safe under the public concurrency contract. A timestamp derived from filesystem metadata is not an event timestamp, creation time, or retention age. The journal must not add an implicit metrics thread or unbounded in-memory history.

## 16. Platform contract

### Windows

Use the appropriate Win32 file APIs for exclusive lock ownership, durable file flush, and atomic replacement. Handle invalid handles and OS error codes on every branch. The replacement path must use a documented atomic/write-through operation where supported. Ensure the lock sidecar remains stable while the data file is replaced.

### POSIX platforms

Use an exclusive advisory lock with non-blocking acquisition, close-on-exec where available, file `fsync`, atomic same-filesystem `rename`, and parent-directory `fsync` where required. Handle interrupted system calls where relevant, partial reads/writes, descriptor cleanup, and errno capture before cleanup changes it.

### Portability rule

The same public status must mean the same thing on every supported platform. Where a filesystem cannot provide the promised durability or lock semantics, document the limitation and fail conservatively rather than silently weakening the contract.

## 17. Test and verification requirements

Tests must exercise the public behavior and persistent bytes, not merely private helper functions. The EventBus test target must compile and register every required test in the owning CMake configuration.

### 17.1 Format and integrity tests

- Exact version-1 golden byte sequence for an empty and non-empty record.
- Little-endian header fields and checksum coverage.
- Empty type rejection.
- Maximum type length and one-byte-over-limit rejection.
- Zero payload and maximum payload behavior.
- Maximum file-size boundary and one-byte-over-limit rejection.
- Sequence starts at one and remains contiguous.
- Sequence overflow is rejected.
- Bad magic, unsupported version, zero type length, invalid lengths, invalid sequence, and CRC mismatch are rejected.
- No invalid record is delivered to the replay visitor.

### 17.2 Append and durability tests

- Successful append returns `Committed` and the assigned sequence.
- Known pre-write failure returns `NotCommitted` without sequence consumption.
- Durable rollback after partial write returns `NotCommitted`.
- Failed rollback returns `DurabilityUncertain` and poisons the instance.
- Flush failure after a complete write returns `DurabilityUncertain`.
- No append is allowed after uncertain durability.
- Reopen reconciles whether the candidate record exists.
- Boolean append returns true only for a committed record.
- Caller sequence output is not treated as meaningful after failure.

### 17.3 Replay and bounded-memory tests

- Empty visitor is rejected.
- Empty journal replays successfully.
- Multiple records replay in exact order.
- Early visitor stop has a defined successful result.
- Incomplete header and incomplete body are distinguished from corruption.
- Replay never materializes the whole journal.
- Peak parser buffer is no greater than the largest single type-plus-payload record.
- A large multi-record journal has bounded parser memory.
- Read error or concurrent file mutation fails safely.

### 17.4 Recovery and replacement tests

- Incomplete final header is backed up and repaired.
- Incomplete final body is backed up and repaired.
- Backup exists and contains the exact pre-repair bytes.
- Backup failure prevents truncation.
- Complete CRC corruption is never auto-repaired.
- Invalid header/version/sequence/length is never auto-repaired.
- Rewrite preserves supplied record order and renumbers contiguously.
- Rewrite failure before publication leaves the active journal unchanged.
- Failure after atomic replacement is reported as uncertain when directory durability is not established.
- Backup never overwrites an existing destination.
- Restore rejects corrupt backup and preserves the active journal.
- Restore publishes a validated backup atomically.

### 17.5 Locking, lifecycle, and platform tests

- Second process cannot open the same journal while the owner is alive.
- Lock becomes available after normal owner destruction.
- Process termination releases the OS lease.
- Constructor failure releases partially acquired OS resources.
- Lock is acquired before recovery or data-file inspection.
- Lock remains valid across rewrite/restore replacement.
- Windows and POSIX branches receive platform-specific tests.
- Test child-process behavior does not inherit the parent's lock unexpectedly.

### 17.6 Tooling

Use the repository's EventBus CMake options and test registration. Run the narrow EventJournal test first, then the EventBus suite, then applicable sanitizer/stress profiles. Use fuzzing for binary header/length/checksum parsing where supported. Run benchmarks separately from correctness tests.

A test source existing or being registered is not evidence that it has passed. Report the exact command, compiler/platform, exit code, and test result. Do not claim Windows/MSVC success without an actual Windows execution result.

## 18. Performance requirements and benchmark interpretation

The journal is durability-oriented. Its performance must be measured rather than inferred from in-memory serialization speed.

Benchmarks should report:

- Record count and payload size.
- Durable append throughput.
- Append p50, p95, and p99 latency.
- Startup validation/recovery time.
- Replay duration and records per second.
- Physical journal bytes.
- Last replayed sequence and record count.
- Process memory/CPU deltas where supported.

The benchmark must validate replay count and final sequence before reporting success. It must clean up its own temporary journal and must not leave persistent benchmark data in the repository.

Do not compare results across different filesystems, storage devices, durability settings, build modes, or operating systems without stating those differences. Do not weaken durability to improve a benchmark number.

## 19. Failure matrix

| Failure point | Required result | Active journal handling |
|---|---|---|
| Invalid caller input | `NotCommitted` | Unchanged; sequence not consumed |
| Lock acquisition fails | Construction fails | No data-file access or mutation |
| File cannot be opened before writing | `NotCommitted` | Unchanged |
| Partial append, rollback and rollback flush succeed | `NotCommitted` | Restored to previous durable length |
| Partial append, rollback uncertain | `DurabilityUncertain` | Instance unhealthy; reopen required |
| Record written, durable flush fails | `DurabilityUncertain` | Do not append again on this instance |
| Incomplete final tail with durable backup | Recovery may truncate to last valid boundary | Original bytes preserved in backup |
| Complete record corruption | Open/replay fails | Original bytes preserved; no automatic truncation |
| Rewrite staging fails before replacement | Rewrite fails | Active journal unchanged |
| Replacement succeeds, directory sync fails | Rewrite/restore reports uncertainty | New file may be active; instance unhealthy |
| Backup publication fails | Backup fails | Active journal unchanged |
| Restore source invalid | Restore fails | Active journal unchanged |

## 20. Completion criteria

The implementation is conformant only when all of the following are true:

- [ ] Public API and implementation semantics agree.
- [ ] Version-1 bytes are stable, documented, and golden-tested.
- [ ] All length, size, offset, and sequence arithmetic is overflow-safe.
- [ ] Append reports the real durable commit boundary.
- [ ] Uncertain outcomes poison the live instance and require reconciliation.
- [ ] The process lease is acquired before any journal access and survives atomic data-file replacement.
- [ ] Replay validates before exposing records and remains bounded to one record.
- [ ] Only an incomplete final tail is automatically repairable.
- [ ] Recovery preserves a durable, non-overwriting copy before truncation.
- [ ] Rewrite, backup, and restore are staged and safely published.
- [ ] Platform-specific resource cleanup and durability paths are covered.
- [ ] No callback, diagnostic, or metric leaks payload contents.
- [ ] Tests are registered, executed, and reported with reproducible evidence.
- [ ] Documentation and CMake registration match the actual supported implementation.

A README cannot make an implementation conformant. It defines the required behavior and the evidence needed to demonstrate it. Any unimplemented or untested item remains a gap until code and test evidence establish otherwise.

---

## 21. Related source-of-truth files

- `include/GPlatform/Events/EventJournal.hpp` — public API, limits, status types, and object state.
- `include/GPlatform/Events/EventJournal.hpp.md` — normative public contract for consumers.
- `tests/EventJournalTests.cpp` — direct journal behavior, locking, recovery, corruption, and replay-buffer coverage.
- `tests/EventDurabilityTests.cpp` — integration of durable publication/replay through EventBus and EventOutbox.
- `tests/CMakeLists.txt` — test executable registration.
- `CMakeLists.txt` — production source registration, C++ standard, platform dependencies, and build options.
- `benchmarks/EventJournalBenchmarks.cpp` — durable append, startup scan, and replay measurement.
- `src/EventCheckpointStore.cpp`, `src/EventAuditStore.cpp`, and `src/EventOutbox.cpp` — representative higher-level consumers that own payload meaning and state reconstruction.

These files form the implementation and verification context. This document remains specifically about the responsibilities and guarantees of `EventJournal.cpp`; it does not redefine the contracts of those neighboring systems.
