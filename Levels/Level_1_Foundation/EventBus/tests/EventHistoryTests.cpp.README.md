# EventHistoryTests.cpp — Bounded Event History Contract and Verification Specification

**Document status:** Normative target-state specification  
**Owning level:** Level 1 — Foundation  
**Owning system:** EventBus  
**Test source:** `Levels/Level_1_Foundation/EventBus/tests/EventHistoryTests.cpp`  
**Specification:** `Levels/Level_1_Foundation/EventBus/tests/EventHistoryTests.cpp.README.md`  
**Public API under test:** `<GPlatform/Events/EventHistory.hpp>`  
**Namespace:** `GPlatform::Events`  
**Language:** C++20  
**Build target:** `EventHistoryTests`  
**CTest identity:** `GPlatform.Events.EventHistoryTests`  
**Build owner:** `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`

This document defines the behavior that the EventHistory unit-test executable must establish. It is a normative specification and verification plan for the intended contract. It is not a report of current implementation completeness, and it does not claim that any scenario described here has already been implemented or passed.

---

## 1. Mission and verification boundary

EventHistory is the bounded, process-local diagnostic view of recent EventBus processing outcomes. EventHistoryTests.cpp must prove that this view remains correct, predictable, privacy-aware, resource-bounded, and safe to use while producers append records and diagnostic clients query them.

The test must establish the following central contract:

> For every valid append/query history, EventHistory retains no more than its configured capacity, evicts only the oldest retained entry when full, returns deterministic newest-first value snapshots, applies every requested filter conjunctively, enforces classification redaction before data becomes observable, and protects its internal state against concurrent access.

The test is a focused unit/contract suite for EventHistory itself. It must test the public API and observable values, not private ring-buffer indices, mutex state, implementation layout, or internal helper functions.

The test is not responsible for proving the complete EventBus publication pipeline, subscriber lifecycle, retry scheduling, queue backpressure, distributed delivery, durable journal recovery, or privileged audit authorization. Those concerns belong to their respective EventBus test owners.

## 2. Ownership, architecture, and non-goals

EventHistory belongs to **Level 1 — Foundation / EventBus**. It is a diagnostic cache, not an authoritative event-processing or persistence service.

| Concern | Authoritative owner | EventHistoryTests.cpp responsibility |
|---|---|---|
| Recent in-process outcome snapshots | `EventHistory` | Verify retention, ordering, filtering, redaction, and snapshot ownership |
| Event identity, timestamps, sequence, trace and scope metadata | `EventContext` / `EventId` | Supply controlled metadata and verify the history's treatment of it |
| Outcome vocabulary and delivered count | `EventStatus` / `EventHistoryRecord` | Verify exact status and delivered-count preservation |
| Event dispatch and lifecycle capture point | EventBus core | Do not reproduce the full dispatch pipeline |
| Durable audit records and privileged audit queries | `EventAuditSink` / `EventAuditStore` | Verify separation; do not test persistence or authorization here |
| Durable payload storage and replay | EventJournal / Outbox / durable-delivery owners | Do not treat history as a replay source |
| Aggregate counters and gauges | `EventMetrics` | Do not infer metrics from retained records |
| Cross-thread EventBus behavior | EventConcurrencyTests and focused lifecycle tests | Verify EventHistory's own concurrent Append/Query safety only |
| Performance characterization | EventHistory benchmark target | Keep timing thresholds and throughput claims out of unit tests |

### Explicit non-goals

EventHistoryTests.cpp must not:

- Require a running EventBus, worker pool, network endpoint, database, broker, or external service.
- Persist history records or claim that they survive process restart.
- Assert a globally ordered event timeline across multiple processes or distributed nodes.
- Treat the retained window as a complete delivery ledger.
- Test audit authentication, authorization, cursor retention, backup, restore, or deletion.
- Test EventJournal checksums, torn-tail recovery, or storage durability.
- Depend on private implementation details or include production `.cpp` files.
- Introduce a second history implementation solely for testing.
- Use benchmark timing as a correctness assertion.
- Use sleeps, polling loops without a deadline, or scheduler luck to establish correctness.

## 3. Public data model and semantic invariants

### 3.1 EventHistoryRecord

Each retained record is an independently owned value snapshot containing:

- `context`: the EventContext associated with the recorded outcome.
- `status`: the exact EventStatus represented by this history entry.
- `delivered`: the number of subscriber deliveries completed successfully for that outcome, according to the EventBus lifecycle point that produced the record.
- `reason`: bounded diagnostic text, not an event payload or arbitrary exception dump.
- `redacted`: an explicit indication that classification policy removed or transformed data before the record became queryable.

The test must verify preservation of all non-redacted fields, including the exact EventId, sequence, event type, status, delivered count, and permitted context metadata.

A record must have value semantics. After Append returns, modifying, clearing, moving from, or destroying the caller's original record must not mutate the stored snapshot. Likewise, modifying a record returned by Query must not mutate the history or any later query result.

The history must never retain serialized event payloads, payload excerpts, application object pointers, callbacks, credentials, access tokens, private keys, or externally owned references.

### 3.2 EventHistoryFilter

A filter is a conjunction of every predicate that is set. A record matches only when it satisfies all active predicates simultaneously.

The public filter dimensions are:

| Filter field | Matching rule | Unset behavior |
|---|---|---|
| `eventId` | Exact EventId equality | No identity restriction |
| `eventType` | Exact string equality | Any event type |
| `source` | Exact string equality | Any source |
| `tenantId` | Exact string equality | Any tenant |
| `workspaceId` | Exact string equality | Any workspace |
| `channel` | Exact string equality | Any channel |
| `traceIdHex` | Exact string equality | Any trace ID |
| `correlationId` | Exact numeric equality | No correlation restriction |
| `afterSequence` | Record sequence is strictly greater than the supplied value | No lower-bound restriction |
| `status` | Exact EventStatus equality | Any status |
| `limit` | Maximum number of matching records returned | Uses the documented default |

Zero-valued optional numeric identifiers mean “not constrained” only where the API explicitly defines that convention. Tests must distinguish an unset filter from a real identifier and must not assume that sequence numbers are globally unique or always non-zero.

All active predicates must be applied before the result limit is consumed. Non-matching recent records must not prevent older matching records in the retained window from being returned.

### 3.3 Query result

Query returns caller-owned EventHistoryRecord values in newest-first append order. The returned vector is independent of internal storage and remains valid after later appends, eviction, and destruction of the EventHistory instance.

For a stable retained window, identical filters must produce identical record values and ordering. The result must never contain duplicate copies of one retained slot unless the caller appended equivalent records as distinct entries.

## 4. Required behavioral test matrix

### 4.1 Construction and capacity

The suite must cover:

1. Default construction and the documented default capacity.
2. Explicit positive capacities, including capacity one and small non-power-of-two values.
3. Zero capacity as a valid disabled standalone history, if that remains part of the public constructor contract.
4. Empty initial state: Size is zero and Query returns an empty vector.
5. Capacity remains fixed for the lifetime of the instance.
6. Size never exceeds Capacity.
7. Capacity reporting is stable and does not depend on current occupancy.
8. Boundary configurations and any documented maximum-capacity rejection behavior.

A zero-capacity instance must not perform modulo-by-zero arithmetic, retain records, or return stale values. If a future API version changes zero capacity into an invalid configuration, that is an explicit public-contract change and the tests and documentation must be updated together.

The implementation contract must define a safe maximum capacity or a reliable allocation-failure behavior. Tests must not attempt huge allocations that could destabilize the test host; use deterministic validation paths or controlled allocation-failure facilities where available.

### 4.2 Append before capacity is reached

For an initially empty history with capacity N:

- Appending fewer than N records increases Size by exactly one per successful append.
- Every appended record is retained.
- Query returns all retained records newest-first.
- Record fields are preserved exactly unless classification policy requires redaction.
- Repeated event types, repeated sequence values, and records with different IDs remain distinct append entries.

Use synthetic records with deliberately distinguishable IDs, sequences, event types, sources, statuses, and delivered counts. Do not rely on incidental default-generated identifiers to distinguish fixtures.

### 4.3 Full-capacity eviction and wraparound

Once capacity is reached, each subsequent append must replace exactly the oldest retained entry.

The suite must exercise:

- First transition from partially full to full.
- First eviction.
- Multiple complete wraparounds.
- Capacity one, where every new append replaces the sole retained entry.
- Capacity two and a non-power-of-two capacity.
- Query ordering immediately before and after every eviction boundary.
- Size remaining equal to capacity during replacement.
- No stale, duplicate-slot, uninitialized, or prematurely evicted record appearing in Query.

The expected retained set must be derived from append order, not from private head/tail indices. Repeated wraparound must preserve the exact newest-first sequence.

Eviction is normal in-memory retention behavior. It is not an audit deletion, a durable purge, or proof that an event was never processed.

### 4.4 Query ordering and limit

The test must prove:

- Newest-first ordering across all retained records.
- A limit of one returns the newest matching record.
- A limit smaller than the number of matches returns only the newest matching entries.
- A limit equal to the number of matches returns every match.
- A limit larger than the number of matches returns only available matches.
- A zero limit returns an empty vector.
- The limit is applied after filtering, not before filtering.
- Query on an empty history returns empty for every filter.
- Query after eviction never returns an evicted record.

The public contract must impose a safe maximum result limit. A caller must not be able to force unbounded result allocation by supplying an extreme size. The implementation may clamp to a documented maximum or reject an invalid request through a documented API mechanism; tests must assert the chosen stable contract.

### 4.5 Independent filter verification

Each filter dimension must be tested independently with at least two candidate records that differ only in that dimension. This prevents one predicate from accidentally masking a broken predicate.

The suite must then test compound filters to prove logical AND behavior. At minimum, cover:

- EventId.
- Event type.
- Source.
- Tenant.
- Workspace.
- Channel.
- Trace ID.
- Correlation ID.
- Exclusive sequence lower bound.
- Event status.
- Multiple simultaneous string and numeric constraints.
- A filter for which no record matches.
- A filter whose newest candidate fails one predicate but an older candidate satisfies all predicates.

For `afterSequence = S`, sequence S itself must not match; only values strictly greater than S may match. A zero lower bound must follow the documented “no lower bound” convention.

An empty string filter must not accidentally match only records whose corresponding field is empty; it means that the dimension is unconstrained. Similarly, an unset optional status must not behave like a default enum value.

EventId filtering must compare the complete strong identifier, not a truncated or formatted representation.

### 4.6 Snapshot and ownership semantics

The suite must establish value isolation in both directions:

1. Append a record, then mutate every caller-owned field in the original object.
2. Query and verify the retained record still contains the pre-mutation values.
3. Mutate a returned Query element, including nested EventContext strings and reason.
4. Query again and verify the retained record remains unchanged.
5. Retain a Query result while appending enough records to evict its source entries.
6. Verify the previously returned vector remains valid and unchanged after eviction.
7. Destroy the EventHistory instance after obtaining a result and verify the result remains a valid independent value.

The test must not use references into the history or assume that a returned object aliases internal storage.

### 4.7 Diagnostic reason and metadata bounds

Free-form diagnostic text is an untrusted input and must be bounded before it becomes observable.

The test must cover:

- Empty reason.
- A reason exactly at the documented byte limit.
- A reason one byte beyond the limit.
- A substantially oversized reason.
- Repeated append of oversized reasons.
- Non-ASCII UTF-8 text near the boundary.
- Embedded NUL and control characters according to the sanitization contract.
- Stable behavior after truncation or sanitization.

The byte limit and truncation policy must be explicit. If UTF-8 is accepted, truncation must not produce invalid UTF-8. If the API accepts arbitrary bytes in std::string, the display/sanitization contract must say so and downstream formatting must remain safe.

EventContext metadata must respect its own declared field and aggregate limits. EventHistory must not silently turn an invalid context into an apparently valid one. The test must prove the documented policy for oversized or malformed metadata: reject before append, or retain only a clearly defined sanitized/redacted representation. The policy must be consistent with EventBus validation and must not weaken it.

### 4.8 Classification and privacy redaction

Redaction is a correctness and data-protection boundary. It must occur before a record is visible through Query and must be irreversible from the perspective of the returned history record.

The test suite must use unique sentinel values in every context field so that accidental disclosure can be detected exactly. Checking only `record.redacted == true` is insufficient.

The classification contract must define the treatment of every EventContext member, including:

- Event ID and causation ID.
- Creation and publication timestamps.
- Numeric and textual trace identifiers.
- Span and parent-span identifiers and trace flags.
- Correlation ID and sequence.
- Schema version and priority.
- Event type and source.
- Producer ID and idempotency key.
- Tenant, workspace, project, partition, and channel.
- Classification itself and all free-form diagnostic text.

The policy must be centralized and explicit. The test must not guess privacy behavior from field names. It must verify the approved field matrix for each classification tier and assert both required retention and required removal.

At minimum, the intended tier semantics are:

| Classification | Required privacy behavior |
|---|---|
| Public | Retain only fields explicitly approved as public, subject to all size and sanitization limits |
| Internal | Retain operational metadata approved for internal diagnostics; never retain payloads, credentials, or secrets |
| Confidential | Remove or irreversibly transform identifying, producer, trace, correlation, causation, idempotency, and sensitive free-form diagnostic data according to the approved field matrix |
| Restricted | Apply all Confidential protections and additionally remove or irreversibly transform tenant, workspace, project, partition, and channel scope where required by the approved matrix |

Additional requirements:

- Redaction must be monotonic: increasing classification must never reveal a field removed at a lower classification.
- Invalid classification enum values must fail closed; they must not bypass redaction.
- The `redacted` flag must accurately indicate whether any transformation occurred.
- Repeated append/query cycles must never restore original values.
- Filtering over redacted fields must use the post-redaction stored snapshot. A filter must not recover or match a value that policy removed.
- Redaction must not leak the original value through reason text, exception messages, formatting, logs, or test failure output.
- Tests must use synthetic sentinel data only, never production secrets or personal data.

### 4.9 Exact status and delivery-count preservation

EventHistory is an observational record. It must preserve the status and delivered count supplied for the represented lifecycle outcome.

The suite must include representative success, accepted/intermediate, no-subscriber, rejection, validation, queue, cancellation, listener-failure, storage, authorization, and transport outcomes where the public enum supports them.

For every case:

- The stored status must equal the appended status.
- The stored delivered count must equal the appended count.
- A failed status must not be normalized into Delivered.
- A successful status must not be inferred from a non-zero delivered count.
- A zero delivered count must remain zero.
- A large delivered count must not be narrowed or corrupted.
- The reason must remain bounded and classification-safe.

EventHistory does not decide whether a status is terminal or whether an event was successfully published. It records the outcome supplied by its owner.

### 4.10 Append and Query thread safety

EventHistory is expected to be callable from EventBus worker threads while diagnostic clients query it. The test must exercise the public concurrency contract without reading private synchronization state.

The concurrency scenarios must cover:

- Multiple producers appending distinct records to one history instance.
- One or more concurrent readers issuing queries during append activity.
- Concurrent Size and Query calls while the retained window is changing.
- Capacity-one and small-capacity histories under contention.
- Mixed filters and limits while records are being appended.
- Repeated construction/destruction across independent test instances, with no shared mutable fixture state.

Assertions must focus on invariants that remain valid under any legal interleaving:

- No query returns more than Capacity records.
- No query returns partially initialized strings or inconsistent record fields.
- Every returned record is internally self-consistent.
- The history never exposes a record that was never appended.
- The history does not crash, deadlock, corrupt memory, or violate the documented ownership rules.
- Size never exceeds Capacity.
- After all producer threads join, Size and the final retained window match the deterministic expected append set when the test controls append order, or satisfy the exact bounded invariants when order is intentionally concurrent.

Do not assert a particular inter-thread append order unless the test establishes that order through explicit synchronization. Do not use sleeps as a synchronization mechanism. Use barriers, latches, promises, condition variables, or atomic coordination with finite deadlines.

The test must not claim lock-free behavior. A mutex-based implementation is acceptable when it satisfies the public safety and latency contract.

### 4.11 Exception and allocation-failure behavior

The contract must define how allocation failure is surfaced. Append and Query must not silently fabricate records, return partially initialized values, or corrupt the ring state.

Where deterministic fault injection or a controlled allocator is available, verify:

- Failure while preparing a record leaves all previously retained records valid.
- Failure while replacing an oldest slot does not expose a half-written entry.
- Query allocation failure does not mutate retained history.
- A subsequent valid append/query remains usable after a recoverable failure.
- The EventBus integration boundary treats history-recording failure as diagnostic loss, not as a change to the event's publication/delivery result.

Do not impose a `noexcept` promise unless every reachable operation, including allocation and synchronization, can genuinely uphold it. If the API has no deterministic fault-injection seam, document the limitation rather than adding production-only hooks solely to satisfy a test.

## 5. EventBus integration expectations

The EventBus core owns the EventHistory instance and its configured capacity. EventHistoryTests.cpp must remain independent of EventBus construction and verify only the container's public contract.

Integration-level requirements that the EventBus owner must satisfy are:

1. Capture an EventContext snapshot at a documented processing lifecycle point.
2. Define whether the history stores one consolidated outcome per event or multiple lifecycle entries for admission and terminal completion.
3. Preserve exact status and delivered count for that chosen lifecycle point.
4. Keep history recording observational: diagnostic recording failure must not change event admission, publication, delivery, retry, or shutdown outcomes.
5. Apply classification policy before any history query can observe the record.
6. Expose copied snapshots through a stable public diagnostic boundary.
7. Send durable audit information through EventAuditSink independently.

The exact integration lifecycle matrix belongs to EventBus core documentation and integration tests. This unit test must not become the owner of that matrix.

## 6. Resource and complexity contract

The intended data structure is a fixed-capacity circular store.

| Operation | Expected complexity |
|---|---|
| Construction | O(N) storage initialization, where N is configured capacity |
| Append without eviction | O(1) amortized, excluding bounded sanitization/copy work |
| Append with oldest-record replacement | O(1), excluding bounded sanitization/copy work |
| Size | O(1) |
| Capacity | O(1) |
| Query | O(N) bounded scan initially |
| Query result storage | O(K), where K is the bounded number of returned matches |

The test suite must not assert wall-clock performance. It must assert the structural resource bounds and correctness invariants.

Every retained field must have a defined maximum size or a documented reason why it is bounded by an upstream validated contract. Capacity must be bounded by a documented safe maximum, and query result count must be bounded. The product must document a conservative memory budget based on capacity and maximum record size; record-count capacity alone is not a complete byte-budget guarantee.

Secondary indexes are not required for correctness. They may be introduced only after representative workload measurements justify their memory and maintenance cost. Any index must remain consistent through overwrite, redaction, and concurrent query.

## 7. Test fixture and implementation quality

The test executable should use small, deterministic helper functions:

- A record factory that accepts explicit identity, sequence, type, status, and classification.
- A unique-sentinel helper that makes every field distinguishable.
- A query assertion helper that reports the failed filter dimension.
- A retained-window assertion helper that derives expected newest-first records from append history.
- A concurrency fixture with explicit start/finish coordination and finite timeouts.

Fixture rules:

- No random input unless a fixed seed and reproducible failure report are used.
- No dependency on wall-clock ordering.
- No hidden global mutable state.
- No test that depends on execution order of another test block.
- No unbounded loops or unbounded thread joins.
- No sensitive values in diagnostics.
- Every worker thread must be joined on every exit path through RAII or an equivalent scope guard.
- Assertions must remain enabled in the test build.
- The test must return a non-zero exit code on any failed contract.

Prefer the repository's established lightweight test style unless a shared test framework is introduced consistently. Test helpers must not leak into the production API.

## 8. CMake, CTest, and sanitizer contract

The owning `tests/CMakeLists.txt` must register one independently buildable executable named `EventHistoryTests` when `GPLATFORM_EVENTS_BUILD_TESTS` is enabled.

The target must:

- Compile `EventHistoryTests.cpp` as C++20.
- Link only through the public `GPlatform::Events` target.
- Use the repository's warning policy for the active compiler.
- Keep assertions enabled (including `-UNDEBUG` or the corresponding supported compiler option).
- Receive the selected EventBus sanitizer configuration through the shared sanitizer helper.
- Be registered with the stable CTest name `GPlatform.Events.EventHistoryTests`.
- Be discoverable and runnable independently of unrelated EventBus tests.
- Not be registered when its executable is not built.
- Not introduce private production source dependencies or test-only link dependencies into the production target.

Recommended focused verification commands from a configured build directory:

```sh
cmake --build <build-dir> --target EventHistoryTests
ctest --test-dir <build-dir> -R '^GPlatform\.Events\.EventHistoryTests$' --output-on-failure
```

Use the repository's actual configure preset/options for the selected platform. These commands describe the focused target and test selection; they are not evidence that a build or test has been run.

Where supported, run the same focused target under AddressSanitizer and UndefinedBehaviorSanitizer. Run concurrency scenarios under ThreadSanitizer when the compiler/runtime supports it. Sanitizer availability and results must be reported separately; a normal passing test is not a substitute for race detection.

## 9. Determinism, diagnostics, and failure reporting

A failure must identify the violated contract without exposing sensitive data.

Diagnostics should distinguish at least:

- Incorrect initial capacity or size.
- Incorrect append retention.
- Wrong eviction boundary or wraparound order.
- Wrong newest-first ordering.
- Limit applied before filtering.
- One specific filter dimension failing.
- Incorrect exclusive sequence comparison.
- Caller/query snapshot aliasing.
- Reason truncation or sanitization failure.
- Classification redaction failure by field and tier.
- Status or delivered-count corruption.
- Capacity invariant violation under concurrency.
- Invalid or partially initialized query result.
- Deadlock or timeout in a concurrency scenario.
- State corruption after a recoverable allocation failure.

Print only synthetic IDs and safe field labels. Never print raw confidential or restricted context values as part of a failure message.

Tests must be deterministic across supported platforms. Platform-specific concurrency or sanitizer exclusions must be explicit and justified, not silently treated as passes.

## 10. Coverage ownership and avoidance of duplication

Keep responsibilities separated:

- **EventHistoryTests.cpp:** ring retention, overwrite, query, filters, value snapshots, redaction, bounds, and EventHistory's own synchronization.
- **EventAuditStoreTests.cpp:** durable audit encoding, authorization, query paging, retention, backup/recovery, and audit persistence.
- **EventConcurrencyTests.cpp:** concurrent EventBus publication, delivery completion, subscription changes, queue pressure, and shutdown races.
- **EventCoreTests.cpp:** public EventBus construction, schema, publish/subscribe, result, and lifecycle baseline.
- **EventMetricsTests.cpp:** counters, gauges, snapshots, and aggregate metric semantics.
- **EventJournalTests.cpp:** journal framing, checksums, file locking, corruption, and crash-tail recovery.
- **EventHistoryBenchmarks.cpp:** throughput, query latency, contention, and workload characterization.

A focused regression may be referenced by more than one test owner only when it protects a distinct public boundary. Do not duplicate entire matrices merely to increase test count.

## 11. Change management

When EventHistory's public contract changes:

1. Update the public header and the EventHistory subsystem design document together.
2. Update this specification when observable behavior, privacy policy, limits, ordering, or API semantics change.
3. Add or revise a focused assertion for every changed guarantee.
4. Keep the test inventory in `tests/README.md` aligned with the CMake target and CTest identity.
5. Keep EventBus integration documentation aligned with the lifecycle point that produces history records.
6. Preserve the separation between ephemeral diagnostic history and durable audit storage.
7. Review callers and downstream consumers before changing public record/filter fields.
8. Do not remove a test merely because it is flaky; identify and fix nondeterminism or revise an ambiguous contract first.

Changes to classification behavior require a privacy review and explicit tests for every affected field. Changes to capacity, truncation, or query limits require boundary and compatibility tests.

## 12. Definition of done

EventHistoryTests.cpp is complete when it provides a deterministic, independently runnable, public-contract regression boundary proving:

- Fixed-capacity retention and exact oldest-record eviction.
- Correct newest-first ordering through repeated wraparound.
- Correct conjunction semantics for every filter.
- Correct exclusive sequence filtering and post-filter limiting.
- Independent value snapshots on append and query.
- Bounded and safe diagnostic metadata.
- Complete, monotonic, irreversible classification redaction.
- Exact status and delivered-count preservation.
- Safe concurrent Append/Query behavior.
- No corruption after supported failure paths.
- Clean ownership boundaries with EventAuditStore, EventJournal, EventBus core, and EventMetrics.
- Stable CMake/CTest registration and sanitizer compatibility.

Completion of this specification does not prove that the implementation or test executable already satisfies these requirements. Only actual implementation, integration, and recorded verification evidence can establish that.

## 13. Related source and documentation

- `include/GPlatform/Events/EventHistory.hpp` — EventHistoryRecord, EventHistoryFilter, and bounded in-memory store.
- `include/GPlatform/Events/EventContext.hpp` — event identity, timestamps, scope, trace metadata, and classification.
- `include/GPlatform/Events/EventId.hpp` — strong event identity.
- `include/GPlatform/Events/EventResult.hpp` — EventStatus vocabulary and result semantics.
- `include/GPlatform/Events/EventBusConfig.hpp` — EventBus history capacity configuration.
- `include/GPlatform/Events/EventAuditStore.hpp` — separate durable audit owner.
- `src/EventAuditStore.cpp` — durable audit redaction, persistence, and query boundary.
- `docs/EventHistory/README.md` — EventHistory product and architecture contract.
- `tests/CMakeLists.txt` — test target and CTest registration.
- `tests/README.md` — EventBus test inventory and ownership map.
- `benchmarks/EventHistoryBenchmarks.cpp` — non-gating performance measurement.
- `README.md` — EventBus subsystem architecture and operational guidance.
