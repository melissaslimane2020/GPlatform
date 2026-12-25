# EventAuditStoreTests.cpp — Normative Test Specification

## 1. Purpose and authority

This document defines the required verification contract for:

`Levels/Level_1_Foundation/EventBus/tests/EventAuditStoreTests.cpp`

It describes what the test executable must prove when the EventAuditStore implementation is production-ready. It is a normative test specification, not a line-by-line explanation of the current test body and not a claim that every requirement below is already implemented.

The test owns verification of the durable audit-store boundary: record admission through the `EventAuditSink` interface, classification-driven redaction, cursor continuity, journal recovery, bounded retention, indexed querying, principal authentication, record-level replay authorization, global deletion authorization, and the consistency of observable state.

The test does not own EventBus publication/routing correctness, EventJournal's complete binary-format test matrix, the global security policy, external identity-provider behavior, business event semantics, or compliance certification. Those belong to their owning components and their dedicated tests. This executable may use those components as dependencies and may verify the integration points that are essential to the audit-store contract.

A requirement in this document is not satisfied by a comment, a mock expectation alone, or the existence of a test case name. Each test must make an externally observable assertion about returned data, durable state, cursor state, authorization requests, or failure behavior.

## 2. Architectural position and ownership

**Canonical owner:** Level 1 — Foundation / EventBus.

**System under test:** `GPlatform::Events::EventAuditStore`.

**Public contract:** `include/GPlatform/Events/EventAuditStore.hpp`.

**Durable storage dependency:** `EventJournal`.

**Security contract:** `EventPrincipal`, `EventAuthorizationRequest`, `EventAccessController`, and `EventOperation` from `EventSecurity.hpp`.

**Audit data contract:** `EventAuditRecord`, `EventAuditSink`, and the event context/classification types.

The store is a durable metadata audit sink. It is not an event payload archive, event-delivery queue, general database, or replacement for EventHistory. Tests must preserve this boundary: never expect payload persistence, delivery retries, subscriber invocation, or business-side effects from this class.

The journal's physical sequence and the store's logical audit cursor are separate identities. Tests must never assume they are interchangeable.

## 3. Contract that the test must establish

### 3.1 Record admission and ownership

- `Record(const EventAuditRecord&)` is a non-throwing sink boundary. Invalid input, storage failure, and internal exceptions must not escape to the caller.
- The input record is borrowed only for the duration of the call. The store must persist an owned, stable copy of the approved metadata.
- The caller-supplied `cursor` is not authoritative. The store assigns the logical cursor.
- The input object must remain unchanged, including its cursor and every field subject to redaction.
- A record becomes visible in the retained query view only after the journal confirms the append as committed.
- A rejected or uncommitted append must not consume a logical cursor.
- An append whose durability is uncertain must disable further writes until a controlled reopen/recovery resolves the durable state. The uncertain cursor must never be reused in the same live store state.
- A post-commit retention/compaction failure must not erase or misreport the already committed record as uncommitted. It must be observable as a maintenance/health error.

The test must distinguish three outcomes conceptually even though the sink callback itself returns `void`: committed, known-not-committed, and durability-uncertain. The distinction is observable through the durable journal, cursor progression, retained view, and health/error diagnostics.

### 3.2 Logical cursor

The cursor is a non-zero, monotonically increasing logical position:

1. The first committed record receives cursor 1.
2. Every later committed record receives a strictly larger cursor.
3. A failed append known not to have committed does not advance the cursor.
4. A retention purge may remove records but never rewinds the high-water mark.
5. Reopening after all retained records have been purged preserves the last cursor.
6. The next committed record after restart receives the next unused cursor.
7. Gaps are valid after retention. A gap is not corruption and pagination must not assume that cursor + 1 exists.
8. Cursor exhaustion is a fail-closed capacity condition. Wraparound and reuse are forbidden.
9. A caller-provided cursor is ignored/replaced and cannot create duplicates, gaps chosen by the caller, or cursor regression.

The logical cursor must not be inferred from `EventJournal::LastSequence()`, a vector index, timestamp, or EventId.

### 3.3 Classification and redaction

Redaction must happen before encoding and before any sensitive value is passed to the journal.

The required monotonic policy is:

| Classification | Subject | Source | Tenant / workspace | Channel | Reason |
|---|---|---|---|---|---|
| Public | retained | retained | retained | retained | retained |
| Internal | retained | retained | retained | retained | retained |
| Confidential | removed | removed | retained | retained | replaced with the fixed redaction marker |
| Restricted | removed | removed | removed | removed | replaced with the fixed redaction marker |

The event ID, event type, operation, timestamp, and classification remain available as audit metadata unless a later explicitly versioned policy changes that contract.

Tests must prove the policy both through the public query result after reopen and by inspecting the persisted journal bytes. A query-only assertion is insufficient because the store could redact only the returned copy while leaking the original values to disk.

The store must never persist event payload bytes, credentials, arbitrary object representations, or unbounded exception text. This test should include distinctive sentinel strings in sensitive fields and assert that they do not occur in the journal file after a Confidential or Restricted record is committed.

### 3.4 Durable record format and recovery

- Every retained audit record must be represented by the expected audit journal record type and a fully validated payload.
- Decoding must validate operation and classification enum ranges, every length prefix, every field boundary, cursor validity, and exact payload consumption.
- Truncated fields, oversized string lengths, unknown record types, invalid enum values, trailing bytes, zero cursors, duplicate cursors, and regressing cursors must not be accepted as valid audit history.
- A malformed complete record must fail recovery. It must not be silently skipped.
- A journal tail that EventJournal explicitly classifies as an incomplete recoverable tail follows EventJournal's recovery/backup contract; EventAuditStore must then rebuild from the repaired valid journal.
- Recovery must rebuild the retained records, all indexes, and the logical high-water mark deterministically.
- A cursor checkpoint must preserve the high-water mark even when retention has removed every earlier audit record.
- A malformed, duplicate, or regressing checkpoint must fail closed.
- Reopening the same valid journal repeatedly must produce equivalent logical records, ordering, indexes, and cursor state.

EventJournal owns framing, checksums, process locking, and physical recovery mechanics. EventAuditStoreTests should test the audit-specific interpretation of journal records and the store's recovery result, while EventJournalTests remain authoritative for exhaustive journal framing and filesystem mechanics.

### 3.5 Retention

Retention is governed by both the configured age and `maxRecords`:

- `retention`, `maxRecords`, and `maxQueryResults` must be positive configuration values.
- Records older than the configured cutoff are eligible for removal.
- Records exactly at the cutoff must follow one explicitly documented boundary rule and be tested consistently.
- When more than `maxRecords` eligible records remain, retain the newest records by the store's documented retention ordering, without assuming caller timestamps are monotonically increasing.
- Retention must not reset the cursor high-water mark.
- Retention must not create a partially published in-memory view.
- A failed durable rewrite must preserve the previous consistent retained view and report failure.
- Explicit purge must be authenticated and authorized as a global Delete operation.
- A tenant- or workspace-scoped principal must not be allowed to invoke global retention deletion, even if its access controller would otherwise approve the Delete operation.
- Purge must be idempotent: repeating it without newly expired records must not corrupt the journal or change the high-water mark.

The tests must use controlled timestamps and explicit `now` values for purge assertions. Avoid sleeps and wall-clock races.

### 3.6 Query, scope, authorization, and pagination

A query must authenticate the supplied principal. The caller's `authenticated` flag is not proof of identity; the injected access controller is authoritative.

Tenant/workspace scoping rules:

- An authenticated principal with a non-empty tenant is automatically constrained to that tenant.
- An authenticated principal with a non-empty workspace is automatically constrained to that workspace.
- A conflicting explicit tenant or workspace filter is rejected, not broadened, silently rewritten, or treated as an empty successful query.
- An unscoped principal is not automatically an administrator. Its permissions are determined by the access controller.
- Replay authorization is evaluated for each candidate record using the record's event identity, type, source, tenant, workspace, channel, and classification context.
- A record denied for Replay must not appear in the returned page.
- A denied record must not cause protected record existence to leak through an error message or diagnostic.
- The API must preserve a safe distinction between invalid/unauthenticated query failure and a successful query that has no authorized matching records.

Filtering must support every public filter independently and in combination: operation, event type, subject, tenant, workspace, channel, and `afterCursor`.

Pagination rules:

- Results are ordered by ascending logical cursor.
- `afterCursor` is exclusive.
- `nextCursor` is the cursor of the last returned record, or zero when no record is returned.
- `hasMore` is true only if at least one additional authorized matching record exists beyond the returned page.
- Retention gaps and restart must not break continuation.
- The requested limit is bounded by `maxQueryResults`.
- A zero limit must have a deliberate, bounded contract. Prefer rejecting it with a cleared page and a useful error; never scan or authorize an unbounded set merely to set `hasMore`.
- A missing index or empty candidate set must never cause a valid matching record to be omitted.
- The externally visible order must not depend on unordered-map iteration.

Tests must cover both indexed and full-scan query paths. The fixture must deliberately include selective and non-selective filters so candidate-index selection cannot accidentally change correctness.

### 3.7 Thread safety and lifecycle

The public methods used by this test must be safe under concurrent access according to their documented contract:

- Concurrent Record calls are serialized into unique, strictly increasing cursors.
- Concurrent Query calls observe a consistent retained snapshot.
- Query must not observe partially updated indexes.
- Purge must not invalidate data being read by another query.
- Size, LastCursor, and LastError must not race with writers or retention.
- The store must not publish an index entry pointing outside the retained entry collection.
- Destruction occurs only after all callers have quiesced; use explicit thread joins before leaving the fixture scope.

Concurrency tests must validate invariants, not a specific thread scheduling order.

## 4. Canonical fixture and test doubles

### 4.1 Unique temporary storage

Every test case must own a unique temporary directory, preferably generated from a random or process-unique identifier and created with the filesystem API. The directory must contain the journal and any associated lock, backup, or rewrite files.

Do not reuse a process-global hard-coded filename such as `gplatform-event-audit-store.bin`. Parallel CTest processes, repeated local runs, interrupted tests, and multiple worktrees must not share the same journal.

Use RAII cleanup. Cleanup must tolerate already-removed files and must remove the journal, lock file, recovery backup, and temporary rewrite artifacts. When a test intentionally verifies a backup, assert its existence and contents before cleanup.

### 4.2 Configured options

Use small, explicit limits for unit tests:

- A short positive retention window where retention is under test.
- A sufficiently long retention window for tests unrelated to age.
- A small `maxRecords` to force count-based retention deterministically.
- A small `maxQueryResults` to verify page clamping.
- A fresh journal path for each independent scenario.

Do not rely on production defaults when the test is specifically verifying a boundary.

### 4.3 Recording access controller

The test double should be configurable and observable. It should support:

- Authentication success and failure.
- Authentication that normalizes or assigns the authenticated subject and scope.
- Replay authorization allow/deny decisions.
- Delete authorization allow/deny decisions.
- Recording the exact `EventAuthorizationRequest` values received.
- Per-record Replay decisions based on event ID, type, tenant, workspace, channel, or classification.
- Counting authentication and authorization calls.
- Returning a safe denial reason and an empty denial reason, to verify fallback diagnostics.
- Optional controlled callback blocking for concurrency/lock-order tests.

The double must not silently grant all operations in every test. Each test should configure the minimum permission it needs.

### 4.4 Canonical audit record builder

Use one builder/helper to create fully populated records with distinctive, non-sensitive sentinel values for every field. Each test should override only the fields relevant to its scenario.

The canonical record should set:
- A stable EventId.
- A valid operation.
- A non-empty event type.
- Subject and source.
- Tenant, workspace, and channel.
- Outcome and reason.
- A controlled timestamp.
- A classification.
- A deliberately non-zero caller cursor in at least one test, proving the store owns cursor assignment.

Avoid using real user identifiers, secrets, credentials, or production payloads in fixtures.

### 4.5 Assertion helpers

Use helpers for:
- Converting a journal file to bytes for sentinel inspection.
- Reading journal records through EventJournal without modifying the source journal.
- Comparing every EventAuditRecord field, including classification, timestamp, event ID, and cursor.
- Checking that a failed query leaves `EventAuditPage` empty and `error` populated.
- Checking that successful operations clear stale error output.
- Verifying no duplicate cursor exists and retained records are ordered.
- Verifying that a cursor gap is intentional after retention.

Helpers must not hide the essential assertion. A test name and helper invocation should make the invariant obvious.

## 5. Required successful-path verification

### 5.1 Single append and durable reopen

1. Create a fresh store.
2. Record one Internal event with all metadata fields populated.
3. Assert Size is 1 and LastCursor is 1.
4. Query as an authenticated, authorized reader.
5. Verify every persisted field and the store-assigned cursor.
6. Destroy the store.
7. Reopen the same journal.
8. Verify the same record and cursor are recovered.
9. Record a second event and verify its cursor is 2.

This proves that the retained view is backed by durable state rather than a process-local cache.

### 5.2 Multiple records and strict ordering

Record records with distinct event IDs, types, subjects, scopes, channels, operations, classifications, and timestamps. Verify:

- Cursors are unique and strictly increasing in commit order.
- Query results are ascending by cursor.
- Caller-provided cursor values cannot override the assigned values.
- Equal timestamps do not collapse or reorder cursor identity.
- Event IDs may be independent of cursor values.

### 5.3 Complete field mapping

Verify the complete record contract for Public and Internal records, including operation, event ID, event type, subject, source, tenant, workspace, channel, outcome, reason, timestamp, classification, and cursor.

Do not assert only record count or event type. A field-mapping regression must fail the test.

### 5.4 All operation values

Exercise every valid `EventOperation` value: Publish, Subscribe, Deliver, Replay, Delete, and Manage. Verify round-trip persistence and filtering by operation. Invalid underlying enum values must be rejected before they can become valid-looking records.

### 5.5 All classification values

Exercise every valid `DataClassification` value. Verify the exact redaction matrix in section 3.3, including the persisted bytes. Verify redaction is applied to a copy and does not mutate the caller's object.

## 6. Validation and binary-format rejection matrix

The test suite must cover:

| Input / stored representation | Required result |
|---|---|
| Empty journal path | Construction rejected |
| Zero retention | Construction rejected |
| Zero maxRecords | Construction rejected |
| Zero maxQueryResults | Construction rejected |
| Each valid operation enum | Accepted |
| Operation enum above valid range | Rejected |
| Each valid classification enum | Accepted |
| Classification enum above valid range | Rejected |
| Empty optional metadata field | Round-trips according to contract |
| String exactly at the configured field maximum | Accepted |
| String one byte above the maximum | Not committed; cursor unchanged |
| Every encoded field truncated at each boundary | Recovery rejected |
| Length prefix above maximum | Recovery rejected before oversized allocation |
| Invalid cursor zero | Recovery rejected |
| Duplicate cursor | Recovery rejected |
| Regressing cursor | Recovery rejected |
| Unexpected journal record type | Recovery rejected |
| Trailing bytes after final field | Recovery rejected |
| Malformed cursor checkpoint | Recovery rejected |
| Cursor checkpoint lower than prior high-water mark | Recovery rejected |
| Cursor exhaustion boundary | Further writes rejected without wraparound |

The current format's field ceiling is 4096 bytes per string. Tests should bind to the public/documented contract constant if one is introduced; otherwise use the documented value without duplicating magic numbers throughout the test.

Malformed journal fixtures must be constructed deliberately and deterministically. Prefer byte-level fixture builders over hand-editing arbitrary offsets whose meaning is not documented. Keep at least one valid golden record fixture so the decoder is tested against a known-good representation.

## 7. Durability, failure injection, and recovery matrix

### 7.1 Known pre-commit failure

Inject a failure before the journal commits the append. Verify:

- Record does not appear in Query.
- Size is unchanged.
- LastCursor is unchanged.
- A subsequent successful append can use the unconsumed cursor.
- LastError reports the failure without exposing protected metadata.

### 7.2 Uncertain durability

Inject a failure after bytes may have been written but before the durability boundary is confirmed. Verify:

- The current call does not claim success.
- The store becomes write-disabled.
- A second Record call does not append another record or reuse the uncertain cursor.
- The store's in-memory state does not invent a committed record.
- Destruction and controlled reopen resolve state from the journal's actual recovered contents.
- The next accepted cursor is strictly greater than every recovered committed cursor.

Because the public EventAuditStore constructor currently owns its EventJournal internally, deterministic fault injection may require a narrow internal/test seam. Such a seam must not become an unnecessary public production API. If no safe seam exists, do not replace this requirement with flaky permission tricks or timing-dependent filesystem failures; track the missing injection seam explicitly and retain EventJournal's own fault-injection tests.

### 7.3 Incomplete tail and complete-record corruption

- An EventJournal-recoverable incomplete tail must be repaired only according to EventJournal's documented policy and backup behavior.
- A checksum-valid but audit-schema-invalid record must cause EventAuditStore recovery to fail.
- A corrupted complete journal record must never be silently treated as a harmless tail.
- The store must not reconstruct a partial history and report it as healthy.

### 7.4 Restart after retention and full purge

- Retain a set of records, purge some, destroy and reopen.
- Verify retained cursors preserve their original values.
- Verify LastCursor remains the previous high-water mark.
- Purge all records, reopen, and verify Size is zero while LastCursor is unchanged.
- Append after full purge and verify the next cursor is used, not 1.

### 7.5 Rewrite failure

Force the durable rewrite used by retention to fail. Verify the previous journal and in-memory view remain consistent, no partial index rebuild is visible, and the failure is reported. If a record append had already committed before opportunistic retention failed, verify that record remains committed and the maintenance failure is not misreported as an append rollback.

## 8. Security and privacy verification

### 8.1 Authentication

- An empty subject or otherwise invalid principal is rejected by the configured controller.
- A caller setting `authenticated = true` without passing Authenticate is not trusted.
- An Authenticate implementation may normalize the principal; subsequent authorization must receive the authenticated principal, not the untrusted original.
- Authentication failure clears the output page and supplies a safe error.
- Authentication failure does not mutate the journal, cursor, or retained records.

### 8.2 Record-level Replay authorization

- An authorized reader sees only records allowed by Replay policy.
- A denied record is not returned.
- Authorization receives the record's identity, type, source, tenant, workspace, channel, and classification.
- A denial for one record does not accidentally authorize another record.
- An empty denial reason is converted to a safe fallback diagnostic.
- Denial does not expose whether a protected record exists beyond the explicitly documented response behavior.

The test double should record authorization requests and assert the context field-by-field. Merely asserting that Authorize was called is insufficient.

### 8.3 Tenant and workspace isolation

Create records for at least two tenants and multiple workspaces. Verify:

- Tenant-scoped readers cannot retrieve another tenant's records.
- Workspace-scoped readers cannot retrieve another workspace's records within the same tenant.
- An omitted scope filter is automatically constrained to the authenticated principal's scope.
- A matching explicit scope filter is accepted.
- A conflicting explicit tenant filter is rejected.
- A conflicting explicit workspace filter is rejected.
- Redacted Restricted records do not become visible to an unrelated scoped principal because empty metadata is interpreted as a wildcard.
- Unscoped access is governed by the access controller and never inferred from empty scope alone.

### 8.4 Global deletion authorization

Verify separately:

- Authentication failure rejects purge.
- Replay permission does not imply Delete permission.
- Delete denial rejects purge without changing the journal.
- A tenant-scoped principal is rejected for global purge.
- A workspace-scoped principal is rejected for global purge.
- An authenticated unscoped administrator with explicit Delete permission can purge expired records.
- A successful purge retains the logical cursor high-water mark.
- A failed purge leaves retained state unchanged.

### 8.5 Sensitive-data non-disclosure

Use unique sentinel values for Confidential and Restricted fields. After recording and closing the store:

- Read the raw journal bytes.
- Assert no forbidden sentinel is present.
- Reopen and query the record.
- Assert redacted fields remain redacted after recovery.
- Assert diagnostics and authorization failure strings do not contain the sentinel values.
- Assert credentials and payload-like sentinels are never serialized.

Do not claim encryption-at-rest or tamper-proofing from these tests. Redaction, journal checksums, filesystem access control, encryption, and external tamper evidence are different security properties.

## 9. Query filters, pagination, and index verification

### 9.1 Individual filters

Test each filter independently:
- operation
- eventType
- subject
- tenantId
- workspaceId
- channel
- afterCursor

For each filter, include both matching and non-matching records. Assert the full returned record set, not only its size.

### 9.2 Combined filters

Combine several filters so that the most selective candidate index is not always the first one considered. Verify the intersection is correct and no matching record is omitted.

Include empty strings and redacted index keys. Empty/redacted values must have a defined query meaning and must not create cross-tenant visibility.

### 9.3 Cursor pagination

Create more records than the requested page size. Verify:

- First page contains exactly the requested number of authorized matches when enough exist.
- nextCursor equals the final returned record's cursor.
- Second page begins strictly after the prior nextCursor.
- No record is duplicated or skipped across pages.
- hasMore is false on the final page.
- A page with no matches has an empty record vector, nextCursor zero, and hasMore false.
- A page limit above maxQueryResults is clamped or rejected according to the documented contract.
- A zero limit follows the explicit contract in section 3.6.
- Pagination works when retained cursors contain gaps after retention.
- Pagination still works after closing and reopening the store.

### 9.4 Authorization-aware hasMore

Place a denied record after the visible page boundary and an authorized record later in the sequence. Verify hasMore is based on the existence of another authorized matching record, not merely another raw candidate. Also verify the implementation does not leak denied record details while searching for the next visible record.

### 9.5 Index rebuild and consistency

- Query results before and after restart must be equivalent.
- Append must update the retained collection and every relevant index consistently.
- Retention must remove deleted cursors from all indexes.
- A cursor lookup must resolve to the correct retained entry.
- Candidate-index selection must be an optimization only; it must never change semantic results.
- Query order must remain ascending even when the selected index is an unordered-map-backed secondary structure.

If practical, add a test-only invariant checker that verifies every retained entry appears exactly once in the cursor index and in each applicable secondary index, and that every indexed cursor resolves to a retained entry.

## 10. Retention boundary and timestamp cases

Use a fixed `now` value and records at:
- strictly before cutoff,
- exactly at cutoff,
- strictly after cutoff,
- far in the past,
- in the future,
- equal timestamps with different cursors,
- timestamps intentionally out of insertion order.

Verify the documented cutoff comparison, count limit, and retained ordering. Include extreme representable timestamps and safe arithmetic boundaries where the API permits them. Retention must not overflow when calculating the cutoff or accidentally delete future/recent records.

Test both time-based and count-based retention independently, then test both limits together. Verify the retained set exactly, not merely that Size is below the configured maximum.

## 11. Concurrency and lifecycle verification

Use bounded, repeatable concurrency tests with barriers/latches rather than sleeps.

### 11.1 Concurrent writers

Run multiple writer threads against one store, each recording a known number of uniquely identified events. After joining all threads:

- The committed record count equals the expected count.
- Every retained cursor is unique.
- Cursors are strictly increasing in the returned order.
- LastCursor equals the total committed record count when no failures or retention are configured.
- Every event ID appears exactly once.
- Reopen preserves the same committed set and high-water mark.

Do not assert which thread receives which cursor.

### 11.2 Concurrent readers and writers

Run readers querying bounded pages while writers append. Verify each returned page is internally ordered, contains no duplicate cursor, and contains fully initialized records. The query must not crash, race, or observe partially updated indexes.

Define whether each query sees a point-in-time snapshot or a documented weakly consistent view. Tests must assert the chosen contract and must not accidentally depend on scheduler timing.

### 11.3 Concurrent purge and query

Coordinate a query and a purge with synchronization primitives. Verify the query sees a consistent result according to the snapshot contract, and that post-purge queries never return purged records. No dangling references, invalid indexes, or partially rewritten state are permitted.

### 11.4 Access-controller re-entrancy and lock order

Where the contract permits callback re-entrancy, use a controlled access controller that calls a safe read-only store accessor during authorization. Verify no deadlock. If re-entrancy is explicitly prohibited, document that prohibition and test the supported callback/lifetime boundary without introducing an indefinite blocking test.

### 11.5 Sanitizers

The same executable must be runnable under the EventBus sanitizer profiles supported by the repository. ThreadSanitizer is especially relevant to mixed Record/Query/Purge/accessor workloads. Sanitizer success supplements, but does not replace, deterministic assertions.

## 12. Test organization and naming

Organize the executable into focused functions or clearly separated sections, for example:

- `TestConfigurationValidation`
- `TestRecordRoundTripAndCursorOwnership`
- `TestClassificationRedactionAndRawBytes`
- `TestCursorContinuityAcrossRestart`
- `TestRetentionByAgeAndCount`
- `TestAuthorizedQueryAndAllFilters`
- `TestTenantAndWorkspaceIsolation`
- `TestReplayAuthorizationPerRecord`
- `TestGlobalPurgeAuthorization`
- `TestMalformedAuditRecordRecovery`
- `TestAppendFailureAndUncertainDurability`
- `TestPaginationAcrossRetentionGaps`
- `TestIndexRebuildConsistency`
- `TestConcurrentWriters`
- `TestConcurrentReadersAndRetention`

Names are illustrative; the test suite may use a different structure if each requirement remains traceable and independently diagnosable.

Each test must:
- Arrange its own isolated journal.
- State the invariant it is checking.
- Use deterministic inputs and explicit timestamps.
- Assert both positive and negative outcomes.
- Avoid relying on unspecified thread order.
- Clean up all temporary artifacts.
- Fail with enough context to identify the violated invariant.

## 13. Build-system and test registration contract

The executable must remain registered through the existing EventBus test build:

- Source: `tests/EventAuditStoreTests.cpp`.
- Target: `EventAuditStoreTests`.
- Link dependency: `GPlatform::Events`.
- Language requirement: C++20.
- CTest name: `GPlatform.Events.EventAuditStoreTests`.
- Sanitizer application: `gplatform_events_apply_sanitizer(EventAuditStoreTests)`.

Do not create a parallel test framework, a duplicate EventBus library target, or a new workflow. The target belongs in the existing `tests/CMakeLists.txt` regular test list and should continue to build when `GPLATFORM_EVENTS_BUILD_TESTS` is enabled.

The repository currently compiles test targets with `-UNDEBUG` (or the MSVC equivalent) so assertion-based checks remain active. If the test is migrated to another assertion framework, preserve always-on checks in every supported build configuration. Never allow Release/NDEBUG to turn the executable into a no-op.

## 14. Test execution and evidence

A local verification run should configure the repository using its existing documented build workflow with EventBus tests enabled, build only the EventAuditStoreTests target when performing focused validation, and run the exact CTest case. Broader EventBus tests and relevant sanitizer profiles should be run when the environment supports them.

The test documentation must not claim a run occurred unless its command completed and its exit status was observed. Do not use GitHub Actions as a substitute for local verification, and do not trigger repository workflows as part of this task.

When a test cannot run because of platform, compiler, sanitizer, or filesystem limitations, record the exact limitation and do not mark the corresponding acceptance item as passed.

## 15. Acceptance matrix

| Area | Minimum proof required |
|---|---|
| Admission | committed record is visible; failed record is not |
| Cursor | store-assigned, non-zero, monotonic, never reused |
| Durability | destroy/reopen preserves committed records |
| Redaction | classification matrix proven in query and raw bytes |
| Recovery | valid replay rebuilds records/indexes/high-water |
| Corruption | malformed complete records fail closed |
| Retention | exact age/count result and durable cursor checkpoint |
| Authorization | authentication plus per-record Replay and explicit Delete |
| Isolation | tenant/workspace scope cannot be crossed |
| Query | every filter, combinations, bounded results |
| Pagination | exclusive cursor, stable gaps, correct hasMore |
| Indexes | identical semantics before/after rebuild and compaction |
| Failure | not-committed and uncertain outcomes are distinct |
| Concurrency | unique cursors and consistent snapshots under mixed load |
| Lifecycle | no use-after-free; callers quiesce before destruction |
| Build | existing target and CTest registration remain valid |
| Diagnostics | useful failure state without protected-value leakage |

A test area is complete only when its assertions exercise the actual EventAuditStore implementation and the result is reproducible.

## 16. Non-goals and prohibited test claims

This executable must not claim to prove:

- EventBus delivery exactly-once semantics.
- Atomic transactionality between event publication and audit persistence.
- Encryption-at-rest.
- Tamper-proof or externally notarized audit history.
- Secure physical erasure from SSDs, backups, snapshots, or filesystem journals.
- Authentication-provider correctness beyond the injected controller contract.
- Cross-process replication or remote audit shipping.
- Performance capacity without a dedicated benchmark and stated environment.
- Compliance certification.

Do not add flaky sleeps, shared temporary filenames, unbounded stress loops, real credentials, real user data, or assertions that depend on unordered container iteration. Do not silently skip a failing recovery case or downgrade a durability failure to a warning.

## 17. Related source-of-truth files

Review these files together when changing the test or its contract:

- `include/GPlatform/Events/EventAuditStore.hpp`
- `include/GPlatform/Events/EventSecurity.hpp`
- `include/GPlatform/Events/EventContext.hpp`
- `include/GPlatform/Events/EventJournal.hpp`
- `src/EventAuditStore.cpp`
- `src/EventAuditStore.cpp.README.md`
- `include/GPlatform/Events/EventAuditStore.README.md`
- `EventAuditStore.md`
- `tests/EventJournalTests.cpp`
- `tests/EventSecurityTests.cpp`
- `tests/CMakeLists.txt`
- `CMakeLists.txt`
- `../README.md`

The focused files above establish the immediate contract dependencies. They are not a claim that every file in the full GPlatform repository has been re-read for this task.

## 18. Final engineering rule

The purpose of `EventAuditStoreTests.cpp` is not to demonstrate that a few records can be written and queried. It must provide repeatable evidence that audit metadata remains correctly classified, durably ordered, access-controlled, bounded, recoverable, and concurrency-safe across the failures and lifecycle transitions that matter to Level 1 Foundation.

A green test is meaningful only when it would fail for a real violation of one of those guarantees.
