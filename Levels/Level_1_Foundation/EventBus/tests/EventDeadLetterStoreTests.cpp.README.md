# EventDeadLetterStoreTests.cpp — Normative Verification Specification

> **Document type:** Target-state test contract (normative specification).
>
> **Test under specification:** `Levels/Level_1_Foundation/EventBus/tests/EventDeadLetterStoreTests.cpp`
>
> **Owner:** Level 1 — Foundation / EventBus.
>
> **System under test:** `GPlatform::Events::EventDeadLetterStore`.
>
> **Primary public contract:** `include/GPlatform/Events/EventDeadLetterStore.hpp`.
>
> **Durable record model:** `DeadLetter` and `MakeDeadLetter` in `DeadLetterQueue.hpp`.
>
> **Persistence dependency:** `EventJournal`.
>
> This document defines what the test must prove when the implementation is production-ready. It is not a line-by-line description of the current test body and does not claim that every requirement below is already implemented or that the suite has passed. A requirement is satisfied only by an executable assertion against observable behavior or durable state, not by a test name, comment, mock expectation, or implementation detail alone.

---

## 1. Mission and verification boundary

A dead-letter store is the durable operational boundary for events whose delivery has failed terminally or exhausted the applicable delivery policy. It must preserve enough event identity, failure context, retry metadata, and approved payload data for an operator or recovery workflow to understand and deliberately redrive the event.

This test must establish that the store:

1. admits only valid, bounded dead-letter records;
2. durably records accepted changes and reconstructs the same logical state after restart;
3. maintains correct in-memory indexes and aggregate accounting;
4. enforces record-count and payload-byte quotas without corrupting existing records;
5. applies classification-based payload redaction before persistence;
6. provides deterministic filtering and bounded pagination;
7. records administrative and redrive actions in a separate durable audit journal;
8. invokes user-supplied redrive work without holding the store mutex;
9. preserves the original record on failed, throwing, conflicting, or incompletely committed redrive;
10. applies retention and compaction with recoverable backups;
11. reports logical and physical storage metrics consistently; and
12. fails closed when durable state is malformed or cannot be safely recovered.

### 1.1 What this test owns

This executable owns the observable contract of `EventDeadLetterStore`, including the integration between its logical state and its two `EventJournal` instances:

- primary journal: the dead-letter record history at the supplied path;
- audit journal: the redrive/administration history at the same path with the `.redrive` suffix.

It may exercise EventJournal through the store to verify persistence, restart, backup, restore, and failure propagation at the store boundary.

### 1.2 What this test does not own

Do not duplicate the exhaustive responsibilities of other tests:

| Concern | Owning verification |
|---|---|
| Journal framing, magic/version, CRC, sequence continuity, low-level torn-tail recovery, process lock mechanics, and atomic file replacement | `EventJournalTests.cpp` |
| General event delivery, listener failure isolation, and conversion of a failed delivery into a dead letter | `EventFailureRecoveryTests.cpp` and delivery/failure-handler tests |
| General event audit-store authorization and cursor semantics | `EventAuditStoreTests.cpp` |
| Retry-delay calculation and scheduling | `EventRetrySchedulerTests.cpp` and retry-policy tests |
| Binary parser fuzzing and broad property-based input generation | `EventBinaryFuzz.cpp` and `EventBinaryPropertyTests.cpp` |
| Repository-wide build policy and test registration | EventBus CMake files |

This test must still verify that the dead-letter store responds correctly to the public outcomes exposed by these dependencies. It must not reimplement their internals or assert undocumented private behavior.

---

## 2. Architecture, dependencies, and invariants

### 2.1 Public data contract

A `DeadLetter` carries the following logical data, all of which must be preserved on an accepted record unless an explicit redaction rule applies:

- `id`, `type`, `reason`, `attempts`, and `failedAt`;
- `payload`, `payloadRedacted`, and `originalPayloadBytes`;
- `source` and `schemaVersion`;
- `tenantId`, `workspaceId`, `projectId`, and `partitionKey`;
- `traceId`, `correlationId`, `traceIdHex`, `spanId`, and `parentSpanId`;
- `failureCategory`;
- `classification`; and
- all retry-policy fields: `maxAttempts`, `initialDelay`, `maxDelay`, `multiplier`, and `jitterRatio`.

A round-trip test must compare every field, not merely the ID, type, or record count. Equality of retry policies must compare their individual fields.

### 2.2 Store invariants

At every externally observable stable point:

- `Size()` equals the number of active logical records.
- Each active EventId identifies at most one record.
- The type index contains exactly the IDs of active records of that type.
- Every active ID in the type index resolves to an active record of the same type.
- `retainedPayloadBytes` equals the sum of the payload byte lengths actually retained by active records. Redacted payloads contribute zero.
- Replacing an existing ID adjusts payload accounting by subtracting the old retained payload before adding the new one.
- Erasing or successfully redriving a record removes it from the primary map, type index, and payload-byte total exactly once.
- A rejected write leaves all pre-existing logical records and indexes unchanged.
- Restart reconstruction produces the same active records, type-index results, payload accounting, and audit history as the committed journal history.

The test must validate these invariants through public queries, snapshots, metrics, and reopen behavior. It must not inspect private containers.

### 2.3 Thread-safety boundary

Public operations that access mutable store state must be serialized or otherwise provide a documented consistent snapshot. Tests must not depend on a particular thread schedule. Where a test starts worker threads, it must join every worker before inspecting results or destroying the store.

The redrive callback is user code and must execute outside the store mutex. A callback must be able to call safe read-only store operations without deadlocking. A test should use a bounded synchronization primitive or timeout to prove this property rather than relying on a test that could hang forever.

The store mutex protects in-process state; the EventJournal process lease protects the journal path across processes. These are different guarantees and must not be conflated.

---

## 3. Fixture design and isolation

### 3.1 Unique temporary directory per scenario

Every independent scenario must own a unique directory under `std::filesystem::temp_directory_path()`. Do not use a shared fixed filename such as `gplatform-deadletters.bin` across concurrently running tests or test processes.

A fixture should:

1. create a process-unique or random directory;
2. keep the primary journal, `.redrive` journal, `.lock` files, backups, and staging artifacts inside it;
3. expose the paths explicitly to the test;
4. clean the directory through RAII, including on assertion-independent exception paths; and
5. tolerate files that were already removed.

If a test verifies a backup, it must inspect the backup before fixture cleanup. Cleanup must never run while a store object still owns the journal process lock.

### 3.2 Deterministic time

Use explicit timestamps and a controlled `now` argument for retention tests. Avoid sleeps and assertions whose outcome depends on wall-clock scheduling.

For metrics that necessarily use the current clock, assert stable inequalities and non-negativity, not an exact millisecond value.

### 3.3 Small explicit options

Use deliberately small options for boundary tests:

- `maxEntries` small enough to reach the count limit quickly;
- `maxPayloadPerLetter` small enough to test one-record rejection;
- `maxPayloadBytes` small enough to test aggregate admission;
- `maxAuditRecords` small enough to force audit-history trimming;
- a positive retention window selected for the scenario; and
- a payload-persistence classification ceiling selected explicitly.

Use separate fixtures for unrelated option boundaries. Do not let one test's quota or retention state influence another test.

### 3.4 Builders and assertions

Provide small helpers for:

- creating a fully populated valid `DeadLetter` with unique ID and distinctive field values;
- creating deterministic payload bytes;
- comparing every logical field;
- reading a file as bytes for redaction/leakage checks;
- checking audit action sequences for a specific ID;
- asserting a complete metrics snapshot; and
- verifying that a rejected operation preserves a pre-operation snapshot and metrics.

Helpers must keep the key invariant visible at the call site. Avoid a generic helper that turns a meaningful assertion into an opaque boolean.

---

## 4. Construction and option validation

The constructor must reject invalid configurations before accepting operations. Verify at least:

| Configuration | Required outcome |
|---|---|
| `maxEntries == 0` | Reject construction |
| `maxPayloadBytes == 0` | Reject construction |
| `maxPayloadPerLetter == 0` | Reject construction |
| `maxPayloadPerLetter` above the supported per-record ceiling | Reject construction |
| `maxPayloadBytes < maxPayloadPerLetter` | Reject construction |
| `maxAuditRecords < 2` | Reject construction |
| Non-positive retention | Reject construction |
| Invalid `maxPersistedPayloadClassification` enum value | Reject construction |
| Empty or unusable journal path | Fail construction with a diagnostic exception |
| Existing valid primary and audit journals | Reconstruct state |
| Existing corrupt journal | Fail closed; do not silently start empty |

For each invalid option, assert that construction fails with the documented exception category. Do not require exact platform-dependent filesystem error strings.

A failed construction must not silently truncate, replace, or delete existing journal contents.

---

## 5. Admission, validation, replacement, and quotas

### 5.1 Valid admission

For a valid record, `Put` must return true, `Size()` must increase by one, and `Snapshot()` or `List()` must expose the complete accepted record. After destroying and reopening the store, the record must still exist with all persisted fields intact.

### 5.2 Input validation

The test must reject invalid records, including:

- zero/invalid EventId;
- empty event type;
- event type, reason, source, tenant, workspace, project, partition, trace, span, or failure-category fields exceeding their documented bounds;
- zero schema version;
- invalid retry policy;
- retry multiplier outside the accepted range;
- invalid classification enum value;
- payload larger than `maxPayloadPerLetter`;
- a redacted record that still contains payload bytes; and
- a redacted record with an invalid/zero original payload length when the contract requires a nonzero original length.

Every rejected `Put` must leave the active snapshot, size, indexes, and retained-byte metric unchanged. The test should include one boundary-value case at the maximum accepted size and one just beyond it for each meaningful size limit.

### 5.3 Replacing an existing ID

The same EventId may be updated only according to the store's documented upsert semantics. When replacement is accepted:

- the new record replaces the old logical value;
- the record count does not increase;
- the old type-index entry is removed if the type changed;
- the new type-index entry is present;
- retained payload bytes reflect only the replacement payload; and
- reopening produces the replacement value, not both versions.

If replacement is rejected, the original record remains intact. Duplicate-ID behavior must be explicit and tested; do not leave it to incidental map assignment behavior.

### 5.4 Entry-count quota

With `maxEntries = N`:

1. admit exactly N distinct records;
2. verify all N are queryable;
3. reject the next distinct record;
4. verify the rejected record did not evict an older record;
5. verify size remains N; and
6. reopen and verify the same N records.

An update to an existing ID must be tested separately from a new-ID admission at capacity.

### 5.5 Per-record and aggregate payload quotas

Test independently:

- payload exactly at `maxPayloadPerLetter`;
- payload one byte above the per-letter ceiling;
- aggregate payload exactly at `maxPayloadBytes`;
- an additional payload that would exceed the aggregate ceiling by one byte;
- replacement that reduces payload usage;
- replacement that increases usage but remains within quota; and
- replacement that would exceed quota.

Rejected admissions must not partially append a durable record or alter accounting. After reopen, `Metrics().retainedPayloadBytes` must equal the actual retained payload total.

---

## 6. Classification and payload redaction

The configured `maxPersistedPayloadClassification` is a persistence ceiling. A record whose classification is more restrictive than the ceiling must have its payload removed before it is serialized.

The test must cover all valid classifications on both sides of the configured ceiling, including the default Internal ceiling:

- Public payload remains available under the default Internal ceiling.
- Internal payload remains available under the default Internal ceiling.
- Confidential payload is redacted under the default Internal ceiling.
- Restricted payload is redacted under the default Internal ceiling.
- A deliberately higher ceiling permits only the classifications the configured policy explicitly allows.

For every redacted record, assert:

- `payloadRedacted == true`;
- `payload.empty()`;
- `originalPayloadBytes` equals the original byte count;
- metadata fields remain unchanged unless a separate documented policy says otherwise;
- the returned record after reopen has the same redaction state; and
- distinctive payload sentinel bytes are absent from the primary journal and any audit detail.

For every retained-payload record, assert byte-for-byte payload equality after reopen and `payloadRedacted == false`.

Redaction must not mutate a caller-owned object before or after `Put`. Test the caller's original record after passing it by value/move according to the call site.

Never put credentials, real customer data, production payloads, or secrets in fixtures. Use synthetic sentinel bytes and strings.

---

## 7. Durable recovery and compatibility

### 7.1 Primary journal replay

The store must rebuild active state by replaying the primary journal in order:

- `DeadLetterPut` adds or replaces the identified record;
- `DeadLetterErase` removes the identified record if present;
- unknown record types or malformed payloads fail recovery;
- invalid field lengths, enum values, retry policies, payload lengths, and trailing bytes fail recovery;
- replayed state must obey configured count and payload ceilings; and
- the type index and payload accounting must be rebuilt from the final active set.

The store must not silently skip a malformed complete record and continue with a partial view.

### 7.2 Legacy record compatibility

The decoder currently recognizes a legacy dead-letter record representation in addition to the current versioned representation. Tests must retain a known-good legacy fixture and prove:

- the legacy record decodes to the expected logical fields;
- the absence of newer metadata receives only documented defaults;
- malformed legacy lengths are rejected;
- a valid legacy journal can be reopened repeatedly; and
- compaction/rewrite migrates the active logical record into the current encoding without losing fields represented by the legacy format.

Do not create a legacy fixture by asking the current encoder to write it. The fixture must represent the old bytes independently so that a regression in the current encoder cannot make the compatibility test pass accidentally.

### 7.3 Restart invariance

For a mixed history of Put, replacement, Erase, Retry success/failure, and audit actions:

1. capture the final active snapshot, filtered pages, metrics, and audit history;
2. destroy all store instances;
3. reopen the same paths;
4. compare the reconstructed state with the captured state; and
5. reopen a second time to verify idempotent reconstruction.

The physical journal sequence is owned by EventJournal and may change after rewrite/compaction. Do not treat physical sequence numbers as stable dead-letter IDs.

### 7.4 Corruption boundary

At the store boundary, verify that invalid logical records or unknown journal record types cause construction/recovery to fail closed. EventJournalTests owns exhaustive framing and checksum corruption matrices; this test should use a small number of representative corrupt primary and audit histories to prove that the store does not convert a dependency failure into an empty store.

An incomplete tail that EventJournal repairs under its explicit recovery contract is different from a complete malformed record. Do not expect the store to silently repair arbitrary corruption.

---

## 8. Query, filtering, indexing, and pagination

### 8.1 Snapshot

`Snapshot()` must return a stable value snapshot of all active records. The test must verify:

- no erased record is present;
- no duplicate EventId is present;
- every active record is present exactly once;
- returned values do not mutate the store when the caller edits its copy; and
- ordering is deterministic and documented.

If ordering is based on EventId/map order, assert that contract. Do not assume insertion order unless the API explicitly guarantees it.

### 8.2 Filters

Exercise each `DeadLetterFilter` field independently and in combinations:

- exact event type;
- minimum attempts, inclusive;
- maximum attempts, inclusive;
- failed-after boundary, inclusive;
- failed-before boundary, exclusive; and
- combined type, attempts, and time constraints.

Use records that sit immediately before, exactly on, and immediately after each time boundary. Include equal timestamps and different IDs to prove deterministic ordering.

### 8.3 Indexed type lookup

The type index must return the same logical result as a full scan:

- several records of one type;
- records of other types interleaved by ID;
- removal of one record;
- replacement that changes type;
- removal of the final record for a type; and
- reopen/rebuild of the index.

A stale index entry must never produce a missing-key exception, duplicate result, or unrelated record. A missing index entry must never hide a valid record.

### 8.4 Bounded pagination

For a result set larger than the requested page size, assert:

- `totalMatches` is the total number of matching records, not merely the page size;
- `offset` is reflected accurately;
- each page contains no more than `limit` records;
- pages do not overlap when offsets are advanced correctly;
- all matching records can be traversed exactly once;
- `hasMore` is true only when another matching item exists beyond the returned page;
- the final page has `hasMore == false`;
- offset beyond the end returns an empty page;
- zero limit returns an empty, bounded page without scanning/allocating an unbounded result; and
- type-filtered paging agrees with unfiltered paging followed by equivalent filtering.

Do not use overflow-prone test offsets. The implementation must avoid arithmetic overflow when calculating page boundaries for very large offsets and limits.

---

## 9. Administrative erase and durable audit history

### 9.1 Erase semantics

For an existing ID, `Erase` must:

1. durably record an erase-requested audit entry;
2. append the primary durable erase record;
3. remove the record from active memory and all indexes; and
4. durably record erase completion.

Assert the active state and audit history after each successful operation and after restart.

For an unknown ID or invalid ID, verify the documented no-op/rejection behavior and ensure no unrelated record changes.

### 9.2 Failure boundaries

Use deterministic EventJournal fault injection where the public seam permits it, or a controlled filesystem failure fixture, to test:

- failure to append the request audit entry;
- failure to append the primary erase record;
- failure to append the completion audit entry after the primary erase committed;
- audit-journal rewrite failure during audit trimming; and
- primary journal failure before durable deletion.

The test must distinguish whether the primary record was actually removed from whether the audit entry was committed. It must not assert an all-or-nothing cross-journal transaction unless the implementation explicitly provides one. If the two journals cannot commit atomically, the partial outcome must be documented, observable, and recoverable without inventing a false success audit.

### 9.3 Audit history retention

The audit history is bounded by `maxAuditRecords`. Verify:

- the configured limit is never exceeded after a successful append;
- trimming retains the intended newest portion in stable order;
- an audit append that cannot be committed is not reported as committed;
- reopening reconstructs the retained audit sequence; and
- `AuditSnapshot(offset, limit)` is bounded, stable, and handles zero/out-of-range inputs.

Audit retention must not change the active dead-letter set.

---

## 10. Redrive / Retry behavior

The method name `Retry` represents an administrative redrive callback, not the retry scheduler. The callback decides whether the supplied dead letter was successfully processed. The store owns audit recording and conditional removal of the original record.

### 10.1 Invalid requests

Reject an invalid EventId or empty callback without invoking user code, changing active records, or creating misleading success history.

### 10.2 Successful redrive

For a callback returning true:

1. the callback receives a complete value copy of the current record;
2. a `redrive_started` audit event is durably recorded before callback invocation;
3. the callback executes without the store mutex held;
4. the store confirms that the original record is still present and unchanged;
5. a `redrive_succeeded` audit event is durably recorded;
6. a primary erase record is durably appended; and
7. the original record is removed from active memory and indexes.

After restart, the record remains absent and its redrive history remains queryable.

### 10.3 Callback returns false

For a callback returning false:

- `Retry` returns false;
- the original record remains active and unchanged;
- payload accounting and type index remain unchanged;
- `redrive_started` and `redrive_failed` are present when their writes succeeded;
- no primary erase is written; and
- restart preserves the original record and audit evidence.

### 10.4 Callback throws

Test both `std::exception` and a non-standard exception. The exception must not escape the store boundary. The operation must return false, preserve the original record, and attempt to record a failed redrive with a bounded, safe diagnostic.

Exception text is untrusted input. It must be length-bounded, must not leak secrets, and must not be allowed to make the audit journal record invalid.

### 10.5 Concurrent modification conflict

Block the callback after it receives its copy. While it is blocked, update or erase the same EventId through another valid operation. Then release the callback with a success result.

The store must detect that the original record no longer matches the copy supplied to the callback. It must not erase a newer replacement or resurrect an already erased record. It must record a `redrive_conflict` outcome when audit persistence is available and return false.

### 10.6 Callback reentrancy and lock ordering

A callback should call `Size()`, `Snapshot()`, or a documented safe read method on the same store. It must complete within a bounded timeout. This proves the callback is not invoked while the store mutex is held.

Do not call a mutating method from a callback unless the exact reentrancy contract permits it. The conflict test should coordinate mutation from a separate thread.

### 10.7 Audit-history semantics

`RedriveHistory(id)` must return only redrive-related actions for that ID, in stable audit order. It must not include unrelated erase or retention entries. Verify the expected lifecycle for:

- success;
- callback false;
- standard exception;
- unknown exception;
- concurrent modification conflict;
- failure to persist the initial audit entry;
- failure to persist success audit after callback success; and
- failure to persist primary erase after callback success.

A successful callback is not by itself proof that the durable record was removed. If removal cannot be durably committed, the original record must remain available and the outcome must communicate the partial failure.

---

## 11. Retention, backup, restore, and compaction

### 11.1 Age-based retention

For `ApplyRetention(backupPath, maxAge, maxEntries, now, error)`, verify:

- non-positive age is rejected;
- zero entry limit is rejected;
- records strictly older than `now - maxAge` are eligible for removal;
- the exact cutoff follows the documented comparison rule;
- records at or newer than the cutoff remain unless removed by the count limit;
- the supplied `now` controls the decision, not a hidden wall-clock read;
- a backup is created before destructive mutation;
- each deleted record receives a retention audit entry;
- each primary erase is durable before the in-memory record is removed; and
- the final compacted primary journal reopens to exactly the retained set.

### 11.2 Count-based retention

When active records exceed `maxEntries`, remove the oldest records by `failedAt`, using EventId as a deterministic tie-breaker for equal timestamps.

Test timestamps inserted out of order. Verify that the newest allowed records remain, that the correct number is removed, and that the ordering does not accidentally depend on map insertion or ID order.

### 11.3 Combined age and count policy

Use a dataset where some records are age-expired and additional records must be removed by count. Verify the union of removals contains no duplicate deletion and leaves the exact expected retained set.

### 11.4 Backup contract

A successful retention or compaction backup must exist at the requested path and contain the pre-operation primary journal state. Verify restoration by:

1. applying retention or compaction;
2. opening a separate store only after the original store is safely closed or the same store's documented restore method is used;
3. restoring the backup;
4. reopening/reloading;
5. asserting the pre-operation logical record set and payload accounting are recovered.

Backup path collisions must fail safely rather than silently overwrite an unrelated backup, if that is the underlying EventJournal contract. The test should not assume a backup exists when backup creation returned false.

### 11.5 Restore failure

A missing, unreadable, malformed, or incompatible backup must fail with a useful error. Failed restore must not leave the live in-memory maps and indexes inconsistent with the primary journal on disk. After a failed restore, the store must either remain usable with its previous state or explicitly become unusable; the behavior must be deterministic and tested.

### 11.6 Compaction

For `Compact(backupPath, error)`:

- backup is created before rewriting;
- the compacted journal contains one current Put record per active logical record;
- erased/replaced historical entries are not reintroduced;
- audit history remains separate and unchanged;
- reopening yields the same active records and metrics;
- physical file size is measured from the actual primary journal; and
- a failed rewrite does not silently publish a partial snapshot.

Compaction must not reset EventIds or modify the logical dead-letter contents.

### 11.7 Partial failure and recovery

Inject failures at backup, append, audit append, and rewrite boundaries where possible. For each failure, state which durable actions may already have committed and assert that reopening gives a coherent, explainable state. Do not claim atomicity across the primary and audit journals unless a transactional protocol actually guarantees it.

---

## 12. Metrics and storage observability

### 12.1 Logical metrics

Verify:

- `activeRecords == Size()`;
- `retainedPayloadBytes` equals the exact sum of active retained payload bytes;
- `auditRecords` equals the current retained audit history size;
- `oldestRecordAgeMs` is zero for an empty store;
- `oldestRecordAgeMs` is non-negative for a non-empty store; and
- after removing the oldest record, the reported oldest age corresponds to the next-oldest active record within a reasonable clock tolerance.

Metrics must remain consistent after Put, replacement, Erase, Retry, retention, compaction, restore, and reopen.

### 12.2 Physical metrics

`StorageMetrics()` describes the primary journal. `Metrics().journal` must agree with it at a stable point. `Metrics().auditJournal` describes the audit journal and must not be mistaken for primary storage.

Compare reported file bytes with `std::filesystem::file_size` only when the file exists and no concurrent writer is mutating it. Do not infer logical record count from physical file size.

### 12.3 Metrics must not mutate state

Repeated metric reads must not append journal records, alter timestamps, trim history, or change the active snapshot.

---

## 13. Security, privacy, and operational safety

Tests must establish that:

- payload redaction is performed before durable serialization;
- a redacted payload's original bytes are not recoverable from the primary journal;
- audit entries contain only bounded operational details, not event payloads;
- exception details are bounded and treated as untrusted;
- no fixture contains a real credential, token, customer payload, or production identifier;
- tenant/workspace/project/partition and tracing metadata round-trip exactly when permitted;
- classification is preserved and cannot be silently downgraded;
- corrupt data fails closed rather than being accepted as a partial record;
- quotas bound memory and disk growth at the store's logical admission boundary; and
- filesystem paths used by tests remain inside their unique temporary directory.

The store is not an authorization service. Do not invent principal-based access-control expectations for this class unless such a public API is added. Administrative access control belongs to the layer that exposes these operations to operators.

---

## 14. CMake and CTest integration

The test executable is declared by:

`Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`

The current test inventory uses the target name `EventDeadLetterStoreTests`, links `GPlatform::Events`, compiles as C++20, keeps assertions enabled with `-UNDEBUG` or `/UNDEBUG`, applies the selected EventBus sanitizer helper, and registers:

`GPlatform.Events.EventDeadLetterStoreTests`

The contract must remain:

1. the test is an independent executable, not part of the production static library;
2. it links the public `GPlatform::Events` target rather than duplicating production sources;
3. it is built only under `GPLATFORM_EVENTS_BUILD_TESTS`;
4. it uses the same C++ standard as the public EventBus contract;
5. assertions remain active in all configurations used to verify behavior;
6. compiler warning and sanitizer flags are applied consistently with the module's other tests;
7. CTest registration is stable and namespaced;
8. the executable does not require a network service, external credentials, or a developer-specific path; and
9. no test modifies repository source files or persistent user data.

Do not add a separate CMake target solely for this README. If test responsibilities are split into additional executables in the future, update both the target inventory and this specification in the same change.

---

## 15. Recommended test organization

The test may remain a single executable while the contract is compact. As coverage grows, organize cases into clearly named functions or sections rather than one enormous `main` body.

A useful logical suite is:

| Group | Required cases |
|---|---|
| Construction | valid options, each invalid option, missing/corrupt journals |
| Admission | valid Put, full-field round trip, validation, replacement |
| Quotas | entry count, per-record payload, aggregate payload, replacement accounting |
| Classification | Public/Internal retained payload, Confidential/Restricted redaction, custom ceiling, byte-leak check |
| Recovery | restart, legacy format, malformed record, audit replay |
| Query | Snapshot, type index, attempts, time boundaries, pagination |
| Administration | Erase success, unknown ID, audit order, audit failure boundaries |
| Redrive | success, false, standard exception, unknown exception, conflict, callback reentrancy |
| Retention | age, count, combined limits, deterministic ties, configured retention |
| Backup/compaction | backup contents, restore, compacted reopen, failure recovery |
| Metrics | active count, payload bytes, audit count, oldest age, physical file bytes |
| Concurrency | concurrent Put/read, callback lock release, concurrent update/redrive conflict |

Each case should create its own fixture or an explicitly shared fixture with a documented reason. A test must not rely on another test having run first.

---

## 16. Failure-injection matrix

The store depends on two journals, so tests must distinguish primary-state and audit-state failures.

| Failure point | Required observable result |
|---|---|
| Primary Put append rejected | Put returns false; no new active record or payload accounting |
| Primary Put durability uncertain | No false success; subsequent behavior follows EventJournal health contract |
| Initial redrive audit append fails | Callback is not invoked; original remains |
| Redrive callback returns false | Original remains; failed audit attempted |
| Redrive callback throws | Exception contained; original remains |
| Record changes during callback | Conflict detected; newer/current record is not erased |
| Redrive success audit append fails | No primary erase; original remains |
| Primary erase after redrive success fails | Original remains; partial outcome audited when possible |
| Erase request audit fails | No primary deletion |
| Primary erase fails after request audit | Record remains; failure is observable |
| Retention backup fails | No destructive retention mutation |
| Retention audit append fails | No silent success; partial progress is recoverable and reported |
| Retention primary append fails | Do not remove the corresponding in-memory record as though durable |
| Compaction rewrite fails before replacement | Previous journal remains authoritative |
| Restore fails | No inconsistent memory/disk state is exposed |
| Audit journal corrupt | Construction fails closed; primary records are not silently discarded |

If the current fault-injection API cannot deterministically reach a boundary, document that limitation rather than using flaky permission tricks or timing races. Add a narrow test seam only when it preserves the production contract and is justified by the failure mode.

---

## 17. Test quality requirements

- Every test must have a descriptive name or a nearby comment that identifies the invariant being protected.
- Every meaningful failure branch must assert both the return result and the resulting state.
- Restart tests must destroy the original store object before reopening the same journal path.
- Tests must not rely on the order in which unrelated tests run.
- Tests must not use sleeps to manufacture ordering or retention conditions.
- Tests must not share fixed temporary filenames.
- Tests must not catch and ignore unexpected exceptions.
- Tests must not use `assert` expressions with side effects that disappear under `NDEBUG`; the CMake target must keep assertions enabled, and the test must not hide setup operations inside assertion expressions.
- Every thread must be joined, and every blocking wait must have a finite timeout.
- File cleanup must tolerate errors and must not delete a journal while its EventJournal lock is still held.
- Tests must be deterministic on Windows and supported POSIX platforms.
- Tests must not require a specific filesystem timestamp resolution.
- Tests must compare logical state, not undocumented binary implementation details owned by EventJournal.
- Any intentional platform skip must be visible and must not be reported as a pass.

---

## 18. Local verification commands

Run these commands from the repository root in a build directory outside the source tree. They are reference commands for a developer; this document does not execute them.

### Configure and build the EventBus test suite

```powershell
cmake -S . -B build/events-tests -DGPLATFORM_BUILD_TESTS=ON
cmake --build build/events-tests --config Debug --target EventDeadLetterStoreTests
```

### Run only this test

```powershell
ctest --test-dir build/events-tests -C Debug --output-on-failure -R "^GPlatform\\.Events\\.EventDeadLetterStoreTests$"
```

### Run the complete EventBus suite

```powershell
ctest --test-dir build/events-tests -C Debug --output-on-failure -R "^GPlatform\\.Events\\."
```

### AddressSanitizer profile where supported

```powershell
cmake -S . -B build/events-deadletter-asan -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_SANITIZER=ADDRESS
cmake --build build/events-deadletter-asan --config Debug --target EventDeadLetterStoreTests
ctest --test-dir build/events-deadletter-asan -C Debug --output-on-failure -R "^GPlatform\\.Events\\.EventDeadLetterStoreTests$"
```

### ThreadSanitizer profile where supported

```powershell
cmake -S . -B build/events-deadletter-tsan -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_SANITIZER=THREAD
cmake --build build/events-deadletter-tsan --config Debug --target EventDeadLetterStoreTests
ctest --test-dir build/events-deadletter-tsan -C Debug --output-on-failure -R "^GPlatform\\.Events\\.EventDeadLetterStoreTests$"
```

ThreadSanitizer is not supported by every compiler/platform combination. Use only a toolchain accepted by the EventBus CMake configuration. Do not combine incompatible sanitizer runtimes.

A successful build proves compilation and linkage only. A successful CTest run proves only the cases actually present and executed. It does not establish that every normative case in this document has been implemented.

---

## 19. Current implementation snapshot and known coverage boundary

At the time this specification is introduced, the existing test source already exercises important paths:

- primary-journal persistence and reopen;
- basic erase and empty-store reopen;
- age-based and count-based retention;
- retention backup and restore;
- compaction and physical storage metrics;
- type-filtered paging and attempt filtering;
- redrive callback false, exception, and success;
- redrive history after restart;
- administrative erase and audit snapshots;
- entry-count, per-record payload, and aggregate payload quotas;
- diagnostic metadata and retry-policy persistence;
- Confidential payload redaction and Public payload retention; and
- configured retention.

These existing cases are a baseline, not proof of complete coverage. In particular, the test must be expanded or strengthened to establish the full contract above, especially:

- unique per-test temporary directories and reliable RAII cleanup;
- validation of every option and every persisted field;
- duplicate-ID replacement and type-index/accounting correctness;
- exact filter boundaries, zero-limit behavior, and pagination overflow safety;
- independent audit-journal recovery and corruption behavior;
- legacy-format compatibility fixtures;
- deterministic failure injection at primary/audit commit boundaries;
- callback reentrancy and concurrent modification conflict;
- durable outcomes when a callback succeeds but audit or primary deletion fails;
- retention cutoff/tie semantics and combined age/count limits;
- restore/compaction failure invariants; and
- concurrency tests that prove consistency without depending on scheduling.

This section is a coverage assessment of the source at the time of writing. It must be updated whenever the test changes. Do not describe an item as covered merely because the production implementation contains the corresponding method.

---

## 20. Acceptance criteria

The test is considered complete only when all applicable items below are demonstrated by executable cases:

- [ ] Construction validates every option and fails closed on unusable durable state.
- [ ] Every accepted DeadLetter field round-trips exactly, subject only to explicit redaction.
- [ ] Invalid IDs, strings, schema versions, classifications, retry policies, and payload sizes are rejected.
- [ ] Existing-ID replacement has explicit semantics and preserves count, index, and byte-accounting invariants.
- [ ] Entry-count, per-record, and aggregate payload quotas are enforced without evicting valid records.
- [ ] Classification redaction occurs before persistence and is verified against journal bytes.
- [ ] Primary and audit journals reconstruct deterministically after restart.
- [ ] Legacy record compatibility is verified using independent fixture bytes.
- [ ] Snapshot, filters, type index, and bounded pagination return correct, deterministic results.
- [ ] Erase produces the documented durable audit lifecycle and consistent active state.
- [ ] Redrive success removes only the unchanged original record after durable audit and erase steps.
- [ ] False/throwing/conflicting redrive preserves the original or newer record.
- [ ] Callback execution is outside the store mutex and bounded against deadlock.
- [ ] Audit history remains bounded and recoverable.
- [ ] Age and count retention use deterministic boundaries and ordering.
- [ ] Retention and compaction create recoverable backups and preserve logical state on success.
- [ ] Restore and all injected failures leave a coherent, explicitly reported state.
- [ ] Logical and physical metrics match their documented meanings.
- [ ] Tests are isolated, deterministic, portable, and safe under parallel CTest execution.
- [ ] The executable remains correctly registered under `GPlatform.Events.EventDeadLetterStoreTests`.
- [ ] The focused test and relevant EventBus suite pass in the supported local build configuration.

---

## 21. Maintenance and change-control rule

Any change to `EventDeadLetterStore.hpp`, `EventDeadLetterStore.cpp`, `DeadLetterQueue.hpp`, the primary/audit journal record contract, retention semantics, quota defaults, classification policy, redrive behavior, or the CMake test target must trigger a review of this specification.

Update this document in the same change whenever the test inventory, expected observable behavior, fixture requirements, or verification commands change.

The implementation defines what the program currently does. This document defines the behavior the test suite is required to prove. If they disagree, do not rewrite the specification merely to describe a defect as correct. Resolve the contract deliberately, implement the required behavior, and add an assertion that would fail if the regression returned.
