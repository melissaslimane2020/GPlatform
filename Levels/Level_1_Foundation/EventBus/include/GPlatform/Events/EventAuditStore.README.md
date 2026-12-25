# EventAuditStore — Architectural Contract and Production Requirements

## 1. Purpose

`GPlatform::Events::EventAuditStore` is the durable, security-enforced audit metadata repository owned by the Level 1 EventBus subsystem. It preserves a trustworthy, queryable account of security-relevant and operationally significant event operations across process restarts.

The store is an audit facility, not a second event-delivery engine, not a general-purpose event database, and not a replacement for the EventBus history view. Its purpose is to answer questions such as:

- Which auditable operation was attempted or completed?
- Which event identity and event type did it concern?
- Which actor, source, tenant, workspace, and channel were involved, subject to classification policy?
- When did the operation occur, what outcome was recorded, and why?
- Can an authorized investigator retrieve the record and verify the continuity of the retained audit sequence?

The implementation and its callers must preserve the distinction between an attempted operation, an accepted operation, a committed durable record, and a successfully delivered event. An audit record must never imply a stronger outcome than the producer can prove.

## 2. Ownership and architectural boundaries

**Canonical owner:** Level 1 — Foundation / EventBus.

**Public interface:** `GPlatform/Events/EventAuditStore.hpp`.

**Implementation responsibility:** the EventBus subsystem, with durable byte-level storage delegated to `EventJournal` and identity/classification/authorization contracts supplied by the EventBus security and context types.

The store owns:

- Audit-record validation at its persistence boundary.
- Redaction and minimization before durable persistence.
- Assignment and continuity of the logical audit cursor.
- Encoding and decoding of the audit record schema.
- Durable append and recovery coordination through the journal.
- In-memory query indexes derived from retained durable records.
- Authorized query, pagination, and retention deletion.
- Its own health state and observable failure information.

The store does not own:

- Event publication, routing, subscription, callback execution, retries, or delivery acknowledgements.
- Event payload serialization or payload retention.
- Authentication credential issuance, identity-provider integration, or the global authorization policy.
- The business meaning of event types or the correctness of caller-supplied outcome descriptions.
- General application logging, tracing, metrics aggregation, or user-facing compliance workflows.
- Cross-process replication, remote audit shipping, or tamper-proof external notarization unless a separate, explicit subsystem contract is introduced.

Higher-level systems may request audit operations through the public contract. They must not reach into the store's private journal, indexes, cursor allocator, or synchronization state.

## 3. Relationship to neighboring EventBus components

| Component | Responsibility | Boundary with EventAuditStore |
|---|---|---|
| EventBus | Publish, route, subscribe, authorize event operations, and coordinate delivery | Emits audit metadata through the audit-sink contract; does not own the store's persistence format |
| EventHistory | Bounded in-memory diagnostic history | Provides a short-lived operational view; it is not the durable audit source |
| EventJournal | Framed durable records, checksums, process-level file ownership, replay, rewrite, backup, and recovery primitives | Supplies physical persistence; it does not interpret audit fields, classify them, authorize investigators, or apply audit policy |
| EventSecurity | Principal authentication and operation authorization | Supplies policy decisions; the store must enforce those decisions at each protected read/delete boundary |
| EventContext | Event identity, tenant/workspace/channel metadata, and data classification | Supplies event context; the store persists only the explicitly approved audit metadata |
| Logging/Diagnostics | Runtime diagnostics and failure reporting | May report store health and failures without copying confidential audit values into ordinary logs |

A durable audit record is not an event payload. Payload bytes, secrets, credentials, arbitrary user content, and application object graphs must not be persisted by this component.

## 4. Core domain model

### 4.1 Audit record

An audit record represents one meaningful operation concerning an event or its governed lifecycle. Its semantic fields should cover:

- **Operation:** a validated operation from the EventBus operation vocabulary, such as publish, subscribe, deliver, replay, delete, or manage.
- **Event identity:** the stable event identifier, where one exists.
- **Event type:** the registered or otherwise validated event type name.
- **Actor/subject:** the authenticated actor identity, after applying classification policy.
- **Source:** the originating component or service, not an arbitrary payload fragment.
- **Tenant and workspace:** scope identifiers required for isolation and investigation, subject to redaction policy.
- **Channel:** the logical event channel, subject to classification policy.
- **Outcome:** a bounded, documented outcome vocabulary or a carefully constrained description.
- **Reason:** a bounded explanation that must not contain credentials, payload data, or uncontrolled exception dumps.
- **Timestamp:** the event-operation time with a documented clock source and precision.
- **Classification:** the data classification that controls minimization and visibility.
- **Cursor:** the store-assigned logical position used for stable ordering and continuation.

The store must distinguish fields supplied by a caller from fields assigned by the store. In particular, the caller must not be able to choose or overwrite the durable cursor.

### 4.2 Cursor contract

The logical cursor is a monotonically increasing unsigned sequence assigned by one serialized writer domain for the lifetime of the audit journal.

The contract must guarantee:

1. A cursor is non-zero and is never reused.
2. A cursor is advanced only after the corresponding journal append is confirmed committed.
3. A cursor is never derived from a vector index, timestamp, event ID, or physical journal sequence.
4. Retention and compaction may create gaps in the retained cursor sequence; gaps are expected and must not be interpreted as corruption.
5. The last cursor/high-water mark survives removal of all currently retained records and survives process restart.
6. A cursor checkpoint must be validated during recovery and must never move the high-water mark backwards.
7. Cursor exhaustion is a terminal capacity condition. The store must fail closed rather than wrap to zero or reuse an earlier value.
8. A page continuation cursor means “continue after this logical position,” not “the next record is cursor + 1.”

The physical sequence assigned by EventJournal and the logical audit cursor serve different purposes. They must not be conflated.

## 5. Persistence and durability contract

The store must use the journal as its durable append boundary. It must not report a record as committed merely because it has been encoded, placed in memory, indexed, or accepted by a queue.

The append lifecycle is:

1. Validate the incoming metadata and classification.
2. Apply the mandatory redaction/minimization policy.
3. Encode a versioned, bounded audit record.
4. Attempt the durable journal append.
5. Advance the logical cursor only when the journal confirms commitment.
6. Publish the committed record into the in-memory retained view and indexes.
7. Apply retention/compaction according to the configured policy.
8. Expose any post-commit maintenance failure without misreporting the already committed append as uncommitted.

The implementation must treat the journal's append outcomes distinctly:

- **Committed:** the append reached the journal's documented durability boundary.
- **Not committed:** the append is known not to have been committed; the logical cursor remains available for the next attempt.
- **Durability uncertain:** the bytes may have reached storage, but the required durability guarantee cannot be established. The store must stop accepting further writes until a controlled reopen/recovery establishes the actual state. It must not reuse the uncertain cursor in the same live state.

The exact durability guarantee is bounded by the operating system, filesystem, storage device, and EventJournal contract. Documentation and diagnostics must not claim protection against arbitrary hardware loss, malicious filesystem modification, or remote replica failure unless those guarantees are separately implemented and verified.

### 5.1 Recovery

On opening the store:

- Acquire the journal's exclusive process-level ownership before replay or mutation.
- Replay the journal in physical order.
- Recognize only supported audit record and cursor-checkpoint record types.
- Reject malformed, truncated (after journal recovery policy has been applied), unsupported, duplicated, zero, or regressing logical cursors.
- Validate every field length, enum value, timestamp representation, and trailing byte.
- Reconstruct the retained record collection and all query indexes from validated durable records.
- Restore the logical high-water mark from both records and checkpoints.
- Fail construction or expose a clearly unusable state if the durable history cannot be trusted. Never silently skip an invalid audit record and continue as though the history were complete.

Recovery must be deterministic: the same valid journal and the same supported schema version must reconstruct the same logical records, cursor high-water mark, and index contents.

### 5.2 Format evolution

The on-disk record type must identify a versioned audit schema. A future format change must define:

- A new version identifier or an explicitly compatible extension mechanism.
- Field encoding, byte order, integer widths, string encoding, and maximum lengths.
- Required versus optional fields and their defaults, if any.
- Validation rules and rejection behavior.
- Migration or compatibility policy for retained historical records.
- Tests using fixed golden byte sequences and older supported fixtures.

Unknown future record versions must not be misinterpreted as the current schema. A reader must fail explicitly or use a documented migration path.

## 6. Privacy, classification, and data minimization

Classification is a persistence and disclosure policy, not merely descriptive metadata. Redaction must happen before encoding and before any data reaches the journal.

The policy must be monotonic: increasing classification may remove or mask fields, but must never reveal additional information.

At minimum:

- **Public:** only fields explicitly approved for public audit visibility may remain.
- **Internal:** operational metadata may be retained for authorized internal investigation.
- **Confidential:** direct actor/source or other identifying metadata must be minimized according to the approved policy.
- **Restricted:** tenant, workspace, channel, and other identifying scope metadata must be removed or transformed where the policy requires it.

The exact field-to-classification matrix must be explicit, centrally reviewed, and covered by tests. It must not be inferred independently by each caller.

Additional requirements:

- Never persist event payloads, principal credentials, access tokens, passwords, private keys, or raw authentication material.
- Do not copy arbitrary exception messages into audit reasons.
- Bound every string and the total encoded record size before allocation or write.
- Reject embedded NUL or invalid text if the chosen format requires valid UTF-8.
- Avoid storing redundant identifiers when they increase privacy exposure without audit value.
- Ensure query results never restore fields removed before persistence.
- Keep ordinary diagnostic messages free of record contents and credentials.
- Treat backups, recovery copies, and temporary compaction files as audit data with the same access and retention protections as the primary journal.

Redaction is irreversible at this layer. If an investigation requires a more detailed record, that detail must be captured through a separately authorized and explicitly classified mechanism rather than bypassing the store's policy.

## 7. Authentication, authorization, and isolation

Every query and retention-deletion operation must authenticate the supplied principal and authorize the requested operation through the configured access controller. A caller-provided `authenticated` flag is not proof of identity; authentication must be performed by the trusted controller.

### 7.1 Query authorization

- Query access requires the appropriate replay/read authorization.
- Authorization must be evaluated against the authenticated principal and the relevant record context.
- Tenant and workspace scope must be derived from the authenticated principal when that principal is scoped.
- A caller must not widen its scope by supplying a different tenant or workspace filter.
- A mismatch between an explicit filter and the authenticated scope must fail closed.
- Authorization denial for an individual record must not disclose that record's contents.
- A query must not return records from another tenant or workspace through an index-selection or pagination shortcut.
- An unscoped administrative query requires a principal explicitly authorized for that scope.

### 7.2 Deletion and retention authorization

Retention purge is a destructive operation. It must require the dedicated delete authorization and an administrator scope that is permitted to perform the requested global retention action.

A tenant-scoped principal must not trigger a global purge. If scoped deletion is ever supported, it must be a separately specified operation with its own authorization, cursor, compaction, and audit-of-deletion semantics.

The authorization controller is a policy dependency. The store must not implement a permissive fallback if authentication or authorization fails, and must not interpret an empty error string as approval.

### 7.3 Avoiding policy leaks and lock hazards

Authorization callbacks are external policy code. The design must define whether they may be invoked while the store mutex is held. Prefer snapshotting the minimal candidate records under the lock, releasing the lock, and then authorizing them, provided that doing so preserves the documented consistency and deletion semantics. If authorization must run under the lock, document the reentrancy/deadlock restriction and test it.

A policy denial should be distinguishable from an I/O or corruption failure for the caller, but must not reveal confidential record metadata.

## 8. Query, filtering, indexing, and pagination

The query contract must be deterministic, bounded, and safe under retention.

Supported filters should include the operation, event type, subject, tenant, workspace, channel, and an exclusive `afterCursor` continuation position. Empty filters mean “no constraint” only where that behavior is explicitly documented.

Requirements:

- Apply the authenticated tenant/workspace scope before selecting or returning candidates.
- Combine all supplied filters with logical AND semantics.
- Use indexes only as candidate accelerators; always verify the complete filter against each candidate record.
- Preserve ascending logical cursor order in every result page.
- Enforce a configured maximum page size. A zero limit must have documented behavior and must not accidentally mean “unbounded.”
- Set `nextCursor` to the cursor of the last record actually returned, not the last candidate examined.
- Set `hasMore` only when at least one additional authorized matching record exists beyond the returned page.
- Authorization-denied records must not leak through result counts, cursor movement, or page metadata.
- If no matching records exist, return an empty page with a stable continuation value and no fabricated cursor.
- Bound CPU, memory, and authorization work for broad queries.
- Define the consistency model when records are appended or purged while a multi-page query is in progress.

The in-memory indexes are derived state. They must be rebuildable from the durable journal and must never be treated as the source of truth.

Every index must have an explicit purpose and memory cost. Indexes for high-cardinality fields must be justified by measured query patterns. Empty values should not create unbounded or misleading index buckets. Index updates and rebuilds must be atomic from the perspective of readers.

### 8.1 Pagination under retention

A continuation cursor may refer to a record that has since been purged. The next query must still behave correctly by returning records whose logical cursor is greater than the supplied cursor. Clients must not assume that every cursor remains queryable forever.

If stable multi-page snapshots are required, a cursor alone is insufficient. The API must then add a snapshot/high-water token or explicitly state that pages observe a moving retained set. The implementation must not imply snapshot isolation without providing it.

## 9. Retention, capacity, and compaction

Retention has two independent controls:

- A time horizon based on the audit record timestamp.
- A maximum retained record count.

The effective retained set must satisfy both constraints. The policy for records with future timestamps, clock rollback, and out-of-order timestamps must be explicit. Cursor order, not wall-clock timestamp, remains the authoritative query order.

Compaction must:

1. Select the retained logical records according to the documented policy.
2. Preserve their logical cursors exactly.
3. Write a high-water checkpoint even when no audit records remain, if the cursor has advanced.
4. Use EventJournal's safe rewrite/atomic-replacement contract.
5. Publish rebuilt in-memory entries and indexes only after the durable rewrite succeeds.
6. Preserve the prior valid journal if staging or replacement fails.
7. Report a post-append compaction failure without pretending that the already committed audit append was rolled back.
8. Avoid unbounded staging memory and respect journal file-size limits.

The store must expose its retention settings and effective health through diagnostics. It must not silently discard records because a limit was reached. Capacity behavior, disk-full behavior, and the response to a failed compaction must be explicit and testable.

Retention is not a substitute for legal hold, immutable archival, or externally governed compliance retention. Those requirements need a separate policy and storage boundary.

## 10. Concurrency and lifecycle

The store must be safe for concurrent calls from supported EventBus threads.

The contract must define:

- Whether `Record`, `Query`, `PurgeExpired`, and diagnostic accessors may run concurrently.
- The serialization point for cursor assignment and durable append.
- How index consistency is maintained during append, recovery, and compaction.
- Whether queries see a snapshot or a moving view.
- How shutdown waits for in-flight operations and prevents new writes.
- How a failed/uncertain journal transitions the store into a write-disabled state.
- Whether multiple store instances targeting the same path are rejected by the journal process lock.

No public callback, user-supplied policy callback, or arbitrary logging sink should be invoked while holding a lock unless that behavior is an intentional, documented contract with deadlock tests.

The store must not expose references, iterators, spans, or pointers into mutable internal vectors or indexes. Returned pages must own their data or use a separately documented immutable snapshot type.

The `Record` sink interface is non-throwing. The implementation must catch failures at the boundary, retain a bounded and sanitized diagnostic, and never allow an exception to escape through a `noexcept` call. This does not make a failed write successful: the failure must remain observable through health/error diagnostics and, where the calling contract permits, through a stronger result channel.

## 11. Error model and operational diagnostics

Failures must be classified sufficiently to support safe response and recovery:

- Invalid record or unsupported enum value.
- Field or record size limit exceeded.
- Encoding/decoding failure.
- Journal append known not committed.
- Journal append durability uncertain.
- Journal corruption or unsupported schema version.
- Authentication failure.
- Authorization denial.
- Tenant/workspace scope mismatch.
- Cursor exhaustion or invalid checkpoint.
- Retention/compaction failure.
- Storage unavailable, full, or permission denied.
- Store unhealthy or closed.

The API may preserve its boolean-plus-error form for compatibility, but error strings must be stable enough for diagnostics and must not be the only machine-readable classification in a production-grade contract. A typed error/status model is preferable for new API evolution.

Operational diagnostics should include safe values such as store health, retained record count, last logical cursor, journal byte size, last successful append time, last failure category, and compaction/recovery status. They must not include credentials or unredacted audit fields.

A health state must reflect whether reads and writes are actually safe. In particular, an uncertain durable append must not be represented as healthy merely because the process remains alive.

## 12. Resource and performance requirements

The store must operate within explicit bounds for:

- Maximum retained records.
- Maximum query page size.
- Maximum bytes per field and per encoded record.
- Maximum journal file size, as imposed by the journal.
- Index memory overhead.
- Replay/recovery time and peak parser memory.
- Query candidate scanning and authorization work.
- Compaction temporary disk space.

Performance claims must be measured, not inferred from the presence of hash maps. Benchmarks should cover append throughput and latency, replay time, filtered and unfiltered queries, authorization-heavy queries, compaction, and memory use at representative retained-set sizes.

The implementation should favor predictable bounded behavior over unbounded caching or hidden background work. If compaction is moved to a background worker in a future design, it must preserve single-writer ordering, crash safety, cancellation semantics, and a clearly defined visibility boundary.

## 13. Public API contract

The public header should remain a small, stable interface. Its public types and operations should express policy and behavior without exposing journal encoding, file handles, internal indexes, or lock implementation.

The expected responsibilities of the current public concepts are:

| Public concept | Contract |
|---|---|
| `EventAuditStoreOptions` | Defines the journal location and bounded retention/query policy; invalid or unsafe options are rejected before use |
| `EventAuditFilter` | Expresses conjunctive filters and an exclusive continuation cursor |
| `EventAuditPage` | Owns the returned records and communicates the continuation cursor and whether more authorized matches exist |
| `EventAuditStore` construction | Acquires exclusive storage ownership, validates/replays durable state, rebuilds indexes, and fails explicitly if recovery cannot establish trust |
| `Record` | Accepts audit metadata through the non-throwing sink boundary; redacts, validates, and durably appends or exposes a failure through health diagnostics |
| `Query` | Authenticates, scopes, authorizes, filters, and returns a bounded ordered page |
| `PurgeExpired` | Performs only an explicitly authorized retention deletion and preserves cursor continuity |
| `Size` | Returns the current retained record count, not a lifetime total |
| `LastCursor` | Returns the durable logical high-water mark, including cursors of records removed by retention |
| `LastError` | Returns a sanitized diagnostic snapshot, not an audit record or secret-bearing exception dump |

Any future public API change must preserve source compatibility where promised by the EventBus version policy, document behavioral changes, and include migration notes. Do not expose internal helper functions or persistence structs merely to make tests easier.

## 14. Required verification strategy

A production-ready EventAuditStore requires behavioral tests, not only construction tests or happy-path assertions.

### 14.1 Unit and contract tests

- Valid and invalid operation/classification values.
- Empty, maximum-length, oversized, malformed, and embedded-NUL strings.
- Stable encoding/decoding golden vectors.
- Unknown schema version and trailing-byte rejection.
- Cursor zero, duplicate, regression, gap, high-water checkpoint, and exhaustion.
- Redaction for every classification level and every protected field.
- No payload or credential bytes in the durable journal.
- Conjunctive filters, every individual index, empty values, and combined filters.
- Page-size clamping, exclusive continuation, ordering, and accurate `hasMore`.
- Query output reset and error-output behavior on every failure path.

### 14.2 Security tests

- Missing, invalid, expired, and malformed principal credentials.
- Authorization denial for replay and delete operations.
- Tenant and workspace isolation, including mismatched explicit filters.
- Unscoped administrator-only purge.
- Restricted records queried by principals with different scopes.
- No information leakage through counts, cursors, error text, or page metadata.
- Redaction before disk write and after restart.
- Re-entrant or slow authorization callbacks and lock-order safety.

### 14.3 Durability and recovery tests

- Append, close, reopen, and exact logical reconstruction.
- Known-not-committed append leaves the cursor reusable only when the journal confirms no commit.
- Durability-uncertain append disables subsequent writes until reopen/recovery.
- Corrupt checksum, incomplete tail, malformed payload, unknown record type, and invalid checkpoint.
- Retention compaction followed by restart preserves remaining cursors and the high-water mark.
- Purging every record does not reset the cursor.
- Compaction failure does not publish a partially rebuilt index or destroy the last valid journal.
- Two processes attempting to own the same journal path are handled by the journal's process lock.
- Backup/restore and filesystem failures preserve the documented recovery boundary.

### 14.4 Concurrency, stress, and fuzzing

- Concurrent producers produce unique, strictly increasing committed cursors.
- Concurrent readers never observe partially updated records or inconsistent indexes.
- Query and purge races obey the documented consistency model.
- Long-running queries remain bounded and do not deadlock with append or compaction.
- Stress tests cover capacity, high-cardinality indexes, and sustained append/query workloads.
- Fuzz the binary decoder with arbitrary bytes, truncated fields, extreme lengths, invalid enums, and random trailing data.
- Run supported address, undefined-behavior, and thread sanitizers in their intended configurations.

### 14.5 Integration and packaging

- Verify EventBus emits accurate audit metadata for successful and rejected operations.
- Verify audit failure is observable and its effect on the originating operation follows an explicit policy.
- Verify EventHistory remains independent and bounded.
- Verify a consumer can include the public header and link through the exported EventBus CMake target from an installed package.
- Verify supported platforms use the same logical format and security behavior.

Tests must use isolated temporary paths and deterministic fixtures. They must clean up journal files, lock sidecars, backups, and staging files even after assertion failures. No test may rely on a pre-existing developer machine file.

## 15. Acceptance criteria

EventAuditStore is production-ready only when all of the following are demonstrably true:

1. Its ownership and non-goals are unambiguous.
2. Audit metadata is durably persisted without event payloads or credentials.
3. Redaction occurs before persistence and cannot be bypassed by a caller.
4. Every protected query and purge is authenticated and authorized.
5. Tenant/workspace boundaries cannot be widened through filters or indexes.
6. Logical cursors are monotonic, durable across restart, and never reused after retention.
7. Recovery rejects untrustworthy data rather than silently accepting partial history.
8. Append commitment and durability uncertainty have distinct, tested outcomes.
9. Query results are bounded, ordered, correctly paginated, and authorized record by record.
10. Retention and compaction preserve cursor continuity and the last valid durable state.
11. Concurrent use is race-free and follows a documented consistency model.
12. Failures are observable without leaking sensitive audit data.
13. Resource limits and performance characteristics are measured.
14. Unit, security, recovery, concurrency, fuzz, integration, and packaging tests cover the contract.
15. Public API and on-disk format evolution follow explicit compatibility rules.

## 16. Design principles that must remain invariant

- **Durability is explicit:** in-memory acceptance is not a durable commit.
- **Privacy is enforced at the boundary:** redaction precedes serialization and storage.
- **Authorization is mandatory:** no permissive fallback exists for protected operations.
- **Cursor identity is independent:** retention never resets or reuses logical positions.
- **The journal is the persistence primitive:** the audit store owns audit semantics, not low-level file framing.
- **Indexes are disposable derived state:** the validated journal remains authoritative.
- **Failure is visible:** a failed or uncertain write is never reported as a successful audit commit.
- **Boundedness is part of correctness:** fields, records, pages, storage, and work all have explicit limits.
- **No payload creep:** this component remains a metadata audit store.
- **No delivery guarantee inflation:** recording an audit entry does not prove that downstream consumers processed an event.

---

**Architectural outcome:** EventAuditStore should provide GPlatform with a durable, privacy-aware, authorization-enforced, recoverable, and bounded audit metadata facility. Its value is not measured by how many records it can append, but by whether an authorized operator can trust what a retained record means, where it came from, what was actually committed, and how the store behaved through failure and restart.
