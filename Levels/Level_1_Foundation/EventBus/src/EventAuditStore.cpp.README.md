# EventAuditStore.cpp — Complete Engineering Contract and Implementation Requirements

## 1. Document purpose

This document defines the engineering contract that the implementation in `src/EventAuditStore.cpp` is required to satisfy. It is a normative target-state specification, not a line-by-line description of the current implementation and not a claim that every requirement below is already implemented.

The implementation is the durable audit-metadata boundary for the Level 1 Foundation EventBus subsystem. It must preserve an accurate, access-controlled, recoverable record of auditable event operations without becoming an event-delivery engine, a general-purpose database, or a payload archive.

The governing principle is:

> An audit record is evidence of a specifically defined operation and outcome. It must never claim that an operation was committed, delivered, authorized, or completed unless the responsible component can prove that fact.

The source file must remain implementation-focused. Public types and contracts belong in `include/GPlatform/Events/EventAuditStore.hpp` and the established EventBus security/context interfaces. This document defines how the implementation must honor those contracts.

## 2. Architectural ownership

**Canonical owner:** Level 1 — Foundation / EventBus.

**Implementation:** `Levels/Level_1_Foundation/EventBus/src/EventAuditStore.cpp`

**Public contract:** `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventAuditStore.hpp`

**Primary dependencies:**
- `EventJournal`: framed durable storage, replay, append outcomes, rewrite/compaction, recovery and process-level file ownership.
- `EventSecurity`: `EventPrincipal`, `EventAccessController`, `EventAuthorizationRequest`, `EventOperation`, `EventAuditRecord` and `EventAuditSink`.
- `EventContext`: event identity and classification semantics used by authorization.
- Standard C++20 library facilities for containers, synchronization, filesystem paths, byte encoding, time and error handling.

The store owns:
- Validation of audit metadata at the persistence boundary.
- Data minimization and classification-driven redaction.
- Logical audit cursor allocation and high-water preservation.
- Versioned record encoding and strict decoding.
- Coordination of durable append and recovery through `EventJournal`.
- The retained in-memory record view and indexes derived from durable records.
- Authenticated and authorized query, pagination and explicit retention deletion.
- Health state, error reporting and the distinction between committed data and maintenance failures.

The store does not own:
- Event publication, dispatch, routing, subscriptions, callback execution or delivery retries.
- Event payload storage or payload serialization.
- Credential issuance, identity-provider integration or the global authorization policy.
- Business-level interpretation of arbitrary outcome/reason strings.
- General application logging, tracing or metrics aggregation.
- Replication, remote shipping, external notarization or cryptographic tamper-proofing unless a separate contract and implementation are introduced.

No caller may access the journal, cursor allocator, indexes or mutex through private implementation details. Higher-level layers interact through the public API and the `EventAuditSink` abstraction.

## 3. Relationship with neighboring components

| Component | Its responsibility | Required boundary |
|---|---|---|
| EventBus | Publishes, routes and delivers events | Emits audit metadata through the sink contract; does not depend on this file's storage layout |
| EventHistory | Bounded in-memory diagnostic history | Is not the durable audit source and must not be presented as compliance evidence |
| EventJournal | Physical record framing, checksums, append, replay, rewrite, backup/recovery and process lock | Does not interpret audit fields, redact metadata or authorize investigators |
| EventSecurity | Principal authentication and operation authorization | Supplies policy decisions; the store enforces them at protected read/delete boundaries |
| EventContext | Event identity, scope and classification metadata | Supplies the semantics used to build authorization context |
| Diagnostics/Logging | Runtime health and operational diagnostics | May expose safe health/error information but must not leak protected audit values |

An audit metadata record is not an event payload. Payload bytes, credentials, tokens, secrets, arbitrary user content and object graphs must never be persisted by this component.

## 4. Domain contract and record semantics

The logical audit record must describe one auditable operation. Its fields must have stable, documented meanings:

- **Operation:** a validated member of the EventBus operation vocabulary.
- **Event identity:** stable event ID where one exists.
- **Event type:** a validated, bounded event type name.
- **Subject:** actor identity or subject metadata, minimized according to classification.
- **Source:** originating component/service identity, not arbitrary payload text.
- **Tenant/workspace:** scope identifiers required for investigation, subject to classification policy.
- **Channel:** logical channel metadata, subject to classification policy.
- **Outcome:** a bounded and documented outcome vocabulary wherever possible.
- **Reason:** a bounded explanation, never a dump of credentials, payloads or uncontrolled exception contents.
- **Timestamp:** operation time, with documented clock source, precision and interpretation.
- **Classification:** the classification that governs persistence minimization and access.
- **Cursor:** store-assigned logical ordering token, never caller-controlled.

The implementation must distinguish attempted, accepted, durably committed, delivered, replayed and deleted operations. In particular, an EventBus publish result must not be translated into an audit outcome of “delivered” unless delivery has actually been confirmed by the relevant delivery contract.

Caller-provided `cursor` values must be ignored or rejected at the boundary. Only the store assigns the durable cursor.

## 5. Cursor allocation and continuity

The logical cursor is a monotonically increasing unsigned sequence in the single-writer domain protected by the journal's process lock and the store's synchronization.

Required invariants:

1. Cursor zero is invalid.
2. A committed record receives exactly one logical cursor.
3. A cursor is never reused, including after retention removes every record.
4. Cursor advancement occurs only after `EventJournal` confirms `Committed`.
5. A known `NotCommitted` append does not consume a cursor.
6. A `DurabilityUncertain` append freezes further writes until reopen/recovery resolves the durable state. The uncertain cursor must not be reused in the same live state.
7. Cursor values are independent of vector indexes, timestamps, event IDs and physical journal sequence numbers.
8. Retention may create gaps. A gap is not, by itself, evidence of corruption.
9. A page continuation means “continue strictly after this cursor”; it does not mean that the next record must have cursor + 1.
10. Cursor exhaustion is a terminal capacity condition. The implementation must fail closed rather than wrap or reuse values.

The journal checkpoint must preserve the high-water mark even when no audit record remains. Checkpoint decoding must reject malformed payloads, trailing bytes, regression and values that cannot be advanced safely.

Arithmetic must be written to avoid unsigned overflow. Do not express validation using an addition that can wrap before the comparison. Check the maximum value explicitly before computing the next cursor.

## 6. Durable append protocol

The required append state transition is:

1. Receive immutable caller metadata.
2. Validate enum domains, required fields, lengths, timestamp representability and semantic constraints.
3. Apply mandatory classification-based minimization before serialization.
4. Encode a versioned, bounded byte payload.
5. Append through `EventJournal::AppendDetailed`.
6. Interpret the exact append status.
7. Only on `Committed`, advance the logical cursor and make the committed record visible in memory.
8. Update all indexes consistently with the retained entry.
9. Apply retention/compaction according to the configured policy.
10. Publish health/error information without rewriting the meaning of the already completed append.

The three journal outcomes are not interchangeable:

| Journal status | Required store behavior |
|---|---|
| `Committed` | Advance cursor; expose the record as durably committed; update indexes |
| `NotCommitted` | Do not expose the record as committed; do not consume the cursor; retain a safe diagnostic |
| `DurabilityUncertain` | Mark the writer unhealthy; reject subsequent writes until controlled reopen/recovery |

A failure during retention after a committed append must not cause the implementation to claim that the append failed. The record is committed; compaction/retention maintenance failed. Those facts must remain separately observable.

The `EventAuditSink::Record(const EventAuditRecord&) noexcept` interface cannot return an append result. Therefore:
- The implementation must not throw across the `noexcept` boundary.
- A caller must not infer durable audit success from a successful EventBus publish alone.
- Store health and last failure must be observable through a safe monitoring contract.
- If the sink contract is ever extended, it must preserve source compatibility deliberately and define how publishers react to audit failure.
- Error reporting itself must be exception-safe. An allocation failure while constructing an error string must not escape a `noexcept` function and terminate the process.

The implementation must avoid a false-success window in which a record is visible to queries before the journal's commit boundary has succeeded.

## 7. Recovery and startup validation

Construction/reopen must establish journal ownership before replay or mutation. The journal's process lock is the authority for exclusive file access; the store mutex alone is not a cross-process lock.

Recovery must:
- Replay physical journal records in deterministic order.
- Accept only explicitly supported audit record and cursor-checkpoint record types.
- Validate record type, schema version, operation, classification, cursor, timestamp and every field length.
- Reject truncated fields, invalid enum values, impossible cursor transitions, trailing bytes and unsupported record versions.
- Restore the cursor high-water mark from both audit records and checkpoints.
- Reconstruct retained entries and every query index from validated durable records.
- Preserve the distinction between a journal-level recoverable incomplete tail and an invalid complete audit record.
- Fail closed when the resulting audit history cannot be trusted; it must not silently skip an invalid record and present the remaining subset as complete history.
- Expose the journal recovery report where operationally appropriate, without leaking protected record contents.

Recovery must be deterministic: the same valid journal and supported schema version produce the same retained records, cursor high-water mark and index contents.

A startup retention failure must not leave a store that appears healthy. The chosen state must be explicit: either construction fails or the object opens in a clearly unhealthy/read-only state with a documented recovery path. It must not accept writes when its retained view and durable file have diverged.

## 8. Binary format, bounds and forward compatibility

The audit journal format is a persistent protocol, not an incidental in-memory representation.

The format contract must specify:
- Stable record type and schema version.
- Explicit byte order.
- Fixed-width integer representation.
- Signed timestamp representation and supported time range.
- String encoding and whether validation requires UTF-8.
- Length-prefix width and maximum bytes per field.
- Maximum total audit record payload.
- Required and optional fields.
- Unknown-field and unknown-version behavior.
- Compatibility/migration policy.

The decoder must use checked offset arithmetic. Before reading N bytes, it must prove that N bytes remain without allowing subtraction or addition to underflow/overflow. It must reject oversized length prefixes before allocation. It must reject trailing bytes unless a versioned extension explicitly permits them.

Timestamp conversion must avoid implementation-defined or undefined behavior when converting between signed clock durations and unsigned wire values. Negative timestamps, values beyond the supported clock range and arithmetic overflow must have explicit handling.

The format must not serialize native struct memory, compiler padding, pointers, `size_t`, or platform-dependent enum layout. Enum values must be explicitly range-checked and encoded using specified widths.

A future incompatible schema must use a new version or a formally specified compatible extension. Unknown future versions must never be decoded as the current format by guesswork.

## 9. Privacy, classification and redaction

Redaction is mandatory and must occur before bytes reach the journal. It must be deterministic, centralized and covered by tests.

At minimum, classification policy must define the fields retained for every supported classification. The current policy intent is:
- Confidential: omit subject and source; replace free-form reason with a fixed redaction marker.
- Restricted: additionally omit tenant, workspace and channel.
- Lower classifications: retain only metadata approved by the governing policy.

The implementation must not assume that clearing a few string fields is a complete privacy policy. The policy must also consider event type, outcome, event ID, timestamps, correlation metadata if introduced later, error text and any future fields.

Additional requirements:
- Never persist credentials from `EventPrincipal`.
- Never persist payload bytes or arbitrary payload-derived strings.
- Do not include raw secrets or protected field values in `LastError()`, exceptions, logs or metrics labels.
- Avoid retaining unredacted temporary copies longer than necessary.
- Define whether empty identifiers are valid after redaction and how indexes treat them.
- Ensure redaction is applied consistently during normal writes, imports and any future migration path.
- Document that redaction is not encryption.

The journal directory and file must be private to the application/service identity. Backups, temporary rewrite files and lock files require equivalent access controls. Encryption at rest, key rotation and cryptographic integrity/authenticity require explicit implementation in the storage/security layer; they must not be claimed merely because the record is redacted or the journal has checksums.

## 10. Authentication, authorization and tenant isolation

Every query and every explicit deletion operation must authenticate the supplied principal using the injected `EventAccessController`. The store must not trust the caller's `authenticated` boolean as proof of identity.

Authorization must be evaluated against the authenticated principal and the operation being requested. For record-level replay, the authorization request must carry the relevant event identity, event type, source, tenant, workspace, channel and classification context, subject to the policy's visibility constraints.

Tenant/workspace isolation requirements:
- A principal scoped to a tenant is constrained to that tenant.
- A principal scoped to a workspace is constrained to that workspace.
- A conflicting explicit filter is rejected, not silently broadened or rewritten into another tenant.
- Empty/unscoped principals must not automatically become administrators.
- Global retention deletion requires an explicitly authenticated, authorized unscoped administrator according to the security contract.
- Record-level authorization must be applied to every returned record, not only once to the page.
- Authorization failures must not leak whether a protected record exists, unless the policy explicitly permits that disclosure.
- A failed authorization decision must not be confused operationally with a successful empty query. The API/diagnostics contract should preserve a safe distinction between “no matching visible records” and “query failed” without leaking record existence.

The access controller is an injected policy authority. The store must not hardcode role names, tenant hierarchy, administrator identities or application-specific business rules.

## 11. Query semantics and pagination

A query must:
1. Clear output and error state deterministically at entry.
2. Authenticate the principal.
3. Derive an effective scope from the authenticated principal.
4. Reject conflicting scope filters.
5. Clamp the requested page size to the configured maximum.
6. Select the smallest useful candidate index when safe.
7. Apply all filters, including `afterCursor`, to each candidate.
8. Authorize each candidate for replay before including it.
9. Return records in ascending logical cursor order.
10. Set `nextCursor` to the last returned record, not to a guessed next cursor.
11. Set `hasMore` only when at least one further authorized matching record exists beyond the returned page.

A zero page limit must have a documented, tested meaning. Prefer rejecting it or returning a well-defined empty page without accidentally scanning/authorizing an unbounded result set.

Pagination must remain stable across retention gaps and restart. The implementation must not use physical journal sequence or current vector position as a public continuation token.

Authorization callbacks may be expensive or may have their own synchronization. The store must document lock ordering and avoid deadlocks/re-entrancy hazards. If authorization is performed while holding the store mutex, that constraint must be explicit and proven safe; otherwise take an immutable candidate snapshot under lock and authorize outside the lock while preserving the documented snapshot semantics.

The query contract must define what happens if retention runs concurrently with a query. A query must see a consistent snapshot or a documented weakly consistent result, never dangling references or partially rebuilt indexes.

## 12. Index design and consistency

Indexes are derived state. The journal remains the source of truth.

The implementation may maintain indexes for:
- Logical cursor to retained entry position.
- Event type.
- Subject.
- Tenant.
- Workspace.
- Channel.
- Operation.

Requirements:
- Indexes are rebuilt from validated journal records at startup.
- Append updates the retained vector and all indexes as one logical critical section.
- Compaction rebuilds or remaps indexes only after the durable rewrite succeeds.
- A failed rewrite must not publish a partially compacted in-memory view.
- Empty/redacted keys must have defined semantics and should not create misleading high-cardinality buckets.
- Index cursor vectors must preserve ascending cursor order.
- Query candidate selection must never omit a valid match.
- Index corruption/inconsistency must be detectable in debug/test validation.
- Memory growth must be bounded by configured retained-record limits and field limits.
- Index maintenance must be included in performance measurements.

The implementation must not rely on unordered-map iteration order for externally visible query ordering.

## 13. Retention, compaction and deletion

Retention is a data-governance operation as well as a storage operation.

The policy must support:
- A positive time-based retention window.
- A positive maximum retained-record count.
- Deterministic behavior when both limits apply.
- Explicit authorized purge.
- Stable cursor high-water preservation after all records are removed.
- Atomic publication of the compacted journal through the EventJournal rewrite contract.
- Clear behavior on disk-full, permission, rename, flush or backup failure.

The retention algorithm must not assume that caller-supplied timestamps are monotonically increasing. It must evaluate every retained record or use a separately validated ordering invariant.

The implementation must define behavior for future timestamps, clock rollback and timestamps outside supported ranges. Retention must not silently delete recent records because of arithmetic overflow or an invalid clock value.

A compaction operation must:
1. Determine the exact retained set.
2. Construct the replacement journal, including a cursor high-water checkpoint.
3. Commit the replacement through the journal's atomic rewrite protocol.
4. Only after success publish the replacement entries and rebuilt indexes.
5. Preserve the old consistent in-memory/durable state if rewrite fails.

Retention failure after a committed append is a maintenance failure, not an append rollback. Explicit purge failure must return failure and a safe reason. The store must not claim secure erasure from ordinary file rewrite; filesystem snapshots, SSD wear leveling and backups may retain historical bytes.

## 14. Concurrency and lifecycle

The implementation must document its synchronization model and guarantee:
- No data race on health state, error state, cursor, entries or indexes.
- A single serialized logical append order.
- No query observes partially appended or partially compacted state.
- No index points outside the retained entry collection.
- No mutation races with journal replay/rewrite.
- Journal process locking prevents unsupported concurrent writers across processes.
- Destruction occurs only after callers stop invoking the sink and query APIs.

Lock ordering between the store mutex, EventJournal mutex and external access-controller callbacks must be explicit. Avoid calling unknown/re-entrant external code while holding internal locks unless the contract proves that it is safe.

The implementation must be safe under concurrent Record, Query, PurgeExpired, Size, LastCursor and LastError calls. Tests must exercise mixed operations, not only isolated single-thread paths.

If the store is unhealthy after uncertain durability or failed recovery, its behavior must be deterministic. Read availability, write rejection and recovery requirements must be documented independently.

## 15. Error handling and health model

The store must expose enough information to diagnose failures without exposing protected audit content.

Health states should distinguish at least:
- Healthy and writable.
- Healthy but maintenance warning (for example, a committed append followed by failed compaction).
- Write-disabled due to uncertain durability.
- Recovery failed/untrusted.
- Cursor space exhausted.
- Closed/stopping, if lifecycle management introduces such a state.

Error handling requirements:
- Public methods must initialize output parameters predictably.
- Boolean-returning methods must set a useful error on failure and clear it on success.
- `Record noexcept` must catch all exceptions and remain safe even if diagnostic allocation fails.
- Do not overwrite a more severe durability/recovery failure with a later low-value message.
- Do not clear a health failure merely because a subsequent query succeeds.
- Distinguish append failure, post-commit maintenance failure and authorization failure.
- Do not include secrets, credentials, raw payloads or unredacted fields in diagnostics.
- Provide a stable machine-readable error category if the API evolves; do not force callers to parse free-form English strings.

The last-error accessor is a diagnostic snapshot, not a transactional proof of the outcome of a particular concurrent Record call. If callers need per-operation certainty, a result-bearing API or health/event notification contract is required.

## 16. Performance and resource limits

The implementation must be bounded and measurable.

Required limits:
- Maximum bytes per string field.
- Maximum encoded audit record size.
- Maximum retained record count.
- Maximum query page size.
- Journal-level file and record limits.
- Bounded temporary allocations during decode and compaction.
- Explicit behavior when the configured limits are exceeded.

Performance expectations:
- Append is serialized and durable; latency must be measured rather than hidden.
- Indexed queries should select the smallest candidate set where practical.
- Query complexity and authorization-call count must be observable in benchmarks.
- Startup replay and index rebuild must be measured at realistic journal sizes.
- Compaction cost, peak memory and temporary disk-space requirements must be measured.
- No unbounded background work or hidden retry loop may be introduced in this source file.

Do not introduce asynchronous buffering that acknowledges records before durable commit. Any future batching must define flush, crash-loss, backpressure and shutdown semantics and must not weaken the declared durability boundary silently.

## 17. Observability

Safe diagnostics should include:
- Current health state.
- Retained record count.
- Last logical cursor/high-water mark.
- Journal storage bytes and last recovery report where available.
- Append committed/not-committed/uncertain counts.
- Query count, latency and authorization-denial count without protected labels.
- Retention/compaction attempts, duration and failures.
- Recovery failures and malformed-record detection.
- Index rebuild duration and memory estimates where practical.

Metrics must avoid unbounded cardinality and must not label values with subject, tenant, workspace, event payload or other sensitive identifiers unless an explicit privacy review approves it.

Observability is not a substitute for durable audit records. The audit store must not recursively attempt to audit its own low-level storage failure through the same failing sink.

## 18. Testing requirements

Tests must validate the contract, not merely the current happy path.

### 18.1 Record and encoding
- Every valid operation and classification.
- Invalid enum values and invalid required fields.
- Maximum allowed string length and one byte beyond it.
- Maximum total payload and overflow boundaries.
- Empty strings and redacted fields.
- Golden byte fixtures for each supported format version.
- Invalid byte order assumptions, truncated fields, oversized lengths and trailing bytes.
- Negative, extreme and unrepresentable timestamps.

### 18.2 Durability and recovery
- Append, destroy and reopen.
- Cursor continuity after restart.
- Full purge followed by reopen and append.
- Record-count retention and time retention.
- Journal incomplete-tail recovery.
- Corrupt complete record rejection.
- Unknown record type/version rejection.
- Duplicate, zero, regressing and exhausted cursors.
- Malformed/regressing checkpoint rejection.
- Append fault injection before write and after write before flush.
- All three append statuses and correct write-disable behavior.
- Compaction failure after a committed append.
- Rewrite atomicity and preservation of the previous valid state.

### 18.3 Security and privacy
- Authentication failure.
- Replay authorization denial.
- Delete authorization denial.
- Tenant and workspace auto-scoping.
- Conflicting cross-tenant/workspace filters.
- Unscoped non-admin deletion rejection.
- Confidential and Restricted redaction for every sensitive field.
- No credential/payload persistence.
- No protected values in errors or metrics.
- No existence leakage through unauthorized queries beyond the documented policy.

### 18.4 Query and indexes
- Every individual filter and combinations of filters.
- Smallest-candidate selection correctness.
- Cursor gaps and pagination across gaps.
- Exact page boundary and hasMore behavior.
- Zero and maximum page limits.
- Redacted/empty index keys.
- Index rebuild equality after restart.
- Index consistency after append and compaction.
- Query consistency during concurrent retention.

### 18.5 Concurrency and lifecycle
- Concurrent writers serialize and never duplicate cursors.
- Concurrent readers see consistent snapshots.
- Mixed Record/Query/Purge/Size/LastCursor/LastError stress.
- Access-controller callback re-entrancy and lock-order tests where supported.
- Destruction after caller quiescence.
- ThreadSanitizer run where the platform/toolchain supports it.

### 18.6 Test quality
- Prefer deterministic temporary directories unique per test/process.
- Avoid a shared hard-coded temporary filename that can collide across parallel test processes.
- Use assertions that remain active in the configured test build; do not rely on `assert` if Release/NDEBUG can remove the verification.
- Clean up journal, lock, backup and temporary rewrite files.
- Verify persisted bytes as well as public query results.
- Add regression tests for every discovered defect.
- Keep tests registered in the existing EventBus CTest target; do not create an unrelated build/test framework.

## 19. Build and integration contract

The source must:
- Compile as part of the existing EventBus library target and supported C++ standard.
- Include dependencies directly rather than relying on accidental transitive includes.
- Avoid platform-specific storage behavior in this file; delegate it to EventJournal.
- Preserve the public `EventAuditSink` contract and ABI expectations of the library.
- Avoid circular dependencies between EventBus, EventSecurity and EventJournal.
- Keep implementation details private and avoid exporting internal codec helpers.
- Be covered by the existing EventAuditStore test target and relevant sanitizer/build configurations.

The integration path is:
1. The application creates a private audit directory and validates filesystem permissions.
2. The application constructs `EventAuditStoreOptions`.
3. It constructs a shared `EventAuditStore` instance.
4. It supplies that instance through `EventBusConfig::auditSink`.
5. The store outlives every EventBus instance using it.
6. Authorized investigators query through the store with an authenticated principal and the configured access controller.
7. Retention deletion is performed only through the authorized deletion API.

A successful EventBus publish must not be documented as proof that the independent audit sink committed. The application must monitor audit-store health and define its own fail-open/fail-closed policy for audit outages.

## 20. API evolution recommendations

The current sink callback is `noexcept` and returns no status. This is suitable for a best-effort observer but cannot, by itself, guarantee that a publisher knows whether the audit record committed.

If stronger compliance semantics are required, evolve the API deliberately, for example with:
- A result-bearing append operation for trusted callers.
- A distinct durable-audit-required publication mode.
- A typed health state and structured error category.
- A snapshot-consistent query result carrying continuation and visibility semantics.
- Explicit schema migration tooling.

Such changes must be designed at the public header and EventBus integration level, not smuggled into this .cpp implementation alone. Do not promise transactional coupling between event publication and audit persistence unless both are committed under a real shared transaction or an explicitly proven protocol.

## 21. Non-goals and prohibited shortcuts

The implementation must not:
- Persist event payloads or credentials.
- Treat EventHistory as durable audit storage.
- Claim tamper-proofing from checksums alone.
- Claim encryption from redaction.
- Reuse cursors after uncertain durability.
- Silently skip malformed complete audit records.
- Treat an empty query result as proof that no protected record exists.
- Treat every unscoped principal as an administrator.
- Perform global purge without explicit authorization.
- Publish in-memory state before durable append commitment.
- Publish compacted in-memory state before durable rewrite success.
- Hide retention failures behind a successful append result.
- Depend on timestamps for cursor ordering.
- Expose raw sensitive values through diagnostics.
- Add unbounded memory caches, unbounded retries or implicit background threads.
- Add a second persistence format beside EventJournal without a documented architectural decision.

## 22. Acceptance criteria

The implementation is ready for production review only when all of the following are true:

- The public record and cursor semantics are documented and enforced.
- Append outcomes are handled distinctly, including uncertain durability.
- Recovery validates the complete supported format and preserves high-water state.
- Redaction occurs before persistence and is comprehensively tested.
- Authentication, record-level authorization and tenant/workspace isolation are enforced.
- Query pagination is stable across gaps, restarts and retention.
- Indexes remain consistent through append, replay and compaction.
- Retention and purge are safe, authorized and failure-atomic.
- Concurrency and lock ordering are documented and tested.
- Diagnostics expose health without leaking protected data.
- Resource bounds and performance are measured.
- Fault-injection, corruption, recovery, security, concurrency and regression tests pass.
- The existing EventBus build and test integration remains intact.

A requirement in this document is not considered implemented merely because it is described here. Implementation, automated verification and review evidence are required before marking any acceptance criterion complete.

## 23. Related source files

The following files define the immediate contract surface and should be reviewed together when changing this implementation:

- `include/GPlatform/Events/EventAuditStore.hpp`
- `include/GPlatform/Events/EventSecurity.hpp`
- `include/GPlatform/Events/EventContext.hpp`
- `include/GPlatform/Events/EventJournal.hpp`
- `src/EventJournal.cpp`
- `tests/EventAuditStoreTests.cpp`
- `tests/EventJournalTests.cpp`
- `tests/EventSecurityTests.cpp`
- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `EventAuditStore.md`
- `include/GPlatform/Events/EventAuditStore.README.md`
- `SECURITY.md`

These references are the focused dependency surface for this document. They are not a claim that every file in the GPlatform repository has been exhaustively re-read for this task.
