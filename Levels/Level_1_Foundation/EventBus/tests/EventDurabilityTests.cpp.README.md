# EventDurabilityTests.cpp — Durable Event Lifecycle Test Contract

## 1. Purpose, authority, and status

This document defines the normative target-state specification for
`tests/EventDurabilityTests.cpp`. It states what the test must prove about
durable event publication, persistent outbox recovery, schema-aware replay,
acknowledgement, asynchronous durable delivery, and the boundaries between
those operations.

This is a specification of the required test contract, not a description of
the current test source, not a list of current deficiencies, and not evidence
that every behavior below has already been implemented or executed
successfully. The test must protect the intended public contract rather than
turning an implementation shortcut into an accepted product guarantee.

The executable is an end-to-end component test for the local durable event
lifecycle inside Level 1 EventBus. It deliberately composes the public
EventBus, EventOutbox, EventSerializer, EventSchemaRegistry,
EventDeliveryExecutor, EventFailureHandler, and EventJournal contracts. It
must not duplicate their private implementations or replace their dedicated
unit tests.

The central question is:

> Once EventBus reports that an event is durably stored, can the event and
> its identity survive process/object lifetime boundaries, be interpreted
> under an explicit schema contract, be delivered when a compatible consumer
> becomes available, and be removed from the pending set only after the
> required acknowledgement has been durably recorded?

The test must answer this through observable state, persisted data, explicit
results, and deterministic failure scenarios.

## 2. Ownership and architectural placement

- **Product:** GPlatform.
- **Level:** Level 1 — Foundation.
- **Owning system:** EventBus.
- **Canonical test source:**
  `Levels/Level_1_Foundation/EventBus/tests/EventDurabilityTests.cpp`.
- **This specification:**
  `Levels/Level_1_Foundation/EventBus/tests/EventDurabilityTests.cpp.README.md`.
- **Public umbrella include:** `<GPlatform/Events/Events.hpp>`.
- **Primary public APIs:** `EventBus::PublishDurable`,
  `EventBus::PublishDurableAsync`, `EventBus::ReplayDurable`,
  `EventOutbox`, `EventSerializer<T>`, and `EventSchemaRegistry`.
- **Persistence substrate:** `EventJournal`.
- **Async execution boundary:** `EventDeliveryExecutor` and
  `EventRetryPolicy`.
- **Failure boundary:** `EventFailureHandler`, with an in-memory or
  persistent dead-letter destination selected by the test scenario.
- **Build target:** `EventDurabilityTests`.
- **CTest identity:** `GPlatform.Events.EventDurabilityTests`.
- **Production link dependency:** `GPlatform::Events`.
- **Language baseline:** C++20.

The test belongs to EventBus because durable publication, outbox lifecycle,
schema-aware replay, and the transition from persisted work to EventBus
delivery are foundational event-system behavior. Higher levels may produce
and consume durable events, but they must not own or reimplement these
mechanics.

### 2.1 Ownership map

| Concern | Canonical owner | What this test verifies |
|---|---|---|
| Event identity and context | `EventId`, `EventContext` | Identity and required metadata remain stable across persistence and replay. |
| Payload encoding | `EventSerializer<T>` | Deterministic, bounded, validated bytes can be decoded without partial state. |
| Schema identity and evolution | `EventSchemaRegistry`, `EventSchemaDescriptor` | Exact event type/version matching and declared compatibility govern replay. |
| Durable admission | `EventBus::PublishDurable` | The outbox append is the local durable acceptance boundary. |
| Persistent pending state | `EventOutbox` | Pending records and their metadata survive reopening. |
| Physical storage | `EventJournal` | Journal commit, recovery, and acknowledgement records are the persistence substrate. |
| Synchronous consumer dispatch | EventBus dispatch core | A successful dispatch is followed by a durable acknowledgement. |
| Asynchronous retries | `EventDeliveryExecutor`, `EventRetryPolicy` | Bounded attempts and terminal outcomes are observed without confusing scheduling with delivery. |
| Durable replay | `EventBus::ReplayDurable` | Compatible records are decoded, dispatched, counted, and acknowledged correctly. |
| Failure persistence | `EventFailureHandler` and its configured store | Terminal failure is kept distinct from successful delivery and pending outbox state. |
| Test registration | `tests/CMakeLists.txt` | The executable is built and registered under its stable CTest name. |

The test must consume public EventBus interfaces and the exported
`GPlatform::Events` target. It must not include private implementation
headers solely to inspect internal state, compile production source files
again, patch production behavior for a test, or create a parallel persistence
implementation.

## 3. Product reliability model

Durability is a sequence of distinct state transitions. The test must never
collapse them into one generic notion of "success".

```text
Producer
  |
  | validate context, schema, policy, authorization and payload
  v
Serializer
  |
  | produce bounded versioned payload bytes
  v
EventOutbox::Append
  |
  | committed durable OutboxPut record
  v
PENDING / STORED
  |
  +---- synchronous dispatch ------------------------------+
  |                                                         |
  +---- asynchronous executor / retry ---------------------+
  |                                                         |
  +---- later ReplayDurable after restart ------------------+
                                                            |
                                                            v
                                                 Compatible consumer
                                                            |
                                                            | successful processing
                                                            v
                                                EventOutbox::Acknowledge
                                                            |
                                                            | committed OutboxAck
                                                            v
                                               NOT PENDING / ACKNOWLEDGED
```

The following states are separate and must be asserted separately:

1. **Rejected before persistence:** validation, authorization, serialization,
   schema, middleware, or storage admission did not commit the event.
2. **Stored:** the Outbox accepted the event durably. The event is pending;
   delivery is not implied.
3. **Delivery attempted:** a consumer callback or delivery operation actually
   ran. A scheduled task or replay scan alone is not an attempt.
4. **Delivered:** the EventBus delivery result satisfies the public accepted
   delivery contract for the operation.
5. **Acknowledged:** the Outbox acknowledgement transition was committed.
6. **Still pending:** no authoritative acknowledgement has been committed,
   even if a consumer side effect may already have happened.
7. **Expired or explicitly deleted:** the event left the pending set through
   a separately defined retention or authorized deletion transition, not
   through successful consumer delivery.

A successful append is evidence of local durable storage only. It is not
evidence that a consumer received, processed, or committed a business side
effect. A successful executor submission is evidence of scheduler admission
only. A successful transport send is not evidence of remote processing.
These distinctions are mandatory test assertions and mandatory terminology
in diagnostics.

## 4. Required invariants

A conforming durability test suite must establish all of the following.

### 4.1 Stable identity

- Every durable event has a valid, nonzero `EventId`.
- The identity written to the Outbox is the identity observed after reopening.
- The identity passed to dispatch and acknowledgement remains the same.
- A retry or replay must not manufacture a new identity for the same logical
  event.
- A duplicate append of the same identity and identical immutable event
  envelope is idempotent according to the Outbox contract.
- Reuse of a retained identity for conflicting event data is rejected.
- Identity retention and deduplication scope are stated accurately as
  Outbox-journal-local unless a wider scope is explicitly provided by another
  contract.

The test must distinguish the EventId from correlation IDs, causation IDs,
sequence numbers, idempotency keys, trace IDs, span IDs, and scheduler task
IDs. Those fields serve different purposes and are not interchangeable.

### 4.2 Payload fidelity

For each valid event, the bytes persisted by the Outbox must be exactly the
bytes produced by the serializer for the selected schema/format version.
After reopening and replay, decoding must reconstruct the logical event
without changing its meaning.

The test must verify representative values that expose byte-order,
signedness, width, and boundary mistakes. A single small positive integer is
not sufficient to validate a production serializer. Test values should
include zero, negative values where the event model permits them, minimum and
maximum supported values, and representative multi-field payloads.

The serializer contract must remain explicit:

- Encoding is deterministic for the same value and declared format version.
- Encoding failure does not produce a committed Outbox record.
- Decoding rejects malformed, truncated, oversized, incompatible, or
  trailing data unless the format explicitly defines a bounded extension
  region.
- Decode failure leaves the destination object unchanged.
- Exceptions at the codec boundary are contained and represented as a
  validation/decode failure.
- Diagnostics are bounded and must not expose payload secrets.
- The payload format version, event schema version, envelope version, and
  library/API version are separate version domains.

The test may use a small local test serializer, but it must be a faithful
contract fixture: fixed-width values, explicit byte order, exact input
consumption, bounded input, and strong failure semantics. It must not copy
the production serializer implementation or rely on native object memory.

### 4.3 Context fidelity

The persisted envelope must retain all supported durable context needed for
correct replay and audit, including:

- EventId.
- Stable event type.
- Source and producer identity.
- Tenant, workspace, and project scope where supplied.
- Channel and partition key.
- Idempotency key.
- Schema version.
- Correlation and causation identity.
- Event sequence.
- Creation and publication timestamps.
- Trace ID, span ID, parent span ID, and trace flags.
- Priority and data classification.
- Expiry/retention metadata derived from the registered schema.
- Exact serialized payload bytes.

The test must populate representative non-default values and compare the
recovered envelope field by field. It must not assert only the payload and
event count while ignoring metadata that controls authorization, routing,
tracing, retention, and compatibility.

Context restoration must preserve the original event timestamps and
identities. Replay may establish a new local dispatch observation, but it
must not replace the original creation/publication facts with a new event
identity or silently rewrite historical metadata.

### 4.4 Schema-gated durability

The schema registry is the authority for event type, owner, version,
compatibility, classification, payload budget, context budget, consumer
policy, and retention policy.

The test must prove that:

- A registered descriptor is associated with the exact event type and
  requested schema version.
- A durable event whose declared event type conflicts with its registered
  schema is rejected before persistence.
- A schema-required configuration rejects unregistered durable events.
- Confidential or Restricted data follows the access-controller and schema
  requirements of the public EventBus contract.
- Schema validation is performed when enabled by configuration.
- The serialized payload and metadata remain within their declared schema
  budgets.
- Replay matches the stored event type and schema version to the registered
  consumer schema.
- Replay compatibility is directional and is evaluated using the registry's
  declared compatibility relation.
- An unknown, incompatible, or unavailable historical schema is not decoded
  as if it were the current schema.
- A record that cannot be interpreted remains pending and is reported as
  unmatched or failed according to the replay report contract.

A successful byte decode alone does not prove schema compatibility. A
serializer must not silently reinterpret old bytes under a new schema.

### 4.5 Durable-before-delivery ordering

The Outbox append is the durability boundary. The test must establish that
dispatch cannot be treated as durably accepted before the append has
committed.

For synchronous publication:

1. Validate event context and schema policy.
2. Authenticate and authorize the producer where configured.
3. Validate the payload where configured.
4. Encode the event.
5. Enforce payload and context budgets.
6. Execute the before-storage middleware phase.
7. Commit the Outbox append.
8. Execute the after-storage middleware phase.
9. Attempt local dispatch.
10. Acknowledge only after the delivery contract reports success.

If the before-storage phase rejects, no Outbox record may be created. If
serialization, validation, authorization, or append fails, the result must
not claim durable storage. If after-storage middleware rejects further
processing, the event remains stored and pending. If there is no compatible
subscriber, the event remains stored and pending. A successful dispatch
followed by an unsuccessful acknowledgement must not be represented as a
fully completed durable lifecycle.

The test must assert observable state after each relevant transition rather
than infer ordering from a final status alone.

## 5. Synchronous durable publication scenarios

### 5.1 Immediate delivery and acknowledgement

A compatible subscriber is registered before publication. The test publishes
a valid event through `PublishDurable` and proves:

- The returned result is the documented successful delivery result.
- The subscriber receives the exact logical payload once.
- The subscriber observes the original event context where exposed by the
  callback contract.
- The Outbox contains no pending copy after a committed acknowledgement.
- Reopening the Outbox does not resurrect the acknowledged event.
- Repeating an acknowledgement is idempotent according to the Outbox API.
- The event identity remains retained for the configured deduplication
  retention period.

The test must not use only an in-memory counter as evidence of durability.
It must reopen the same journal after the operation and verify persisted
state.

### 5.2 No subscriber at publication time

A valid event is published while no compatible consumer is available.

Required observations:

- The publication result identifies durable storage, not delivery.
- The Outbox contains exactly one pending record.
- The persisted payload and envelope match the submitted event.
- No delivery callback is counted.
- The record survives destruction of the Outbox object and reopening it.
- A later compatible subscriber can receive the event through
  `ReplayDurable`.
- The successful replay is followed by durable acknowledgement.
- Reopening again confirms that the record is no longer pending.

No-subscriber is not data loss and must not be silently converted to
acknowledgement. It is a legitimate stored-and-waiting state.

### 5.3 Middleware and authorization boundaries

The test matrix must include representative rejection at each boundary that
changes durable state:

| Boundary | Required durable result |
|---|---|
| Invalid event context | No new pending record |
| Missing/invalid required schema | No new pending record |
| Schema type/version mismatch | No new pending record |
| Schema payload/context limit exceeded | No new pending record |
| Serializer returns failure | No new pending record |
| Serializer throws | No new pending record; exception contained |
| Producer authentication/authorization denied | No new pending record |
| Before-storage middleware rejects | No new pending record |
| Outbox append fails | No durable acceptance claim |
| After-storage middleware rejects | Stored record remains pending |
| No compatible subscriber | Stored record remains pending |
| Delivery succeeds and acknowledgement commits | Record leaves pending set |
| Delivery succeeds but acknowledgement fails/uncertain | No false completed-durability claim; reconcile through recovery |

Tests must assert both the returned result and the persisted Outbox state.
The failure of one phase must not be masked by a later phase.

## 6. Outbox persistence and restart recovery

### 6.1 Object-lifetime boundary

At least one scenario must create an event, append it, destroy every object
that owns the Outbox journal, and construct a new Outbox instance using the
same path. The new instance must recover the exact pending event.

This is the minimum persistence boundary. A test that reads the same
in-memory `EventOutbox` object immediately after append does not prove
restart recovery.

### 6.2 Process-lifetime boundary

Where the supported test platform and process-test infrastructure permit it,
the suite should use a child process to create and exit after storing an
event, then a fresh process to recover and verify it. The child must release
the process lock through normal process termination. The parent must verify
the persisted result through public APIs.

The process test must not rely on inherited lock descriptors or on sharing
the same C++ object across a process boundary. It must use unique temporary
paths and bounded process timeouts.

If a true process test is maintained in a separate integration target, this
executable must identify that ownership and must not claim process-crash
coverage based only on object reconstruction.

### 6.3 Process ownership lock

The journal's exclusive process lock must be respected. A second live owner
for the same journal path must fail in a documented and observable way.
After the first owner releases the lock, a new owner must be able to open and
recover the journal.

The test must not use two simultaneously live EventOutbox instances for one
path as if concurrent writers were supported. Separate tests must verify
single-owner rejection and successful reacquisition.

### 6.4 Journal integrity and recovery

The durable lifecycle test may verify the high-level behavior of journal
recovery, while detailed framing and corruption coverage belongs to
`EventJournalTests`. The shared contract includes:

- Complete valid records replay in sequence.
- Incomplete final tails follow the documented conservative recovery policy.
- A complete record with invalid checksum, sequence, format, or declared
  length fails closed.
- A corruption condition is not silently interpreted as an empty Outbox.
- An uncertain append is not treated as committed.
- A recovered Outbox exposes a trustworthy recovery/health result through
  the owning persistence diagnostics contract.
- Recovery must not acknowledge, dispatch, or mutate business events as an
  implicit side effect.

The test must distinguish a valid empty journal from a failed or corrupted
journal. Empty pending state is not proof that recovery succeeded.

## 7. ReplayDurable contract

`ReplayDurable<T>` is a controlled re-entry path from durable bytes into
typed EventBus delivery. It is not a blind journal dump and must not bypass
schema policy, serializer validation, authorization, routing, consumer
matching, or acknowledgement semantics.

### 7.1 Candidate selection

For each pending Outbox record, replay must:

1. Increment the examined count exactly once.
2. Resolve the current registered schema for the requested event type.
3. Compare the stored type to the schema's stable name.
4. Evaluate the stored producer schema version against the current consumer
   version using the registry's compatibility contract.
5. Leave an unmatched or incompatible record pending.
6. Decode only after the type and compatibility checks pass.

The report counters must have clear, documented meanings. In particular,
examined, matched, delivered, failed, and remaining must not overlap in a way
that causes one record to be counted twice within the same category unless
the report explicitly documents that relationship. The test must verify the
counter invariants for each scenario and for the aggregate report.

### 7.2 Decode behavior

- Decode receives the exact persisted payload bytes.
- Decode is called only for a candidate with a compatible schema.
- A decode failure increments the appropriate failure count and leaves the
  record pending.
- A thrown decoder exception is contained and treated as decode failure.
- The event value is not dispatched if decoding fails.
- The serializer must not leave a partially decoded value available to a
  subscriber.
- A later replay may retry the same pending record after the codec or schema
  environment has been corrected, without changing the event identity.

### 7.3 Reconstructed context

Replay must reconstruct the event context from the stored envelope, including
the original identity, sequence, schema version, event type, source, producer,
tenant/workspace/project scope, channel, partition key, idempotency key,
trace/span metadata, correlation/causation IDs, timestamps, priority, and
classification.

The test must compare the reconstructed values observed by the consumer
against the original persisted values. It must not accept a replay that
preserves only the payload while discarding routing, authorization, tracing,
or scope metadata.

### 7.4 Delivery and acknowledgement

- A compatible subscriber receives the decoded event.
- A delivered result is counted as delivered only after the Outbox
  acknowledgement has committed.
- A failed acknowledgement leaves the record pending and is counted as a
  failed/remaining operation according to the report contract.
- No-subscriber, schema-incompatible, unauthorized, rejected, or failed
  delivery must not acknowledge the event.
- One successful replay must not deliver the same record twice within the
  same replay pass unless the contract explicitly permits a bounded retry
  operation.
- Replaying an already acknowledged record must not redispatch it.
- A record left pending after failure can be retried by a later replay.

The test must not treat `report.delivered` as proof of acknowledgement unless
the report contract defines it that way and the persisted state confirms it.

### 7.5 Expiration

Replay must apply the Outbox retention/expiry policy through the Outbox API.
An expired event must not be dispatched. Its transition out of the pending
set must be durable and consistent with retained identity/tombstone policy.
The test must use explicit timestamps or an injectable clock where available;
it must not depend on a narrow wall-clock race.

## 8. Asynchronous durable publication

`PublishDurableAsync` combines durable append with scheduler-backed
delivery. It must preserve the same durable-before-delivery ordering as
synchronous publication, while exposing scheduler admission and final
delivery as separate outcomes.

### 8.1 Admission contract

For a valid request:

- The event is validated, encoded, and durably appended before a delivery
  task is considered accepted.
- The returned durable receipt identifies the event and indicates whether
  persistence succeeded.
- A nonzero executor task ID indicates scheduler admission only.
- The initial Outbox record remains pending until successful delivery and
  committed acknowledgement.
- The event ID and serialized bytes remain stable across retries.
- The completion callback is not invoked before a terminal delivery outcome.

For a rejected request:

- Invalid context, policy, schema, authorization, serialization, middleware,
  or append must not produce a successful persisted receipt.
- No delivery callback may run for an event that was not durably admitted.
- An empty/invalid executor receipt must not be represented as a successful
  scheduled delivery.
- The API's durable receipt and executor receipt must be interpreted
  separately.

### 8.2 Retry semantics

The retry policy is the sole authority for maximum attempts and delay
calculation. The test must prove:

- `maxAttempts` counts total callback invocations, including the initial
  attempt.
- A transient failure is retried only while attempts remain.
- A successful accepted result stops retries immediately.
- No callback is invoked beyond the configured maximum.
- The same EventId and event payload are used for every attempt.
- The completion callback is invoked at most once.
- The completion attempt count equals the number of actual invocations.
- A task that is merely scheduled is not counted as an executed attempt.
- Retry delays are bounded by the configured policy.
- Retry exhaustion enters the terminal failure path exactly once.
- Scheduler shutdown or retry admission failure is handled as a terminal
  operational outcome, not as silent loss or an unbounded retry loop.

Use synchronization primitives such as promises, futures, condition variables,
or latches to observe completion. Polling loops with arbitrary sleeps should
not be the primary correctness mechanism. Every wait must have a finite
timeout and a failure message that identifies the stuck phase.

### 8.3 Acknowledgement after successful dispatch

A successful consumer dispatch and a successful Outbox acknowledgement are
two separate operations. The test must cover the boundary between them.

If dispatch succeeds but acknowledgement fails, the event remains pending
until the acknowledgement can be committed. The implementation must avoid
re-running an already successful in-process delivery merely to retry the
storage acknowledgement where it can safely retain that fact. After a
process crash, the system may not know whether the external side effect
occurred; at-least-once redelivery is therefore possible and the consumer
must be idempotent.

The test must not claim exactly-once side effects. It must verify the
documented at-least-once and acknowledgement behavior.

### 8.4 Terminal failure and dead-letter boundary

When the configured total attempt count is exhausted:

- The delivery operation reaches one terminal failure.
- The failure handler is invoked once for that logical operation.
- The original EventId and event type are preserved.
- The actual attempt count and terminal reason are preserved.
- The completion callback receives the terminal result once, if configured.
- A dead-letter write is not reported as event delivery success.
- The Outbox record is not acknowledged merely because it was dead-lettered,
  unless a separately specified terminal-transfer protocol atomically
  records that transition.
- A failure to persist the dead letter remains observable as a secondary
  storage/diagnostic failure.
- Executor shutdown completes without use-after-free of callback captures or
  loss of task ownership.

The test must distinguish an in-memory dead-letter queue from a persistent
dead-letter store. Only reopening a persistent store proves its persistence.

## 9. Crash windows and delivery guarantees

The test documentation must explicitly state the guarantees and limits of
the composed system.

| Failure window | Required interpretation |
|---|---|
| Before Outbox append commits | Event is not durably accepted. |
| After append commits, before dispatch | Event remains pending and is recoverable. |
| During consumer callback, before side effect is known | Outcome may be uncertain; do not acknowledge without the delivery contract's success result. |
| After external side effect, before local acknowledgement | Redelivery may occur after restart; consumer idempotency is required. |
| During acknowledgement append with known non-commit | Event remains pending and may be retried. |
| During acknowledgement append with uncertain durability | Reopen/recovery decides persisted state; do not guess from the call's failure alone. |
| After acknowledgement commits | Event is no longer pending; retained identity prevents immediate duplicate admission. |
| During retention compaction | Existing committed state remains recoverable according to EventJournal atomic-rewrite guarantees. |
| During executor shutdown with work in flight | Completion/terminal ownership follows the executor shutdown contract; no callback may outlive its dependencies. |

The correct system-level claim is **durable at-least-once delivery**, provided
that the event is durably appended, a retry/replay path remains available,
acknowledgements are authoritative, and consumers handle duplicate delivery
idempotently.

The test must never claim unconditional exactly-once processing. Local
persistence cannot atomically commit arbitrary remote or application
side-effects. Exactly-once effects require an additional transaction or
deduplication boundary owned by the consumer/application.

## 10. Failure injection and negative coverage

The test suite must deliberately exercise failures at meaningful boundaries.
Each injected failure must have an explicit expected result and persisted
state.

| Failure class | Required assertion |
|---|---|
| Invalid EventId or empty event type | Rejected; no append and no dispatch. |
| Invalid EventContext | Rejected; no append. |
| Missing or incompatible schema | Rejected for publication, or left pending/unmatched during replay as specified. |
| Serializer returns false | No append; bounded diagnostic. |
| Serializer throws | Exception contained; no append. |
| Decoder returns false | No dispatch; pending record retained. |
| Decoder throws | Exception contained; pending record retained. |
| Payload exceeds schema or storage bound | Rejected before durable admission. |
| Access controller denies producer | No append; unauthorized result. |
| Before-storage middleware denies | No append. |
| Outbox append fails | No durable receipt and no delivery. |
| After-storage middleware denies | Stored record remains pending. |
| No compatible subscriber | Stored record remains pending. |
| Consumer throws or returns failure | No acknowledgement; retry or failure policy applies. |
| Retry policy invalid | No task admission. |
| Retry scheduler rejects a retry | One terminal failure path; no silent loss. |
| Acknowledgement append fails | Pending state remains until recovery confirms otherwise. |
| Journal is corrupt | Fail closed; never interpret as a successful empty Outbox. |
| Duplicate EventId with conflicting bytes | Reject; original event remains unchanged. |
| Expired record | No dispatch; durable expiry/retention transition. |
| Persistent dead-letter write fails | Secondary failure visible; no false delivery success. |

Fault injection must use the public fault-injection hooks where available,
or a narrow test-owned adapter at the correct public boundary. It must not
modify production files at runtime or rely on undefined filesystem behavior.

## 11. Concurrency and lifecycle

Durable state is shared mutable state. The test suite must cover the
concurrency properties that are part of the public contract without turning
this executable into a broad stress benchmark.

Required focused scenarios include:

- Two independent publishers using distinct EventIds and one Outbox owner:
  both committed events are recoverable with no lost or cross-associated
  payloads.
- Concurrent duplicate admission for one EventId: at most one logical record
  is created; the result is consistent with the Outbox idempotency contract.
- Concurrent replay attempts against one Outbox: the supported ownership and
  serialization rules prevent double acknowledgement or unsafe mutation.
- Shutdown while asynchronous delivery is pending: the executor and EventBus
  follow their documented drain/cancel behavior and do not access destroyed
  Outbox, serializer, failure handler, or callback captures.
- A second process attempting to own the same journal is rejected while the
  first owner is alive.

Tests must not introduce data races in their own counters or callbacks.
Use atomics for independent counters and synchronization for compound state.
ThreadSanitizer coverage should be available through the module's existing
sanitizer profile where supported.

The test must not assume that a mutex alone proves crash safety, that
in-process serialization proves multi-process ownership, or that a successful
shutdown call implies all asynchronous callbacks completed unless the
shutdown contract explicitly guarantees that result.

## 12. Test fixture and deterministic resource management

The test harness must be repeatable, isolated, and safe to run in parallel
with other EventBus tests.

### 12.1 Temporary storage

- Use a unique per-test temporary directory or collision-resistant file name.
- Keep all journal, lock, backup, rewrite, and dead-letter files inside that
  directory.
- Do not use a single fixed global path shared by unrelated tests.
- Remove stale files before a test only within its own owned directory.
- Keep the directory alive until every EventJournal/Outbox owner and worker
  has been shut down and destroyed.
- Verify cleanup without deleting files still owned by a live journal.
- Do not rely on the system temporary directory being writable without
  handling a clear setup failure.

### 12.2 RAII and teardown order

Fixtures must own their resources and enforce a safe destruction order.
A valid teardown sequence is:

1. Stop accepting new publication/replay work.
2. Shut down the delivery executor and wait for its documented terminal
   behavior.
3. Shut down/drain the EventBus according to the scenario.
4. Release subscriptions and callback captures.
5. Destroy EventBus and executor dependencies in a valid ownership order.
6. Destroy the Outbox/EventJournal owner and release the process lock.
7. Inspect final persisted files if the assertion requires it.
8. Remove the test-owned temporary directory.

The exact ordering must respect actual reference/lifetime relationships.
No callback may capture a reference to an object that has already been
destroyed. A timeout must fail the test with useful context, not detach a
worker that can continue using the fixture.

### 12.3 Assertion and diagnostics

- Every behavior check must remain active in supported build
  configurations; CMake must keep test assertions enabled.
- Prefer one assertion per independently meaningful invariant.
- Failure output must identify the scenario and expected/observed state.
- Avoid opaque chains of side effects inside one assertion.
- Do not swallow unexpected exceptions at the top level.
- Convert expected injected exceptions into explicit assertions.
- A timeout must report which future, callback, or shutdown phase failed.
- Tests must not depend on wall-clock scheduling order or arbitrary sleeps
  for correctness.

## 13. Relationship to neighboring tests

This executable composes neighboring EventBus contracts but does not replace
them.

| Neighbor | Its primary ownership | Durability test must not duplicate |
|---|---|---|
| `EventOutboxTests` | Outbox append, duplicate identity, retry metadata, expiry, tombstones, compaction, retention and corruption validation | Exhaustive Outbox record-format and maintenance internals |
| `EventJournalTests` | Journal framing, checksums, sequence, process lock, fault injection, recovery, rewrite, backup and restore | Full low-level journal parser/fault matrix |
| `EventSchemaRegistryPersistenceTests` | Descriptor validity, schema history, compatibility, catalog persistence and restore | Full schema catalog persistence matrix |
| `EventDeliveryExecutorTests` | Scheduler admission, retry policy, attempt accounting, completion and dead-letter routing | Full scheduler/executor state-machine matrix |
| `EventFailureRecoveryTests` | Listener failure isolation and failure routing | General listener-failure behavior unrelated to durable state |
| `EventConcurrencyTests` | EventBus concurrency and lifecycle stress | Broad high-volume stress/benchmark workload |
| `EventSecurityTests` | Authentication, authorization, classification and security invariants | Full access-control policy matrix |
| `EventBinaryPropertyTests` / `EventBinaryFuzz` | Binary parser properties and hostile byte streams | General-purpose fuzzing and exhaustive codec fuzz coverage |
| Distributed EventBus tests | Transport, remote acknowledgement, peer state and distributed retry | Network/protocol correctness and remote delivery guarantees |

This test owns the integration seams: durable append before dispatch,
reopening the Outbox, schema-compatible replay, acknowledgement after
successful delivery, and asynchronous durable delivery using the same
persisted identity.

## 14. Build and CTest contract

The test must be part of the normal EventBus unit/integration suite through
`Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`.

Required build properties:

- Target name: `EventDurabilityTests`.
- Source: `EventDurabilityTests.cpp`.
- Link: `GPlatform::Events`.
- Language: C++20.
- CTest name: `GPlatform.Events.EventDurabilityTests`.
- Warnings follow the module's supported compiler policy.
- Assertions remain enabled for the test target.
- The module's selected sanitizer instrumentation is applied through the
  existing EventBus sanitizer helper.
- No test-only dependency leaks into the production EventBus library.
- The executable is registered only when the normal EventBus test option is
  enabled.
- No duplicate target or CTest name is introduced.

The test must be independently selectable with:

```sh
ctest --test-dir <build-dir> -R '^GPlatform\\.Events\\.EventDurabilityTests$' --output-on-failure
```

The full EventBus suite must also discover it through ordinary CTest
enumeration. A configured target is not proof that it passed; build and test
results must be reported separately.

## 15. Required scenario matrix and acceptance criteria

The final test design must make each major lifecycle boundary independently
observable. At minimum, the following matrix must be covered:

| ID | Scenario | Required observable evidence |
|---|---|---|
| DUR-001 | Immediate synchronous delivery | Exact payload delivered; Outbox acknowledged; reopen shows no pending record. |
| DUR-002 | Stored with no subscriber | Stored result; one pending record; exact envelope survives reopen. |
| DUR-003 | Replay after Outbox reconstruction | Compatible event delivered once; acknowledgement committed; subsequent reopen remains empty. |
| DUR-004 | Schema type/version mismatch | No unsafe decode or dispatch; record remains pending. |
| DUR-005 | Schema-compatible historical version | Declared compatibility accepted; correct decoder path and context used. |
| DUR-006 | Serializer rejection/exception | No durable append; exception contained. |
| DUR-007 | Decoder rejection/exception | No dispatch; record remains pending; report counters correct. |
| DUR-008 | Before-storage rejection | No Outbox record. |
| DUR-009 | After-storage rejection | Durable record remains pending. |
| DUR-010 | Successful dispatch, failed acknowledgement | No false completed state; persisted state reconciled through reopen. |
| DUR-011 | Async transient failure then success | Same EventId; bounded attempt count; one completion; acknowledgement committed. |
| DUR-012 | Async permanent failure | Retry exhaustion; one terminal failure/dead-letter route; no false acknowledgement. |
| DUR-013 | Retry scheduling/shutdown failure | Terminal state and diagnostics observable; no unbounded retry. |
| DUR-014 | Duplicate identical append | Idempotent result; one logical pending event. |
| DUR-015 | Conflicting duplicate EventId | Rejected; original payload and metadata unchanged. |
| DUR-016 | Expired durable event | No dispatch; expiry/retention state durable. |
| DUR-017 | Journal corruption/recovery boundary | Fail closed or documented safe tail recovery; no false empty success. |
| DUR-018 | Process lock contention | Second owner rejected; first owner's journal remains valid. |
| DUR-019 | Concurrent independent publications | No loss, identity collision, or payload cross-association. |
| DUR-020 | Cleanup and shutdown | All workers stopped; all owners released; no leaked temp files or dangling callbacks. |

Acceptance requires all of the following:

1. Every row has a deterministic test or an explicitly identified owning
   neighboring test with a documented integration boundary.
2. Assertions verify both API results and persisted state where durability is
   involved.
3. A restart/reopen boundary is present; same-object assertions alone are not
   accepted as persistence proof.
4. Schema and serializer compatibility are explicit; payload length alone
   must never select a schema.
5. Delivery, scheduling, storage, and acknowledgement are counted separately.
6. Failure paths retain pending data unless an authoritative durable
   transition removes it.
7. Async tests are synchronized and bounded, with no sleep-based race
   assumptions.
8. Temporary resources and process locks are always released, including on
   assertion failure through RAII.
9. The test is registered once under the stable CTest identity.
10. No exactly-once guarantee is claimed for arbitrary consumer side effects.

## 16. Prohibited test patterns

The following patterns violate this contract:

- Treating `EventStatus::Stored` as delivered.
- Treating a nonzero task ID or `receipt.persisted` as proof that a consumer
  ran.
- Treating a transport send as remote processing acknowledgement.
- Acknowledging an event after decode failure, no subscriber, schema
  mismatch, authorization rejection, or consumer failure.
- Reconstructing a new EventId during retry or replay.
- Using only an in-memory counter to prove persistence.
- Reopening the same live journal path while its first owner still holds the
  process lock.
- Depending on a single fixed temporary filename shared across tests.
- Using arbitrary sleeps as the primary async synchronization mechanism.
- Capturing fixture references beyond their lifetime.
- Ignoring the boolean/status result from append or acknowledgement.
- Assuming an append failure always means "not committed" when the journal
  reports an uncertain durability outcome.
- Treating a corrupt journal as an empty Outbox.
- Silently decoding unknown schema versions with the current schema.
- Testing private members or duplicating production serialization logic.
- Claiming exactly-once delivery or exactly-once business side effects.
- Treating a dead-letter write as a successful consumer delivery.
- Hiding a failed test behind a timeout, swallowed exception, or disabled
  assertion.

## 17. Completion and maintenance policy

This specification is the durable acceptance contract for
`EventDurabilityTests.cpp`. Changes to the test source, EventOutbox,
EventJournal, serializer, schema registry, executor, or replay semantics must
preserve the invariants above or update this document in the same change when
the public contract intentionally changes.

A change is not complete merely because the executable compiles. The
maintainer must separately verify:

- CMake configuration and target generation.
- Compilation of `EventDurabilityTests`.
- Individual CTest execution.
- Relevant neighboring EventBus tests.
- Sanitizer execution where supported and applicable.
- Reopen/recovery behavior on the supported operating systems.
- No test-owned files or lock handles remain after completion.

This document does not claim those commands have been run. It defines the
evidence required before a test or implementation change can be declared
verified.

## 18. Source-of-truth references

The following files define the APIs and adjacent contracts that this test
must compose. The list is intentionally scoped to the durable event path;
it is not a claim that unrelated GPlatform systems are dependencies of this
test.

- `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`
- `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`
- `Levels/Level_1_Foundation/EventBus/tests/README.md`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/Events.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventBus.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventContext.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventOutbox.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventSerializer.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventSchema.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventSchemaRegistry.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventJournal.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventDeliveryExecutor.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventRetryPolicy.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventFailureHandler.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventDeadLetterStore.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/detail/DurableDelivery.hpp`
- `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/detail/EventBusCore.hpp`
- `Levels/Level_1_Foundation/EventBus/src/EventOutbox.cpp`
- `Levels/Level_1_Foundation/EventBus/src/EventJournal.cpp`
- `Levels/Level_1_Foundation/EventBus/src/EventDeliveryExecutor.cpp`
- `Levels/Level_1_Foundation/EventBus/tests/EventOutboxTests.cpp`
- `Levels/Level_1_Foundation/EventBus/tests/EventJournalTests.cpp`
- `Levels/Level_1_Foundation/EventBus/tests/EventSchemaRegistryPersistenceTests.cpp`
- `Levels/Level_1_Foundation/EventBus/tests/EventDeliveryExecutorTests.cpp`

The public headers and their owning implementation contracts take precedence
over illustrative examples in this document. If an API evolves, the test and
this specification must be updated together while preserving the reliability
invariants and architectural ownership boundaries above.
