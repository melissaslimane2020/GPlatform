# EventFailureHandler.cpp — Implementation Architecture and Behavioral Contract

> **Document status:** Normative target-state specification for the implementation unit `src/EventFailureHandler.cpp`. This document defines the responsibilities, invariants, failure semantics, integration behavior, and verification expected of the source file. It is not a claim that every target capability is already implemented.
>
> **Canonical owner:** Level 1 — Foundation / EventBus  
> **Implementation unit:** `Levels/Level_1_Foundation/EventBus/src/EventFailureHandler.cpp`  
> **Public contract:** `include/GPlatform/Events/EventFailureHandler.hpp`  
> **Related public architecture contract:** `include/GPlatform/Events/EventFailureHandler.README.md`

## 1. Mission and responsibility

`EventFailureHandler.cpp` implements the final recording boundary for an event-delivery failure that has already been classified by the delivery/retry flow as terminal. Its job is to turn that decision into a validated `DeadLetter` record and submit the record to the explicitly selected dead-letter destination.

The implementation must make two distinct facts observable:

1. **Delivery failed:** the event could not be delivered under the active delivery and retry policy.
2. **Failure recording succeeded or failed:** the system did or did not retain the corresponding dead-letter record.

A failure to persist a failure is itself an operational failure. The implementation must never convert it into a successful-looking result, silently discard it, or claim durable retention when only volatile memory accepted the record.

The source file should remain a small, focused translation unit. It implements the public `EventFailureHandler` contract; it is not a second EventBus engine or a general recovery subsystem.

## 2. Architectural ownership

This implementation belongs exclusively to **Level 1 — Foundation / EventBus**.

| Neighbor | Owns | Boundary with this implementation |
|---|---|---|
| EventDispatcher / EventBus core | Consumer selection, callback invocation, aggregate delivery outcome | Supplies the delivery result; does not delegate dispatch or consumer execution to the failure handler |
| EventRetryPolicy | Retry eligibility, attempt budget, delay/backoff and jitter | Determines retry behavior; the handler records only after terminal disposition |
| EventRetryScheduler | Scheduling, cancellation and execution of delayed attempts | Owns retry task lifecycle; the handler must not schedule work |
| EventDeliveryExecutor | Coordinates attempts, calls delivery, decides retry versus terminal recording | Calls the handler after retry is no longer possible or appropriate |
| EventFailureHandler | Validates the terminal failure input, builds the dead-letter representation and records it | Does not own retry policy, delivery, redrive, or destination lifecycle |
| DeadLetterQueue | Bounded, process-local retention | Accepts volatile records and reports capacity rejection |
| EventDeadLetterStore | Journal-backed persistence, indexing, retention, audit and controlled redrive | Owns persistent storage and its lifecycle; the handler calls its public contract |
| EventMetrics / diagnostics / audit | Operational counters, measurements and authoritative audit history | Consume or expose outcomes without duplicating the dead-letter journal |

The dependency direction is one-way: the handler consumes the public contracts of its destinations and EventBus value types. It must not depend on Level 2–11 systems, UI/editor services, project-management services, renderer code, or private implementation details of unrelated systems.

## 3. Source-file scope

### 3.1 Responsibilities implemented here

The source unit is responsible for:

- Rejecting inputs that cannot identify a valid event or a meaningful event type.
- Applying the shared `EventResult` acceptance semantics before creating a dead letter.
- Constructing a self-consistent `DeadLetter` value from the validated failure envelope.
- Preserving every supported piece of event, failure, correlation and retry metadata supplied by the public API.
- Selecting the configured destination according to an explicit and documented policy.
- Submitting the record exactly once per handling operation.
- Returning an outcome that accurately identifies acceptance, rejection, destination and durability class.
- Translating destination failures into an explicit recording failure according to the public exception contract.
- Keeping the operation synchronous and bounded by the destination's documented behavior.

### 3.2 Responsibilities explicitly excluded

This file must not:

- Invoke event subscribers or middleware.
- Decide whether another retry should be attempted.
- Calculate retry delays, add jitter, or create retry tasks.
- Spawn worker threads, detached tasks, timers, or background services.
- Execute a dead-letter redrive or replay.
- Delete, compact, restore, rotate, or otherwise manage destination files.
- Implement a second journal, audit log, queue, index, or persistence format.
- Invent event IDs, consumer identities, trace IDs, schema versions, or delivery facts.
- Log raw payload bytes or copy unrestricted payload content into diagnostics.
- Convert an accepted delivery result such as `NoSubscribers` into a listener failure.
- Swallow destination errors and report success.

These boundaries keep retry, storage, lifecycle, and recovery ownership singular.

## 4. Input contract and validation

The implementation must consume a validated failure envelope with enough information to describe the actual failed delivery. The public header defines the API shape; this source file enforces its runtime preconditions.

The target input should carry, where available:

- Original `EventId` and canonical event type.
- Schema version and immutable event context.
- Terminal `EventStatus` and stable failure category.
- Bounded diagnostic reason.
- Attempt count with a documented meaning.
- Failed consumer/delivery identity when failure is consumer-scoped.
- Correlation, trace, span and causation metadata.
- Data classification and payload-retention/redaction policy.
- Original payload size and either retained payload bytes or an explicit redacted representation.
- Retry-policy metadata needed to explain why the terminal state was reached.

Validation must happen before destination mutation. At minimum:

1. Event identity must be non-zero.
2. Event type must be non-empty and within the canonical type bound.
3. Schema version must be valid and non-zero.
4. Failure status must represent a non-accepted terminal outcome.
5. Failure category must be a supported stable value or an explicit `Unknown` category.
6. Attempt-count semantics must be defined and the value must not be silently wrapped.
7. Context metadata must satisfy `EventContext` bounds and validation rules.
8. Payload size must respect the active per-record and destination limits.
9. Classification and redaction metadata must agree with the actual payload bytes.
10. Any required failed-consumer identity must be present for a consumer-scoped record.

Unknown optional metadata remains explicitly unknown. The implementation must not fill missing fields with fabricated values or infer a failed consumer from an aggregate delivery count.

## 5. Accepted versus terminal outcomes

The source must use `EventResult::Accepted()` as the shared definition of accepted delivery. Every accepted status must be rejected by the failure handler, including:

- `Delivered`
- `Accepted`
- `AcceptedQueued`
- `Stored`
- `NoSubscribers`

A `NoSubscribers` result is a routing/subscription outcome, not automatically a failed listener execution. The caller must apply the EventBus routing contract rather than treating absence of subscribers as a dead-letter condition.

Non-accepted statuses may be recorded only after the caller has made the terminal decision. The handler must not independently classify a potentially transient failure as permanent or override the retry policy. Examples of terminal outcomes include exhausted retry budget, an explicitly non-retryable failure, or an authorized quarantine decision.

The attempt count must describe the actual number of delivery attempts under the documented `EventDeliveryExecutor` contract. It must not be interpreted as a count of queue insertions, scheduler submissions, or subscribers unless the API explicitly defines it that way.

## 6. Dead-letter construction

The constructed `DeadLetter` must be a faithful, self-consistent representation of the original event and the terminal failure.

### 6.1 Identity and event metadata

Preserve the original event identity, type, schema version, source, tenant/workspace/project scope, partition key, correlation identifiers and trace context supplied by the validated input. Do not generate a replacement identity while recording a failure.

### 6.2 Failure metadata

Preserve the terminal status, stable failure category, bounded reason, attempt count and failure timestamp. The timestamp must use the documented wall-clock domain for persisted records; monotonic timestamps used for scheduling must not be serialized as wall-clock time.

If the failure reason is empty, use a stable, non-sensitive fallback reason. Do not use arbitrary exception text as a category or metric label. Diagnostic text must be bounded and sanitized before it reaches storage or logs.

### 6.3 Payload policy

Payload retention is governed by data classification and destination policy, not by convenience.

- Retain bytes only when the classification is permitted by the configured store policy.
- When redaction is required, remove all payload bytes before persistence.
- Preserve the original payload byte count separately from the retained payload byte count.
- Mark redaction explicitly and consistently.
- Reject inconsistent states, including a redacted record that still contains payload bytes.
- Never serialize raw payload bytes into logs, error messages, audit details, or metrics.
- Do not introduce payload fingerprints unless a separate cryptographic and privacy contract defines their use.

The handler must not bypass `EventDeadLetterStore` classification limits. The store remains authoritative for its configured persistence limits and redaction enforcement.

## 7. Destination selection and write semantics

Destination selection must be deterministic and visible in the returned outcome.

### 7.1 In-memory destination

When configured with `DeadLetterQueue`, the handler submits the completed record to the bounded queue. A successful push means **volatile process-local retention only**. It does not imply restart durability.

If the queue is full or has zero capacity, the operation must report a recording failure. It must not evict another event, silently drop the new record, or return success.

### 7.2 Persistent destination

When configured with `EventDeadLetterStore`, the handler submits the record through `Put`. A successful return means the store accepted the record under its documented journal and filesystem guarantees. The handler must not overstate those guarantees as universal power-loss durability.

A failed persistent write must remain a persistent-write failure. It must not silently fall back to the in-memory queue and then claim durable success.

### 7.3 Configuration precedence

If the public API supports one destination per handler instance, the constructor-selected destination is authoritative and stable for the handler lifetime. If a future API supports multiple destinations or fallback, precedence and fallback must be explicit configuration with an outcome that distinguishes persistent acceptance from volatile fallback.

The implementation must not rely on accidental pointer-check ordering to define product policy. It must reject an invalid configuration in which no destination exists.

### 7.4 Exactly one destination operation

For a single handling request, the implementation must make one destination submission according to the selected policy. It must not write to both destinations unless an explicit multi-sink contract defines atomicity, partial success, ordering and failure reporting.

## 8. Return value and error propagation

A production-grade contract must distinguish validation failure from destination failure and must distinguish volatile acceptance from persistent acceptance.

The preferred public result is a structured recording outcome containing:

- Accepted/rejected state.
- Stable recording status or error category.
- Selected destination kind.
- Whether the record is volatile or accepted by the persistent store.
- Original event identity and stored-record identity when available.
- Bounded diagnostic detail.
- Whether the selected destination's documented durability guarantee was achieved.

The result vocabulary should reuse the EventBus error/result model where practical. It must not create a competing, ambiguous status system.

If the public API remains boolean for compatibility, `true` may mean only that the selected destination accepted the record; it must not imply more than the selected destination contract guarantees. The caller must still be able to observe why `false` was returned through the agreed diagnostics/error channel.

Exception behavior must be explicit and consistent with the declaration. If the operation is specified as non-throwing, destination exceptions must be translated into a failed outcome. If exceptions are permitted, they must propagate to a caller that is contractually responsible for handling them. Catch-all suppression followed by a success-shaped return is forbidden.

## 9. Idempotency and duplicate handling

The handler must preserve the identity of the original event. Duplicate handling must be deterministic and must not create unbounded duplicate dead letters.

The idempotency key should use the event identity and, where partial delivery is supported, the failed consumer/delivery identity plus a failure generation or attempt scope. An event-level ID alone may be insufficient when different consumers fail independently.

The exact duplicate semantics belong to the public handler/destination contract:

- Re-observing the same terminal failure must not erase newer failure information.
- A new terminal failure after a genuinely new delivery attempt must not be confused with a duplicate observation.
- A persistent upsert must not be described as append-only uniqueness unless the store guarantees it.
- A duplicate result must be explicit if callers need to distinguish first acceptance from idempotent acceptance.

The source must not implement a second idempotency database or an unbounded in-memory deduplication set.

## 10. Partial delivery and consumer scope

An aggregate `EventResult` can describe a publish operation in which some consumers succeeded while another failed. The handler must not turn partial delivery into a claim that every consumer failed.

Where the caller can provide consumer-scoped delivery information, the record should identify the failed consumer/delivery unit and preserve successful-delivery context needed to prevent unsafe replay.

Where only an aggregate result is available, the record must explicitly preserve that limitation. It must not invent a consumer identity or imply that replaying the entire event is duplicate-safe.

The handler records the failure; the authorized recovery path decides whether a consumer-scoped or event-scoped redrive is safe.

## 11. Concurrency, lifetime and exception safety

The handler should be immutable after construction. Concurrent calls are safe only to the extent guaranteed by the selected destination and the handler's own state.

Required rules:

- Do not mutate shared handler state during `Handle`.
- Do not retain references to caller-owned strings, results, contexts or payload buffers after the call.
- Build the record using owned values before handing it to the destination.
- Do not hold a handler lock across journal or filesystem operations.
- Rely on the destination's documented synchronization; do not add a second lock around the entire store.
- The destination object must outlive every in-flight call.
- The containing EventBus/service composition root owns destination lifetime and must stop/drain delivery work before destroying the destination.
- Do not spawn threads or detach work.
- If allocation or destination operations fail, propagate/report the failure according to the public exception contract without leaving partially initialized handler state.

The raw-pointer destination representation in a lightweight handler is acceptable only with an explicit non-owning lifetime contract. The handler must never delete or otherwise assume ownership of a destination passed by reference.

## 12. Observability and privacy

The handler must make recording outcomes measurable without duplicating the store's audit journal.

Useful bounded metrics include:

- Terminal failure records attempted.
- Records accepted by persistent storage.
- Records retained only in volatile memory.
- Rejections by validation, capacity, policy and destination failure.
- Redacted versus retained payload counts and bytes.
- Duplicate/idempotent submissions where supported.
- Recording latency and destination error category.

Metric labels must have bounded cardinality. Do not use event IDs, project IDs, tenant IDs, trace IDs, payload contents or arbitrary exception messages as metric labels.

The persistent store owns the authoritative dead-letter lifecycle audit, including redrive, deletion and retention operations. The handler should pass correlation metadata through the record so the failure can be related to that audit history.

## 13. Lifecycle and recovery boundary

The handler is synchronous and does not own a lifecycle state machine. It must not accept new work after its destination lifetime has ended; that condition is prevented by the containing service's shutdown ordering.

The intended delivery flow is:

```text
EventDispatcher / delivery core
        |
        v
EventDeliveryExecutor
        |
        +--> attempt delivery
        |       |
        |       +--> accepted --> complete
        |       |
        |       +--> retry allowed --> EventRetryScheduler
        |       |                         |
        |       |                         +--> next attempt
        |       |
        |       +--> terminal failure
        |                    |
        |                    v
        |             EventFailureHandler
        |                    |
        |                    +--> DeadLetterQueue (volatile)
        |                    |
        |                    +--> EventDeadLetterStore (persistent)
        |
        +--> report delivery and recording outcomes to caller
```

The handler must not perform redrive. Recovery tooling must use the persistent store's audited retry/redrive interface and apply current schema, authorization, idempotency and consumer-availability checks. Failed redrive must retain the original record and produce an auditable failure outcome.

If dead-letter recording itself fails, the caller or higher-level recovery coordinator remains responsible for the next safety action. The handler cannot recover an event whose only copy has already been lost.

## 14. Build and source integration

The source file is compiled exactly once into the owning EventBus production target:

- Target: `GPlatformLevel1EventBus`
- Public aliases: `GPlatform::Level1::EventBus`, `GPlatformEvents`, and `GPlatform::Events`
- Language level: C++20
- Source registration: `src/EventFailureHandler.cpp` in `EventBus/CMakeLists.txt`
- Public declaration: `include/GPlatform/Events/EventFailureHandler.hpp`

The implementation must include its canonical public header first. It should include additional headers only when required by the implementation and must not reach into unrelated private implementation directories.

Any public API evolution must keep the following synchronized:

1. `EventFailureHandler.hpp` and its installed-header contract.
2. `EventFailureHandler.cpp`.
3. EventBus CMake source/test registration.
4. Owner-level unit and integration tests.
5. This implementation contract and the header-level architecture contract.

Do not add another implementation source, duplicate class, alternate destination abstraction or shadow public header.

## 15. Required behavioral invariants

The implementation is acceptable only when all applicable invariants hold:

1. Every accepted `EventResult` is rejected for dead-letter recording.
2. Invalid event identity, event type, schema or context is rejected before destination mutation.
3. The handler records only a failure already determined to be terminal by the caller's retry/classification policy.
4. The stored record describes the original event and does not fabricate metadata.
5. The selected destination is deterministic and explicit.
6. A full in-memory queue is reported as a recording failure.
7. Persistent-write failure is never reported as persistent success.
8. Volatile acceptance is never described as restart-durable retention.
9. Payload redaction leaves no residual payload bytes and preserves original size metadata.
10. Partial delivery is not represented as total delivery failure.
11. Duplicate handling follows a documented idempotency key and conflict policy.
12. Concurrent calls cannot corrupt handler state or violate destination synchronization.
13. Destination lifetime outlives every in-flight handler call.
14. Exceptions and destination failures remain observable.
15. The handler never retries, dispatches, redrives, deletes, compacts or restores records.
16. Diagnostics and metrics do not leak payload data or create unbounded cardinality.
17. Store audit and persistence remain owned by `EventDeadLetterStore`.

## 16. Verification matrix

Tests must exercise the public behavior through `EventFailureHandler`, not merely test the queue or store independently.

| Area | Required test evidence |
|---|---|
| Input validation | Invalid ID, empty/oversized type, invalid schema/context and absent destination are rejected without destination mutation |
| Accepted statuses | `Delivered`, `Accepted`, `AcceptedQueued`, `Stored` and `NoSubscribers` are never recorded |
| Terminal statuses | Each supported terminal status/category is recorded with its stable classification |
| Record fidelity | Event ID, type, reason, attempts, schema, source, scope, trace and correlation metadata are preserved |
| Payload | Empty, bounded, oversized, classified and redacted payload cases; redacted records contain zero payload bytes |
| Volatile queue | Successful push, zero capacity, full capacity and concurrent capacity contention |
| Persistent store | Successful put, rejected put, capacity exhaustion, I/O/journal failure and restart reconstruction |
| Destination policy | Constructor-selected destination, no implicit fallback, and explicit outcome destination/durability |
| Idempotency | Repeated same failure, distinct consumer failures for one event, and newer failure conflicting with an older record |
| Partial delivery | Successful consumer is not represented as failed; failed consumer scope is preserved when available |
| Error propagation | Destination exceptions follow the declared throw/no-throw contract and never become false success |
| Concurrency/lifetime | Concurrent distinct and duplicate calls; shutdown ordering with in-flight calls; destination remains alive |
| Privacy | Sensitive payload classification, reason sanitization, bounded diagnostics and bounded metric labels |
| Integration | Retry exhaustion through `EventDeliveryExecutor` produces one correct dead-letter record and reports recording failure separately |

Tests should use deterministic fixtures and isolated temporary storage. Avoid arbitrary sleeps. Inject clocks and storage failures where the owning contracts permit. Run ThreadSanitizer on supported toolchains for concurrency coverage, and report platform limitations explicitly.

The current test registration is controlled by `GPLATFORM_EVENTS_BUILD_TESTS` in the EventBus CMake configuration. Existing recovery and store test executables are useful foundations, but their existence alone does not prove that the handler's complete contract is covered. A dedicated handler-focused suite should be registered in the EventBus test CMake file when the public behavior is implemented.

## 17. Implementation review checklist

Before accepting a change to this source file, verify:

- [ ] The public header is the first include.
- [ ] The handler has no dependency on higher-level GPlatform systems.
- [ ] Accepted statuses use the shared `EventResult::Accepted()` contract.
- [ ] The caller, not the handler, owns retry exhaustion and terminal classification.
- [ ] Every field copied into `DeadLetter` has a defined source and validation rule.
- [ ] Payload redaction occurs before bytes reach persistent storage.
- [ ] Destination choice and durability semantics are explicit.
- [ ] No fallback can disguise a persistent write failure.
- [ ] The return/error result distinguishes recording failure from delivery failure.
- [ ] No callbacks, retries, redrive or filesystem lifecycle operations occur here.
- [ ] Concurrency and destination lifetime assumptions are documented and tested.
- [ ] The implementation is compiled once by the owning target.
- [ ] Tests are registered, executed and reported with exact evidence.
- [ ] The source and documentation do not claim capabilities that remain planned.

## 18. Relationship to adjacent documentation

This file-level document complements rather than replaces the following contracts:

- `include/GPlatform/Events/EventFailureHandler.README.md` — public API architecture, complete failure-record semantics, destination policy and system-level verification contract.
- `include/GPlatform/Events/EventFailureHandler.hpp` — actual public declaration and ownership shape.
- `include/GPlatform/Events/DeadLetterQueue.hpp` — dead-letter value and bounded volatile queue contract.
- `include/GPlatform/Events/EventDeadLetterStore.hpp` — persistent store, limits, audit and redrive interface.
- `include/GPlatform/Events/EventResult.hpp` — accepted and terminal delivery status vocabulary.
- `include/GPlatform/Events/EventContext.hpp` — event metadata, classification and validation.
- `src/EventDeliveryExecutor.cpp` — attempt/retry orchestration and terminal-handler call site.
- `src/EventRetryPolicy.cpp` and `src/EventRetryScheduler.cpp` — retry policy and delayed task ownership.
- `tests/EventFailureRecoveryTests.cpp` and `tests/EventDeadLetterStoreTests.cpp` — existing recovery/store test entry points.
- `CMakeLists.txt` and `tests/CMakeLists.txt` — production and test target registration.

---

**Governing principle:** `EventFailureHandler.cpp` must record a terminal failure faithfully and safely, report whether that recording actually succeeded, and leave delivery, retry, storage lifecycle and recovery execution with their single authoritative owners.
