# EventOutboxTests.cpp — Normative Test Specification

> **Document type:** Normative test contract, verification matrix, and maintenance guide  
> **Product:** GPlatform  
> **Level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Test source:** `tests/EventOutboxTests.cpp`  
> **Public API under test:** `include/GPlatform/Events/EventOutbox.hpp`  
> **Primary implementation:** `src/EventOutbox.cpp`  
> **Durability primitive:** `include/GPlatform/Events/EventJournal.hpp` / `src/EventJournal.cpp`  
> **Build registration:** `tests/CMakeLists.txt`  
> **CTest name:** `GPlatform.Events.EventOutboxTests`  
> **Language baseline:** C++20

This document defines what the EventOutbox test suite is required to prove. It is a forward-looking, normative specification: the intended contract is authoritative here, not the accidental behavior of a particular implementation or the current number of assertions in the test source. A test passing is evidence only for the behavior it actually exercises.

---

## 1. Purpose and quality bar

`EventOutboxTests.cpp` is the focused contract suite for the durable local outbox. It must prove that accepted event records, retry state, acknowledgement state, expiry state, and retained identities behave correctly across process-object destruction and reconstruction.

The suite must protect the boundary between a producer accepting an event locally and a later delivery coordinator attempting to send it. It must make data-loss, duplicate-admission, corrupt-recovery, and retention regressions observable.

The suite is not a transport test, a distributed-consensus test, a business-transaction test, or a general EventBus integration suite. It tests the Outbox public contract and its persistence boundary. Transport and retry-worker orchestration belong to their respective suites, with only narrow cross-checks where an Outbox state transition is essential.

The suite must be:

- deterministic, with explicit timestamps and controlled synchronization;
- isolated, with a unique temporary journal per test case;
- restart-oriented, not limited to in-memory assertions;
- failure-aware, proving both accepted and rejected transitions;
- data-preserving, checking complete event equality rather than only record counts;
- safe to run repeatedly and concurrently with unrelated test processes;
- independent of network access, external services, wall-clock sleeps for correctness, and test execution order.

## 2. Architectural ownership and dependency boundary

The Outbox is owned by Level 1 EventBus. Its tests must link the owning EventBus target and exercise the public API exposed by `EventOutbox.hpp`.

The Outbox owns:

1. durable append of accepted event envelopes;
2. reconstruction of pending events and retry metadata;
3. per-journal EventId admission and duplicate decisions;
4. durable acknowledgement and expiry transitions;
5. bounded retention of acknowledged/expired identities;
6. retention compaction and maintenance-health reporting;
7. stable value snapshots of pending events;
8. compatibility with supported historical Outbox journal record formats.

The Outbox does not own network delivery, remote acknowledgement truth, retry-delay calculation, retry scheduling policy, dead-letter policy, application database transactions, encryption-at-rest, or application-specific payload interpretation. Tests must not accidentally make these responsibilities part of the Outbox contract.

No dependency on Levels 2–10, editor services, project databases, asset systems, rendering, or UI code may be introduced to test an Outbox behavior. Event payloads are opaque bytes.

## 3. Guarantees the suite must establish

### 3.1 Durable local acceptance

A successful append is the local acceptance boundary. Once the append reports success, destroying the Outbox object and reopening the same journal must recover the event with all persisted envelope fields and payload bytes intact.

Local acceptance is not proof of network transmission, remote receipt, remote processing, or exactly-once external side effects.

### 3.2 At-least-once delivery foundation

An unacknowledged event remains pending after restart and remains eligible for the retry coordinator according to its persisted retry schedule. A crash after a remote side effect but before the local ACK can cause redelivery. Consumers therefore require idempotent handling or their own durable deduplication.

The Outbox must never claim unconditional exactly-once delivery.

### 3.3 Acknowledgement durability

An ACK is a durable state transition. The pending record may be removed from the logical pending set only after the ACK transition has been committed according to the EventJournal durability contract. Reopening must preserve the acknowledged identity for the configured retention interval.

A later optional compaction failure must not retroactively turn an already committed ACK into a failed ACK. Maintenance health reports that separate failure.

### 3.4 Identity and idempotency

The primary identity is nonzero `EventId`, scoped to one Outbox journal. An identical append for a currently pending identity is an idempotent success and must report that no new record was inserted. Reusing an identity for a different logical event is rejected.

An acknowledged or expired identity remains reserved while its tombstone is retained. An identity may become reusable only after the retention policy permits pruning and a successful durable compaction commits that pruning.

The application-level `idempotencyKey` is metadata. It does not replace EventId identity, does not create a global deduplication domain, and must not be confused with retry-attempt identity.

## 4. Test fixture and isolation requirements

Every scenario must own a separate journal path. Use a unique name containing the test case identity and, where needed, a process-unique suffix. Do not share one fixed temporary journal between independent test cases.

A fixture should:

- create a dedicated temporary directory or unique file path;
- remove stale artifacts before use without treating cleanup failure as test success;
- construct the Outbox only after the path is prepared;
- destroy all Outbox and EventJournal objects before inspecting, rewriting, or deleting their files;
- use `std::error_code` for cleanup and explicitly assert or report unexpected cleanup failures;
- clean up journal, lock, temporary rewrite, backup, and recovery artifacts created by the scenario;
- preserve diagnostic artifacts on failure when the test harness supports it, rather than deleting the evidence before reporting;
- avoid fixed global paths that allow parallel test processes to corrupt one another.

Use injected or explicit Unix-millisecond values for expiry and retry semantics. Use `std::chrono::steady_clock` only for measuring bounded test execution and coordinating threads. Do not rely on arbitrary sleeps to prove ordering or state transitions.

Test helpers for binary journal records must be deliberately small, bounds-safe, and independent of the production encoder. A legacy fixture must encode the documented historical format directly; it must not call the current encoder to manufacture a supposedly old record.

## 5. Required event-envelope assertions

For every successful append/recovery round trip, verify all persisted fields, not just EventId and payload length.

The round-trip assertion must cover:

- EventId and non-empty event type;
- source and producer identity;
- tenant, workspace, and project scope;
- channel, partition key, idempotency key;
- trace ID, span ID, parent span ID, and trace flags;
- destination peer and destination topic;
- schema version, correlation ID, causation ID, and producer sequence;
- creation and publication timestamps;
- priority and classification;
- expiry timestamp;
- payload length and every payload byte.

Also verify that Outbox-owned retry fields are reconstructed independently from the original event envelope. A retry update must not mutate the immutable logical event data or payload.

Tests must compare binary payloads byte-for-byte, including zero bytes, high-bit bytes, empty payloads, and payloads containing values that resemble journal markers or text. Never interpret payload bytes as null-terminated strings.

## 6. Normative test matrix

The following matrix defines the minimum behavioral coverage. Each row is a distinct contract area and should remain independently diagnosable.

| Area | Required scenario | Required proof |
|---|---|---|
| Construction | New journal | Empty, healthy Outbox; zero pending records and consistent metrics. |
| Construction | Reopen existing journal | All committed state is recovered without creating duplicate records. |
| Admission | Valid event | Append succeeds and reports insertion exactly once. |
| Admission | Same pending event | Idempotent success, insertion flag false, pending count unchanged. |
| Admission | Same EventId with changed logical field | Rejected; original event remains unchanged. |
| Admission | Same EventId with changed payload byte | Rejected; original payload remains unchanged. |
| Admission | Zero EventId | Rejected without a journal state change. |
| Admission | Empty event type | Rejected without a journal state change. |
| Admission | Zero schema version | Rejected according to the public envelope contract. |
| Admission | Invalid priority/classification | Rejected; no partially admitted event. |
| Admission | Negative persisted timestamps | Rejected; no signed-to-unsigned wraparound. |
| Admission | Oversized string or payload | Rejected before an invalid record is committed. |
| Admission | Duplicate after restart | Same pending identity remains idempotent after reconstruction. |
| Admission | Conflicting duplicate after restart | Rejected after reconstruction as well as in the original process. |
| Retry state | Record first attempt | Attempt count and timestamps are persisted and observable. |
| Retry state | Record subsequent attempt | Counter increments exactly once and timestamps remain valid. |
| Retry state | Schedule retry | Next-attempt time and bounded diagnostic persist without erasing attempt count. |
| Retry state | Reset retry | Attempt count and current attempt/ACK state reset according to contract; reason persists. |
| Retry state | Unknown EventId | Retry transitions are rejected without creating orphan retry records. |
| Retry state | Invalid time ordering | Invalid negative, reversed, or overflowing timestamp combinations are rejected. |
| Retry state | Counter exhaustion | Attempt-counter overflow is rejected without wrapping. |
| Retry state | Restart | Latest retry state wins and is reconstructed exactly. |
| ACK | ACK pending event | ACK is durable and event leaves the pending set. |
| ACK | Repeated ACK | Idempotent result for a retained known identity. |
| ACK | ACK unknown identity | Rejected; no tombstone is fabricated. |
| ACK | Append after ACK | Same retained identity is not admitted again. |
| ACK | Restart after ACK | Pending state remains empty and identity remains reserved. |
| Expiry | No expiry configured | Event remains eligible and is not expired by ordinary timestamps. |
| Expiry | Before expiry instant | Event remains pending. |
| Expiry | Exactly at expiry instant | Event is expired; boundary is inclusive. |
| Expiry | After expiry instant | Event is expired. |
| Expiry | Mixed pending set | Only eligible expired records transition; non-expired records remain intact. |
| Expiry | Repeated expiry | No duplicate tombstones or false removal count. |
| Expiry | Restart after expiry | Expired event stays absent and identity remains reserved. |
| Retention | Explicit compaction | Live pending events and retained tombstones survive the rewrite. |
| Retention | Acknowledged payload removal | Compacted journal no longer contains payload bytes for removed events. |
| Retention | Expired payload removal | Compacted journal no longer contains payload bytes for expired events. |
| Retention | Startup recovery | Recovery does not unexpectedly perform a synchronous full rewrite unless migration/retention policy explicitly requires it. |
| Retention | Automatic threshold | Threshold-triggered compaction occurs only when its documented byte/ACK conditions are met. |
| Retention | Failed compaction | Previously committed logical transition remains committed; health and diagnostics report maintenance failure. |
| Retention | Tombstone age boundary | Identity retention boundary is exact and deterministic. |
| Retention | Identity cap | The configured maximum retained-identity policy is enforced without silently losing pending events. |
| Migration | Each supported legacy event version | Historical event fields are decoded with documented defaults for fields not present in that version. |
| Migration | Legacy tombstone without timestamp | Legacy identity is migrated conservatively and remains protected against duplicate admission. |
| Migration | Reopen after migration | Migration is durable and is not repeated in a way that changes semantics. |
| Corruption | Truncated event record | Recovery rejects or repairs only according to the EventJournal recovery contract; it never invents a valid event. |
| Corruption | Invalid event magic/version | Rejected with a useful recovery failure. |
| Corruption | Truncated string/payload | Rejected without out-of-bounds reads or partial state publication. |
| Corruption | Oversized encoded length | Rejected before allocation or arithmetic overflow. |
| Corruption | Invalid enum/range | Rejected rather than normalized to a valid-looking default. |
| Corruption | Invalid signed timestamp encoding | Rejected rather than wrapping into a negative or unrelated time. |
| Corruption | Orphan retry record | Recovery fails closed; retry state cannot attach to a missing event. |
| Corruption | Retry record with invalid ordering | Recovery fails closed. |
| Corruption | Duplicate/conflicting put history | Replay rejects contradictory identity history. |
| Snapshot | Pending order | Stable deterministic order based on the documented identity ordering. |
| Snapshot | Value semantics | Mutating a returned copy cannot mutate internal Outbox state. |
| Snapshot | Replay visitor | Visitor receives the stable snapshot and can stop traversal by returning false. |
| Snapshot | Empty visitor | Rejected safely. |
| Concurrency | Concurrent independent appends | No lost records, duplicate IDs, or corrupt journal state. |
| Concurrency | Append versus ACK | Each completed operation leaves a valid serializable state. |
| Concurrency | Concurrent snapshots | Readers observe internally consistent value snapshots. |
| Process ownership | Two Outbox instances on one journal | Exclusive journal ownership is enforced by EventJournal; a second owner must not silently write concurrently. |
| Resource cleanup | Destruction and reopen | Locks are released and a new owner can recover the journal. |

The table is a minimum, not a reason to combine unrelated cases into one opaque `main()` block. Keep scenarios small enough that a failure identifies the violated contract.

## 7. Serialization and historical compatibility

The Outbox journal is a persistent format, not an implementation detail that may be changed without migration tests.

The suite must maintain explicit fixtures for every historical format version that the implementation promises to read. For each version, document:

- the record magic and version;
- the fields physically present;
- fields introduced in later versions;
- default values assigned to absent fields;
- validation rules that apply after decoding;
- whether migration is read-only or requires a durable rewrite;
- how duplicate identities and tombstones are preserved.

Legacy fixtures must be independently authored from the documented byte layout. A test that serializes with current production code and then decodes with current production code proves only self-consistency, not backward compatibility.

Malformed fixtures must cover truncated fixed-width values, truncated strings, invalid string lengths, payload lengths larger than remaining bytes, unsupported magic, and invalid numeric ranges. Parsing must fail closed and must not expose partially decoded state.

## 8. Retry-state invariants

Retry metadata is persisted delivery state, not part of the immutable event identity.

The suite must prove these invariants:

1. Attempt count never wraps.
2. All persisted Unix-millisecond values are nonnegative.
3. When an attempt is recorded, the ACK deadline is not earlier than the attempt time.
4. The next attempt is not earlier than the ACK deadline when that deadline is active.
5. A zero-attempt state cannot retain a stale last-attempt or ACK-deadline timestamp.
6. Scheduling a retry does not silently reset the accumulated attempt count.
7. An administrative reset is distinguishable from an ordinary retry schedule.
8. Retry updates for unknown, acknowledged, or expired events do not create orphan state.
9. The most recent committed retry transition is recovered after restart.
10. Corrupt retry metadata makes recovery fail closed instead of being ignored.

Use fixed times in tests so equality and ordering boundaries are deterministic. Include values near `INT64_MAX` and `UINT32_MAX` to exercise overflow guards without waiting for real time.

## 9. ACK, expiry, and retained identity invariants

An ACK or expiry transition removes an event from the logical pending set, but it does not immediately erase the identity reservation.

The suite must distinguish:

- pending identity;
- acknowledged tombstone;
- expired tombstone;
- legacy tombstone requiring migration;
- identity whose retention period has elapsed but has not yet been durably pruned;
- identity pruned by a successful compaction.

An identity must not become reusable merely because its timestamp is old in memory. Reuse is allowed only after the retention policy has selected it for pruning and the journal rewrite has committed. If compaction fails or its outcome is uncertain, the conservative behavior is to retain the identity reservation.

Tests must verify that compaction preserves all still-pending events and their retry state, retains identities still inside the retention window, and removes obsolete event payloads from the rewritten journal. Do not infer secure deletion from logical deletion alone. The guarantee under test is removal from the active journal after successful rewrite; filesystem snapshots, backups, SSD wear levelling, and external copies are outside this unit-test claim.

## 10. Journal durability and failure semantics

EventOutbox relies on EventJournal for append, replay, process locking, recovery, and rewrite. Its tests must respect the distinction among:

- `Committed`: the journal reports the record committed;
- `NotCommitted`: the journal reports that the record was not committed;
- `DurabilityUncertain`: the caller cannot safely infer whether the record survived.

The Outbox's boolean convenience API must not be interpreted as a license to retry with a new EventId after an uncertain append. Recovery by the original identity is the safe reconciliation path.

Where deterministic storage-failure injection is needed, place the low-level fault test at the EventJournal boundary or introduce an explicit, narrowly scoped test seam with a documented production contract. Do not use flaky filesystem permission tricks as a substitute for deterministic fault injection.

The suite must prove that a committed ACK remains committed even if a later optional compaction fails. It must also prove that a failed/uncertain transition does not cause the in-memory maps to claim a state that was never durably established.

## 11. Snapshot, callback, and locking rules

`Pending()` returns value copies. The caller may mutate those copies without changing the Outbox.

`Replay(visitor)` must traverse a stable deterministic snapshot. It must reject an empty visitor and stop when the visitor returns false. Application callbacks must not execute while the Outbox mutex is held. A reentrant visitor that calls a safe read operation on the same Outbox must not deadlock.

Concurrent tests must use barriers, promises/futures, latches, or condition variables to control interleavings. Do not use timing guesses such as “sleep 10 ms and hope the other thread ran.” Every spawned thread must be joined, and every wait must have a bounded timeout that turns a hang into a test failure.

The EventJournal process lock is a separate cross-process ownership guarantee. Test it at the appropriate journal boundary using independent objects/processes; do not confuse an in-process mutex test with proof of inter-process exclusion.

## 12. Test implementation structure

The test source should be organized around named scenario functions, for example:

- `TestAppendAndRoundTrip`
- `TestDuplicateAdmissionAndIdentityConflicts`
- `TestRetryStatePersistence`
- `TestAcknowledgementAndRestart`
- `TestExpiryBoundaries`
- `TestRetentionCompaction`
- `TestIdempotencyRetentionAndPruning`
- `TestLegacyFormatMigration`
- `TestCorruptEventAndRetryRecords`
- `TestSnapshotAndReplaySemantics`
- `TestConcurrentOperations`
- `TestJournalOwnershipAndReopen`

These names are organizational guidance, not new public API. A small local assertion helper may add scenario context to failures, but it must not suppress failures or replace the repository's established test framework conventions.

Avoid a single enormous `main()` with compressed one-line scenarios. Each scenario should state its precondition, perform one coherent state transition, verify the immediate result, destroy/reopen the object where durability is involved, and verify the recovered result.

Do not add sleeps to make a synchronous state transition appear asynchronous. Do not test implementation-private maps, serialization helpers, or private compaction methods directly. Tests must use the public Outbox API, except when constructing independent journal fixtures to validate compatibility and corruption handling.

## 13. Build and test registration

The owning test target is registered in `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt` as `EventOutboxTests`, linked to `GPlatform::Events`, compiled as C++20, and registered with CTest as:

```text
GPlatform.Events.EventOutboxTests
```

The EventBus module is configured through `GPLATFORM_EVENTS_BUILD_TESTS`. Sanitizer instrumentation is selected with `GPLATFORM_EVENTS_SANITIZER` and supported profiles are controlled by the owning EventBus CMake configuration.

A typical isolated build/test invocation from the repository root is:

```powershell
cmake -S . -B build-eventbus -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build-eventbus --config Debug --target EventOutboxTests
ctest --test-dir build-eventbus -C Debug -R "^GPlatform\\.Events\\.EventOutboxTests$" --output-on-failure
```

For a focused sanitizer configuration on a supported GCC/Clang environment:

```sh
cmake -S . -B build-eventbus-asan \
  -DGPLATFORM_BUILD_TESTS=ON \
  -DGPLATFORM_EVENTS_BUILD_TESTS=ON \
  -DGPLATFORM_EVENTS_SANITIZER=ADDRESS
cmake --build build-eventbus-asan --target EventOutboxTests
ctest --test-dir build-eventbus-asan \
  -R '^GPlatform\.Events\.EventOutboxTests$' --output-on-failure
```

The exact configure options must be reconciled with the repository's top-level CMake configuration and the selected generator/toolchain. A documented command is not evidence that it was executed.

## 14. Verification evidence and reporting

Every engineering report for this suite must distinguish the following evidence levels:

| Evidence | What it proves | What it does not prove |
|---|---|---|
| Source inspection | The intended assertions and scenarios are present in source. | Compilation or runtime correctness. |
| CMake configure | CMake accepted the selected configuration. | Successful compilation. |
| Build | The target compiled and linked. | The tests passed. |
| CTest execution | The registered test executable completed successfully in that environment. | Unexecuted platforms, sanitizers, or crash/power-loss behavior. |
| ASan/UBSan/TSan | The executed scenario was checked by the selected instrumentation. | Absence of every memory, undefined-behavior, or race defect. |
| Process-restart test | State survived object/process reconstruction as exercised. | Physical power-loss guarantees beyond the journal's documented flush/replace semantics. |
| Fault-injection test | The specific injected failure path behaved as asserted. | All filesystem/device failure modes. |

A result must record the command, compiler, compiler version, OS, build configuration, sanitizer profile, exit code, and relevant output. Mark unavailable checks as **NOT RUN** or **BLOCKED**. Never report a test as passed because it is registered, compiled, or described here.

## 15. Security and data-safety expectations

The suite must include negative coverage for malformed persisted input and boundary values. It must verify that:

- invalid lengths are rejected before out-of-range reads or unbounded allocation;
- signed timestamp conversion cannot wrap;
- invalid retry state cannot be accepted as a valid schedule;
- malformed identity history cannot silently overwrite a valid event;
- payload bytes are preserved exactly and never interpreted by the Outbox;
- diagnostic strings are bounded and do not become an unbounded storage vector;
- expired/acknowledged payloads are absent from the active compacted journal;
- test payloads that resemble secrets are synthetic markers only and are never real credentials or user data.

Do not claim encryption-at-rest, secure filesystem erasure, or remote authorization from these unit tests. Those concerns require separate owners and verification.

## 16. Change-impact rules

Any change to `EventOutbox.hpp`, `EventOutbox.cpp`, `EventJournal`, retry metadata, record encoding, ACK/expiry semantics, compaction thresholds, or identity retention must trigger a review of this suite.

A persistent-format change requires:
1. a documented format/version decision;
2. an independently authored fixture for each supported historical version;
3. migration and restart assertions;
4. malformed-input and boundary tests;
5. confirmation that old data is not silently discarded;
6. an update to the public Outbox contract and EventBus system documentation.

A public API change requires self-contained-header compilation, caller/consumer review, and synchronized build/install metadata. A behavior change must update the normative contract before downstream consumers rely on it.

Do not weaken an assertion merely to make a changed implementation pass. First decide whether the contract intentionally changed, document the compatibility impact, and then update the test and all affected contracts together.

## 17. Completion checklist

- [ ] Each scenario uses an isolated journal path and deterministic inputs.
- [ ] Successful append/recovery checks every persisted envelope field and payload byte.
- [ ] Duplicate admission distinguishes identical and conflicting reuse.
- [ ] Retry attempt, schedule, reset, bounds, overflow, and restart behavior are covered.
- [ ] ACK and expiry are durable and tested at exact time boundaries.
- [ ] Tombstone retention and compaction are tested across restart.
- [ ] Compaction preserves pending events and retry state while removing obsolete payloads.
- [ ] Every supported legacy format has an independent fixture and migration test.
- [ ] Malformed and truncated records fail closed.
- [ ] Snapshot and Replay value/callback/ordering semantics are verified.
- [ ] Concurrency tests use deterministic coordination and bounded waits.
- [ ] Cross-process journal ownership is tested at the correct boundary.
- [ ] The test is registered exactly once under the EventBus owner target.
- [ ] Build, CTest, and sanitizer evidence are reported separately.
- [ ] Documentation, public API, implementation, and test behavior agree.

---

## 18. Related source of truth

- `include/GPlatform/Events/EventOutbox.hpp` — public data model and API.
- `include/GPlatform/Events/EventOutbox.hpp.md` — normative Outbox API, durability, identity, retry, expiry, and retention contract.
- `src/EventOutbox.cpp` — Outbox state transitions and journal record compatibility.
- `include/GPlatform/Events/EventJournal.hpp` — append status, replay, rewrite, recovery, and process-lock contract.
- `src/EventJournal.cpp` — journal durability and recovery implementation.
- `tests/EventJournalTests.cpp` — journal-level record and recovery behavior.
- `tests/EventDurabilityTests.cpp` — broader durable EventBus behavior.
- `tests/DistributedOutboxRetryWorkerTests.cpp` — retry-worker orchestration, sender behavior, and Outbox integration.
- `tests/CMakeLists.txt` — test target and CTest registration.
- `../../TEST_OWNERSHIP.md` — repository-wide test ownership and suite boundaries.

The normative requirements in this document define the evidence expected from `EventOutboxTests.cpp`. They do not assert that every listed scenario has already been implemented or executed.