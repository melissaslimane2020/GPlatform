# TransactionalEventConsumer — Public Contract and Engineering Specification

**Canonical header:** `include/GPlatform/Events/TransactionalEventConsumer.hpp`  
**Owning system:** Level 1 Foundation / EventBus  
**Public namespace:** `GPlatform::Events`  
**Language baseline:** C++20  
**Document status:** Normative design contract for consumers and EventBus integrators

---

## 1. Purpose

`TransactionalEventConsumer<T>` is the application-owned boundary for handling an event when the business effect and the consumer's durable progress must become visible as one atomic unit.

The interface exists to prevent a common reliability defect:

1. the consumer changes business state;
2. the consumer separately writes an EventBus checkpoint;
3. the process crashes between those writes;
4. redelivery either repeats the business effect or skips work that was never committed.

A transactional consumer replaces those two independent commits with one transaction controlled by the application or service that owns the business data. The implementation must commit the business effect and the consumer cursor in the **same transaction**. A successful return is a claim that this atomic commit is durable according to the storage system's configured durability guarantees.

The EventBus owns event publication, routing, subscription lifecycle, dispatch and delivery reporting. It does not own the application's database transaction, business tables, inbox table, aggregate state, or consumer cursor when this interface is used.

This contract is deliberately narrower than a general event handler. It is intended for consumers that can coordinate all required durable writes under one transaction manager or an equivalent atomic commit boundary.

## 2. Current public shape

The canonical public declaration is intentionally small:

```cpp
#pragma once

#include "EventContext.hpp"
#include <string>

namespace GPlatform::Events {

template<class T>
class TransactionalEventConsumer {
public:
    virtual ~TransactionalEventConsumer() = default;

    virtual bool ProcessAndCommit(
        const T& event,
        const EventContext& context,
        std::string& error) = 0;
};

} // namespace GPlatform::Events
```

The public contract consists of:

| Element | Responsibility |
|---|---|
| `T` | The already-decoded event payload type delivered by the EventBus. |
| `event` | A read-only reference to the event value for this delivery attempt. |
| `context` | Event identity, sequence, schema, routing scope, correlation and tracing metadata supplied by EventBus. |
| `error` | Caller-owned diagnostic output. Set a useful, non-sensitive explanation when returning failure. |
| `bool` result | `true` only after the effect and cursor have committed atomically; `false` means the delivery must not be treated as committed. |
| virtual destructor | Allows destruction through the base-class pointer held by the subscription adapter. |

The interface is a template so that a consumer receives its concrete event type without an unsafe cast in application code. It is an abstract adapter, not a database abstraction, transaction manager, event store, retry scheduler, or persistence implementation.

## 3. Normative success and failure semantics

### 3.1 Returning `true`

Returning `true` means all of the following are true:

1. The consumer validated the event and the metadata required by its business contract.
2. The consumer established whether this event had already been committed for this consumer and stream.
3. If the event was new, all required business mutations were applied within the transaction.
4. The durable consumer cursor or inbox/idempotency record was updated in that same transaction.
5. The transaction committed successfully.
6. The implementation has no remaining uncertainty about whether that transaction committed.
7. The consumer is safe if the EventBus acknowledges this delivery attempt and does not immediately redeliver it.

A duplicate already committed event may return `true` without repeating its business effect, provided the durable deduplication/cursor state proves that the same event was committed previously. This is a successful no-op, not a new business mutation.

Returning `true` must never mean merely that a callback ran, that a SQL statement was sent, that data was buffered, or that an independent checkpoint write appeared to succeed.

### 3.2 Returning `false`

Returning `false` means the consumer cannot prove that the event's effect and progress were committed atomically.

The implementation should set `error` to a concise diagnostic that identifies the failed stage without exposing payloads, credentials, private data, or raw database secrets.

Examples include:

- validation rejected the event;
- the event sequence is missing or violates the consumer's ordering rule;
- the database transaction could not begin;
- a business invariant failed;
- a required write failed;
- the cursor/inbox write failed;
- the transaction rolled back;
- the commit was known not to have happened.

A `false` result must not advance the durable cursor. If the transaction manager reports an ambiguous commit outcome, the implementation must not convert uncertainty into success or invent a rollback. It should return failure with a diagnostic that communicates uncertainty, then rely on durable deduplication and transaction recovery to make a subsequent delivery safe.

### 3.3 Exceptions

The public virtual function does not declare `noexcept`. An implementation may use exceptions internally, but it should normally translate expected operational failures into `false` plus `error`.

The EventBus transactional adapter invokes `ProcessAndCommit` through its subscription callback and converts a `false` result into a delivery failure. Unexpected exceptions are also failures at the dispatch boundary; they must not be interpreted as a committed event.

Do not throw merely to communicate ordinary validation errors or expected transient database failures when a diagnostic result can express them. Do not allow exceptions to escape a transaction while leaving transaction cleanup ambiguous. Use the database library's transaction RAII/rollback mechanism and verify its semantics.

## 4. Atomicity model

The required transaction boundary is:

```text
Receive event
    |
    v
Begin application-owned transaction
    |
    +--> Read consumer cursor / inbox identity
    |
    +--> Validate duplicate and ordering rules
    |
    +--> Apply business-state changes
    |
    +--> Record event identity and advance consumer cursor
    |
    v
Commit ONE transaction
    |
    +--> Commit confirmed: return true
    |
    +--> Rollback / known failure / uncertain outcome: return false
```

The business writes and progress record must share the same atomic commit domain. For a relational database, this normally means the same database connection and transaction. For another storage technology, the implementation must demonstrate an equivalent atomic primitive.

The following is **not** atomic and is forbidden as an implementation of this contract:

```text
Commit business state
Commit EventCheckpointStore separately
```

Nor is the reverse ordering safe:

```text
Commit EventCheckpointStore
Commit business state separately
```

A process crash, storage outage, failover, or power loss between those operations creates a gap. Merely placing both calls in one C++ function does not make them one transaction.

## 5. Relationship to EventCheckpointStore and SubscribeCheckpointed

GPlatform exposes two different consumption models. They must not be confused.

### 5.1 Transactional consumer

`EventBus::SubscribeTransactional<T>` accepts a `std::shared_ptr<TransactionalEventConsumer<T>>`. The consumer owns the transaction and must atomically persist its business effect and its own durable cursor/inbox state.

Use this model when the application can store the business effect and progress record in one atomic transaction.

### 5.2 Checkpointed callback

`EventBus::SubscribeCheckpointed<T>` accepts a consumer identity, an `EventCheckpointStore`, and a callback. The EventBus adapter invokes the callback and then commits the checkpoint through the EventBus-owned checkpoint store.

That sequence is **not** an atomic transaction with arbitrary application business storage. If the callback commits a business effect and the separate checkpoint write fails, the callback may run again. This is an at-least-once pattern and the callback must be idempotent or otherwise tolerate redelivery.

### 5.3 Selection rule

| Requirement | Correct starting point |
|---|---|
| Business effect and cursor share one database transaction | `SubscribeTransactional<T>` |
| Callback can be repeated safely and a separate EventBus checkpoint is sufficient | `SubscribeCheckpointed<T>` |
| External side effect cannot join the database transaction | Use an idempotency key, inbox/outbox, provider-side deduplication, or a compensating workflow; do not claim atomic exactly-once behavior |
| Durable event publication must be coordinated with a producer's business transaction | Use an application-owned transactional outbox at the producer boundary; EventBus `EventOutbox` alone does not magically join an unrelated application transaction |

Do not call `EventCheckpointStore::Commit` from a transactional consumer as a second independent persistence step and then claim the two writes are atomic. If the cursor is stored in the application's database, it is the application database's cursor/inbox record that belongs in the transaction.

## 6. Event identity, cursor identity and ordering

The implementation must define a stable consumer namespace. The interface does not provide a separate consumer ID argument, so the concrete consumer instance or its injected configuration must know which durable consumer identity it represents.

Use `EventContext` fields according to their documented meanings:

- `id`: stable event identity, suitable for inbox/deduplication when preserved across retries and redelivery.
- `sequence`: stream sequence, when the producer and transport provide a meaningful ordered sequence.
- `eventType` and `schemaVersion`: event contract identity and version.
- `tenantId`, `workspaceId`, `projectId`, `channel`, `partitionKey`: scope dimensions that may be required to isolate independent streams.
- `idempotencyKey`: producer- or domain-supplied idempotency identity when the event contract defines one.
- `correlationId`, `causationId`, `traceIdHex`, `spanId`, `parentSpanId`: diagnostic and causal metadata, not substitutes for authorization or durable event identity.
- `source` and `producerId`: provenance metadata, not authentication proof by themselves.

A cursor key must include every dimension that distinguishes independent progress streams. Do not use a global cursor for unrelated tenants, projects, channels, partitions, event types, or consumer identities.

A sequence number is meaningful only within its defined stream. Do not compare sequence values from unrelated partitions. If strict contiguous ordering is required, verify the expected next sequence inside the transaction. If the domain permits gaps, document the gap policy. A simple `sequence <= cursor` duplicate check is not sufficient when the consumer requires gap detection.

Reject a missing sequence when the consumer's contract requires ordered progress. Do not silently replace a missing sequence with wall-clock time, event creation time, arrival order, or a locally generated number.

When no reliable ordered sequence exists, use a durable inbox keyed by stable event identity and record each successfully processed event in the same transaction as the business effect.

## 7. Idempotency and redelivery

The EventBus may redeliver an event after a consumer failure, process restart, transport retry, lost acknowledgement, or an uncertain connection outcome. A transactional consumer must therefore be designed for duplicate delivery even though the transaction itself is atomic.

Recommended transaction algorithm:

1. Begin the transaction.
2. Look up the event identity in the consumer's durable inbox, or load the cursor for the complete stream key.
3. If the event is already committed, finish without repeating the business effect and return success only after the transaction's duplicate decision is safe.
4. If it is new, validate ordering and all business invariants.
5. Apply the business mutation.
6. Insert the inbox identity or advance the cursor using a conditional/unique operation that prevents concurrent duplicate commits.
7. Commit.
8. Return `true` only after commit confirmation.

Use a database uniqueness constraint or compare-and-swap/conditional update where appropriate. An in-memory set, mutex, cache, or static variable is not a durable deduplication mechanism.

If multiple EventBus workers can process the same consumer/stream concurrently, transaction isolation and database constraints must prevent both attempts from applying the same effect. A local mutex may reduce contention but is not a substitute for cross-process correctness.

If a transaction commits but the process dies before EventBus records delivery success, the event may be delivered again. The next attempt must recognize the committed identity and return a successful duplicate/no-op result.

## 8. Transaction ownership and resource lifetime

The concrete consumer implementation owns:

- its database/session/repository dependencies or references to their explicitly managed owners;
- transaction creation, commit and rollback;
- the business effect;
- the durable cursor/inbox record;
- event deduplication and ordering policy;
- mapping storage failures to safe diagnostics;
- thread-safety of its own state;
- shutdown coordination for any resources it uses.

The EventBus subscription retains a shared pointer to the consumer adapter, so the consumer object remains alive while that subscription callback owns it. This does not automatically extend the lifetime of raw references, pointers, database connections, repositories, or services stored inside the consumer. Those dependencies must outlive every possible invocation or be held through suitable owning handles.

Do not retain the `event` reference or the `context` reference after `ProcessAndCommit` returns. Copy only the values that must outlive the call, and ensure copied data follows the relevant privacy and retention policy.

Do not retain a reference to the caller's `error` string. It is an output parameter valid only for the duration of the call.

## 9. Concurrency and reentrancy

The interface itself does not promise that calls on one consumer instance are serialized. The consumer must be correct under the actual subscription and dispatch concurrency configuration.

The implementation must explicitly choose and document one of these strategies:

- serialize calls for the consumer/stream;
- allow concurrent calls for independent stream keys while serializing each key;
- allow full concurrency and rely on transaction isolation, uniqueness constraints and conditional cursor updates.

The selected strategy must prevent:

- two concurrent attempts from applying the same event twice;
- a later sequence from committing before a required earlier sequence;
- a cursor moving backwards;
- one tenant or partition suppressing another;
- data races in consumer-owned mutable state;
- deadlocks caused by inconsistent lock ordering;
- shutdown destroying dependencies while a transaction is active.

Avoid holding a broad application mutex while performing slow I/O unless the throughput and deadlock consequences are intentional and tested. Do not call arbitrary application callbacks while holding internal EventBus locks.

Reentrancy must be explicitly considered. If the business transaction can synchronously publish another event that routes back to the same consumer, define whether this is rejected, deferred, or handled through a separate transaction. Never allow accidental recursive processing to violate cursor ordering or transaction isolation.

## 10. Failure, retries and uncertain commits

The consumer must classify failures internally, even though the current interface exposes only a boolean and diagnostic string.

| Failure class | Required behavior |
|---|---|
| Invalid event or permanent business rejection | Do not advance the cursor. Return failure and expose a safe diagnostic. Route to the configured failure/dead-letter policy where appropriate. |
| Transient database or dependency outage before commit | Roll back; return failure; allow the EventBus delivery policy to decide whether and when to retry. |
| Business constraint conflict | Roll back unless the domain explicitly defines a successful duplicate/no-op outcome. |
| Cursor/inbox write failure | Roll back the business mutation in the same transaction; return failure. |
| Known transaction rollback | Return failure; do not report success. |
| Commit outcome uncertain | Do not guess. Return failure/uncertain diagnostic and make the next attempt reconcile using durable event identity. |
| Process crash before commit | Database rollback/recovery must leave both effect and cursor unapplied. |
| Process crash after confirmed commit but before delivery acknowledgement | Redelivery must be recognized as already committed and safely skipped. |

Retries are a delivery policy, not a license to repeat non-idempotent external actions. The EventBus retry scheduler cannot make an email, payment, HTTP request, filesystem write, or third-party API call part of the application's database transaction.

For external effects, use a transactional outbox: record the intent to perform the external action in the same transaction as the business mutation and cursor, then let a separate worker deliver it with a stable idempotency key. The worker must persist attempts, acknowledgements and retry state according to its own contract.

Do not retry permanent validation or authorization failures indefinitely. Retry limits, backoff, jitter, dead-letter behavior and operator recovery belong to the configured EventBus/application policy and must be visible in diagnostics.

## 11. Security and data handling

A transactional consumer is a business trust boundary. It must not assume that an event is authorized merely because EventBus routed it to a subscription.

- Validate the event type, schema version, required fields, size constraints and business invariants.
- Enforce tenant/workspace/project ownership using trusted application authorization state.
- Treat `source`, `producerId`, `tenantId`, `workspaceId`, and routing metadata as claims to validate, not credentials.
- Apply authorization before mutating business state.
- Use least-privilege database permissions scoped to the required tables and operations.
- Use parameterized database statements and safe serialization.
- Do not interpolate event payloads into SQL or shell commands.
- Do not place secrets, access tokens, full payloads, payment data, or restricted personal information in `error`, logs, traces, or metrics.
- Respect `EventContext::classification` and the application's data-retention rules.
- Bound diagnostic size and avoid leaking schema internals or database connection details to untrusted callers.
- Ensure deduplication keys cannot collide across tenants or consumers.
- Protect inbox/cursor records against unauthorized deletion, replay, or manual rollback.

A valid event ID is an identity value, not proof of sender authenticity. Authentication and authorization remain governed by EventBus security policy and the owning application's domain rules.

## 12. Observability

The implementation should emit structured, privacy-safe diagnostics for:

- consumer identity and event type;
- event ID or a safe stable hash;
- stream scope identifiers in appropriately redacted form;
- sequence and cursor decision;
- duplicate/no-op outcome;
- transaction begin/commit/rollback outcome;
- failure category and retryability;
- transaction duration and processing duration;
- correlation and trace identifiers where permitted.

Metrics should distinguish successful new commits, successful duplicate suppressions, validation failures, transient transaction failures, uncertain commit outcomes, ordering gaps, and retry exhaustion.

Do not log the entire event payload by default. Do not count a call as committed merely because the virtual method returned before the database transaction completed.

## 13. Integration with EventBus

The supported integration entry point is:

```cpp
EventSubscription SubscribeTransactional<T>(
    std::shared_ptr<TransactionalEventConsumer<T>> consumer,
    EventSubscriptionOptions options = {});
```

The adapter rejects a null consumer. For each matching delivery it calls `ProcessAndCommit(event, context, error)`. A `false` return is converted to a failed delivery with the supplied diagnostic, or a generic failure message if the diagnostic is empty.

A minimal application shape is:

```cpp
class OrderPlacedConsumer final
    : public GPlatform::Events::TransactionalEventConsumer<OrderPlaced> {
public:
    explicit OrderPlacedConsumer(OrderRepository& repository)
        : repository_(repository) {}

    bool ProcessAndCommit(
        const OrderPlaced& event,
        const GPlatform::Events::EventContext& context,
        std::string& error) override
    {
        // Pseudocode contract:
        // 1. Begin one repository/database transaction.
        // 2. Check the durable inbox/cursor for this consumer and event.
        // 3. If already committed, return a successful duplicate result.
        // 4. Validate and apply the order-side effect.
        // 5. Insert the inbox identity / advance the cursor in this same transaction.
        // 6. Commit; return true only when commit is confirmed.
        // 7. On any pre-commit failure, roll back and set a safe error.
        return repository_.ApplyOrderPlacedAtomically(event, context, error);
    }

private:
    OrderRepository& repository_; // Must outlive every subscription invocation.
};
```

The repository method above is illustrative application code, not a GPlatform API. Its name does not imply that such a method currently exists in the repository.

Subscription ownership should be explicit:

```cpp
auto consumer = std::make_shared<OrderPlacedConsumer>(orderRepository);
auto subscription = eventBus.SubscribeTransactional<OrderPlaced>(consumer);
```

Keep the subscription handle alive for as long as delivery is required. During shutdown, stop accepting new work, drain or cancel according to the EventBus lifecycle contract, wait for in-flight consumer invocations, then destroy the consumer's dependencies and database resources.

Do not detach a consumer from the service that owns its repository while deliveries may still be running.

## 14. Relationship to durable publication and distributed delivery

Transactional consumption is one side of an end-to-end reliability design. It does not, by itself, make event publication transactional with the producer's business transaction, nor does it guarantee remote delivery.

A reliable producer commonly writes its business state and an outbox record in one producer-owned transaction. A publisher later sends the outbox event. The consumer then commits its business effect and inbox/cursor atomically. This yields a recoverable, duplicate-tolerant pipeline.

```text
Producer transaction
  business mutation + producer outbox row
                  |
                  v
             Event delivery
                  |
                  v
Consumer transaction
  inbox/deduplication + consumer business mutation + cursor
```

The producer outbox and consumer inbox are separate responsibilities. The EventBus `EventOutbox` and `EventCheckpointStore` provide EventBus-owned persistence facilities, but neither automatically joins an application's private database transaction.

For distributed transport, acknowledgements, retries and peer state describe transport/delivery progress. They do not replace the consumer's atomic business transaction. A transport ACK must never be interpreted as proof that a consumer's business transaction committed unless the protocol explicitly binds that ACK to the consumer's committed result.

## 15. API and compatibility constraints

The public header should remain a small declaration-only contract.

- Keep the namespace `GPlatform::Events`.
- Keep the template parameter as the event payload type.
- Keep the virtual destructor.
- Keep the event parameter as `const T&`.
- Keep the context parameter as `const EventContext&`.
- Keep the explicit diagnostic output and boolean commit result unless a separately reviewed API migration replaces them.
- Do not add database-specific headers, concrete storage dependencies, EventBus internal headers, or implementation code to this public interface.
- Do not introduce a second transaction manager or a second checkpoint owner in Level 1.
- Do not make the interface responsible for retries, dead-letter storage, event routing, serialization, or transport acknowledgements.
- Any future richer result type must preserve the distinction between committed, not committed, duplicate already committed, and commit outcome uncertain.
- Any ABI/API change must be reviewed against downstream consumers and exported package compatibility.

The header includes `EventContext.hpp` because the public method accepts that type by reference. It includes `<string>` because the public contract uses `std::string`. The interface should not rely on unrelated transitive includes.

## 16. Testing strategy and acceptance criteria

The existing EventBus test target `TransactionalConsumerTests` demonstrates a basic successful adapter path: a test consumer updates an in-memory effect and cursor before returning `true`, and the EventBus reports delivery. This is a useful API smoke test, but an in-memory test adapter does **not** prove crash safety, durable atomicity, database isolation, or exactly-once business effects.

The full contract requires the following test layers.

### 16.1 Interface and adapter tests

- A valid shared consumer can be subscribed.
- A null consumer is rejected.
- A successful consumer produces a delivered result.
- A consumer returning `false` produces a failed delivery.
- An empty diagnostic produces a safe generic failure.
- A non-empty diagnostic is propagated without being rewritten as success.
- An exception is handled as a delivery failure.
- The subscription retains the consumer for the documented lifetime.
- Reset/shutdown waits for or safely handles an in-flight invocation according to lifecycle policy.

### 16.2 Atomicity tests

Use a real transactional test database or a deterministic transaction test double that faithfully models atomic commit/rollback:

- business effect and inbox/cursor commit together;
- failure before the business write leaves neither change;
- failure after the business write but before cursor insertion rolls back both;
- failure during cursor update rolls back the business mutation;
- transaction commit failure does not report success;
- a crash/restart before commit leaves the event eligible for processing;
- a crash/restart after commit but before EventBus acknowledgement suppresses duplicate effects;
- an ambiguous commit is reconciled by durable event identity, not by guessing.

A fake that simply updates two in-memory fields before returning `true` is not an atomicity test.

### 16.3 Idempotency and ordering tests

- Re-delivering the same event ID does not repeat the business effect.
- The same event ID in a different consumer namespace does not collide.
- Independent tenant/workspace/project/channel/partition streams remain isolated.
- Duplicate sequence values are handled according to the stream contract.
- A lower sequence cannot move the cursor backwards.
- A gap is rejected or accepted according to an explicit gap policy.
- Out-of-order concurrent deliveries cannot violate required ordering.
- A transaction uniqueness conflict is resolved as duplicate or failure, never as two committed effects.

### 16.4 Concurrency and lifecycle tests

- Concurrent duplicate attempts commit at most one business effect.
- Concurrent distinct events preserve the declared stream ordering.
- Separate partitions can progress independently when configured.
- Consumer state has no data races.
- Shutdown does not destroy database resources during an active transaction.
- Consumer destruction occurs only after all invocations release their ownership.
- Reentrant publication does not deadlock or corrupt cursor progress.

### 16.5 Security and diagnostics tests

- Invalid schema versions and malformed required metadata are rejected.
- Unauthorized tenant/project access causes no business mutation.
- Error strings do not contain payloads, credentials, SQL secrets or restricted data.
- Diagnostic output is bounded.
- Duplicate suppression is observable without logging sensitive payloads.

### 16.6 Build and package tests

- The header compiles as a standalone public include with the EventBus public include root.
- The interface is consumable through the exported `GPlatform::Events` target.
- C++20 remains the public language feature baseline.
- The existing `TransactionalConsumerTests` target remains registered under `GPLATFORM_EVENTS_BUILD_TESTS`.
- New tests are added to the EventBus-owned `tests/CMakeLists.txt`, not to an unrelated level.
- Installed headers include `TransactionalEventConsumer.hpp` through the existing EventBus include-directory installation rule.

### 16.7 Acceptance gate

The contract is satisfied only when:

1. The concrete consumer commits business state and its durable cursor/inbox in one atomic transaction.
2. Success is returned only after confirmed commit or a proven already-committed duplicate.
3. Failure never advances durable progress.
4. Redelivery after an uncertain acknowledgement cannot repeat a committed business effect.
5. Consumer identity and all relevant stream dimensions are isolated.
6. Ordering and gap semantics are explicit.
7. Concurrency is safe across threads and processes, not only within one object.
8. External side effects use an outbox/idempotency strategy rather than a false atomicity claim.
9. Errors and telemetry are useful but privacy-safe.
10. Resource lifetime and shutdown are safe.
11. Public API, EventBus integration, tests and CMake ownership remain consistent.
12. Documentation does not claim that the current smoke test proves durable exactly-once behavior.

## 17. Known limits and claims that must not be made

The interface alone does not provide:

- an automatic database transaction;
- automatic cursor or inbox storage;
- automatic deduplication;
- exactly-once delivery across arbitrary systems;
- global event ordering;
- cross-database atomic commit;
- atomicity for HTTP, email, payment, filesystem, or other external side effects;
- a guarantee that every event has a non-zero sequence;
- automatic retry or dead-letter policy;
- a thread-safety guarantee for the concrete consumer;
- a guarantee that a `true` result is durable if the implementation violates this contract.

The term **exactly-once** must be qualified. This contract can provide exactly-once *business effect within one atomic storage boundary* when the consumer's durable deduplication/cursor record and business mutation share that boundary. Event delivery itself can still be repeated. The observable result is duplicate-tolerant, effectively-once processing at that transactional boundary, not a universal exactly-once transport guarantee.

## 18. Related source files and ownership

| File | Relationship |
|---|---|
| `EventContext.hpp` | Supplies event identity, sequence, schema, routing scope, classification and trace metadata. |
| `EventBus.hpp` | Stable public EventBus facade. |
| `detail/EventBusCore.hpp` | Implements `SubscribeTransactional<T>` and adapts the consumer contract into delivery. |
| `EventCheckpointStore.hpp` | Separate EventBus-managed durable checkpoint facility for checkpointed callbacks. |
| `EventJournal.hpp` | EventBus-owned journal abstraction used by EventBus persistence facilities. |
| `EventOutbox.hpp` | EventBus-owned durable outbound event facility; not an application transaction coordinator. |
| `EventResult.hpp` | Defines delivery result statuses including listener and storage failures. |
| `EventSubscriptionOptions.hpp` | Defines subscription identity, filtering, concurrency and delivery policy inputs. |
| `tests/TransactionalConsumerTests.cpp` | Existing transactional subscription smoke test. |
| `tests/EventCheckpointStoreTests.cpp` | Exercises checkpoint identity, persistence, redelivery suppression and handle lifetime for the separate checkpointed path. |
| `tests/CMakeLists.txt` | Owns EventBus test executable registration. |
| `CMakeLists.txt` | Owns the `GPlatformLevel1EventBus` target, public include roots, C++20 feature and installation. |
| `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` | Repository-wide domain ownership contract; EventBus remains a Level 1 foundation service. |
| `EventBus/README.md` | System-level EventBus vision, delivery, persistence, security and operational boundaries. |

The EventBus owns this public abstraction and its dispatch adapter. The application owns the transactional implementation and the business data. Neither side may silently take over the other's durable state.

---

**Final contract statement:** `TransactionalEventConsumer<T>::ProcessAndCommit` is a synchronous application-owned atomic-commit boundary invoked by EventBus delivery. A `true` result certifies that the business effect and the consumer's durable progress are committed together, or that the event was already committed and safely deduplicated. A `false` result certifies no such commit. All retries, duplicate handling, ordering, transaction isolation, external side effects, resource lifetime and diagnostics must preserve that distinction.
