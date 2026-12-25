# EventDeliveryPolicy.hpp — Normative Delivery Policy Contract

> **Document type:** File-specific architectural, semantic, and API contract  
> **Canonical public header:** `include/GPlatform/Events/EventDeliveryPolicy.hpp`  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Public namespace:** `GPlatform::Events`  
> **Language baseline:** C++20  
> **Primary related contracts:** `EventResult.hpp`, `EventRetryPolicy.hpp`, `EventDeliveryExecutor.hpp`, `EventQueuePolicy.hpp`, `EventSubscriptionOptions.hpp`, `EventBusConfig.hpp`  
> **Primary implementation owner:** EventBus  
> **Status distinction:** This document specifies the contract the policy must satisfy. It does not claim that the current two-field declaration is already enforced by every EventBus delivery path.

## 1. Purpose and authority

`EventDeliveryPolicy` is the declarative policy value that describes **how one logical event delivery is allowed to execute and what duplicate-delivery guarantee the caller requests**.

It belongs to EventBus because delivery semantics are part of the foundational event contract. Producers and consumers must be able to reason about those semantics without depending on scheduler internals, thread implementation details, or a particular transport.

The policy has two independent dimensions:

1. **Delivery guarantee:** whether a logical delivery may be attempted more than once.
2. **Execution mode:** whether delivery is performed inline or handed off for asynchronous execution.

These dimensions must remain independent. Asynchronous execution does not imply at-least-once delivery, and synchronous execution does not imply at-most-once delivery. A policy must never be interpreted as proof that a callback ran, an event was persisted, a remote peer acknowledged it, or a business side effect committed.

The public header is a contract declaration, not an executor, queue, retry loop, persistence store, transport, or subscription registry. It must remain a small value-oriented interface.

## 2. Ownership and boundaries

The sole owner is:

`Levels/Level_1_Foundation/EventBus/`

| Concern | Canonical owner | Relationship to this policy |
|---|---|---|
| Guarantee and execution-mode vocabulary | `EventDeliveryPolicy.hpp` | Declares the requested delivery semantics |
| Final outcome and acceptance predicate | `EventResult.hpp` | Reports what actually happened |
| Retry count, delay, multiplier and jitter | `EventRetryPolicy.hpp` | Supplies retry mechanics when retries are permitted |
| In-process attempt scheduling | `EventRetryScheduler.hpp` | Schedules delayed work; does not define delivery guarantees |
| Delivery attempt and terminal failure coordination | `EventDeliveryExecutor.hpp` | Executes a delivery callable and applies retry/failure handling |
| Queue capacity and overflow behavior | `EventQueuePolicy.hpp` | Controls admission and queue overflow, not duplicate semantics |
| Per-consumer concurrency and retry configuration | `EventSubscriptionOptions.hpp` | Supplies subscriber-specific limits and retry settings |
| Bus-wide worker count, queue and validation settings | `EventBusConfig.hpp` | Configures the EventBus instance |
| Durable publication and replay | `EventOutbox.hpp`, checkpoint and recovery contracts | Supplies persistence/recovery capabilities where explicitly used |
| Distributed sending and acknowledgements | Distributed EventBus contracts | Defines peer-level protocol and acknowledgement semantics |
| Business side-effect idempotency | The consuming domain | Prevents duplicate effects in the consumer's own transaction boundary |

The policy must not:

- Own or create threads, workers, queues, timers, executors, retry schedulers, stores, or transports.
- Store mutable delivery progress, counters, receipts, acknowledgements, or runtime handles.
- Decide routing, subscription matching, authentication, authorization, or schema compatibility.
- Replace `EventRetryPolicy` or duplicate its retry parameters.
- Turn a queue admission result into a delivery-completion result.
- Promise durable or exactly-once processing without a concrete transactional protocol.
- Introduce dependencies on higher architecture levels.
- Create a second public delivery-policy type elsewhere in GPlatform.

Higher-level systems may select and pass this policy through EventBus public APIs. They must not reimplement its semantics or maintain a shadow policy registry.

## 3. Public vocabulary

The current public vocabulary is:

```cpp
namespace GPlatform::Events
{
    enum class DeliveryGuarantee
    {
        AtMostOnce,
        AtLeastOnce
    };

    struct EventDeliveryPolicy
    {
        DeliveryGuarantee guarantee = DeliveryGuarantee::AtMostOnce;
        bool asynchronous = false;
    };
}
```

The declaration above records the existing API shape and defaults. The normative meaning of each member is defined below. Any future API expansion must preserve source compatibility where feasible and must be justified by a real missing semantic requirement, not by convenience alone.

### 3.1 `DeliveryGuarantee`

The enum describes the permitted multiplicity of attempts for one logical delivery to one selected consumer/recipient within the explicitly stated delivery scope.

#### `AtMostOnce`

- The delivery operation may be invoked zero or one time.
- Once an attempt has been dispatched, the policy must not cause another invocation for the same logical delivery.
- A failed callback, timeout, lost acknowledgement, or uncertain outcome must not silently trigger a duplicate invocation under this guarantee.
- The system may report failure or an indeterminate outcome; it must not manufacture success.
- A queue or scheduler rejection before dispatch is an admission failure, not a successful delivery.
- At-most-once does not mean guaranteed delivery. Loss is possible when the selected execution path fails before the callback is invoked.
- A caller that requires stronger completion evidence must inspect the actual result/acknowledgement contract, not infer it from the policy value.

At-most-once is appropriate when duplicate invocation is more harmful than a possible missed delivery, or when the consumer cannot safely tolerate repeated invocation.

#### `AtLeastOnce`

- The system may invoke the delivery operation one or more times until its configured retry/acknowledgement policy reaches a terminal condition.
- Duplicate invocation is an expected possibility, not an exceptional impossibility.
- The stable event identity must be preserved across attempts.
- The retry count and delay must come from the applicable `EventRetryPolicy` or the owning durable/distributed retry contract. The guarantee enum itself does not define attempt counts or timing.
- The system must stop retrying when the owning retry policy is exhausted, cancelled, rejected by the scheduler, or terminated by the relevant lifecycle contract.
- A terminal failure must be observable through the established failure/dead-letter/diagnostic path.
- The consumer must be idempotent or use an explicit deduplication/transaction strategy when repeated side effects would be unsafe.

At-least-once is not an exactly-once guarantee. A callback may complete its side effect and then lose its acknowledgement, causing a subsequent attempt. The policy cannot determine whether an external side effect committed unless the consumer or transport supplies an authoritative transactional result.

### 3.2 `asynchronous`

This flag selects the execution handoff mode. It must not change the meaning of `guarantee`.

- `false`: the selected delivery operation is executed inline on the documented caller/dispatch execution context. The caller may be affected by callback latency. The API must define whether the returned result describes callback completion or only an earlier stage.
- `true`: the selected delivery operation is admitted to an asynchronous execution path. The caller receives an admission/acceptance result; it must not be told that the callback completed merely because work was queued.
- Asynchronous admission must be bounded by queue capacity, per-consumer pending limits, and the configured overflow/backpressure policy.
- Rejection, timeout, cancellation, and shutdown must remain distinguishable from successful delivery.
- The asynchronous path must define which subscriber set is bound to an accepted event and what cancellation/unsubscription does to already accepted work.
- Callback execution context and thread-affinity must be documented. UI or thread-affine consumers must perform an explicit handoff to their owning executor.
- The implementation must not block an event-loop or real-time callback while waiting for asynchronous work to finish.

The flag is not a promise of parallel execution. An asynchronous path may serialize work, apply per-consumer concurrency limits, or use a bounded worker pool. Actual concurrency is governed by the owning EventBus and subscription contracts.

## 4. The two dimensions form independent choices

All four combinations are meaningful and must retain their separate semantics.

| Guarantee | Execution mode | Required interpretation |
|---|---|---|
| AtMostOnce | synchronous | Invoke inline no more than once; return/report the actual inline outcome according to the API |
| AtMostOnce | asynchronous | Admit at most one future invocation; admission is not completion |
| AtLeastOnce | synchronous | Repeated attempts are permitted by the retry contract; blocking/latency consequences must be explicit |
| AtLeastOnce | asynchronous | Queue/dispatch work asynchronously and allow retries under the retry contract; duplicate invocation remains possible |

No implementation may silently normalize these combinations into one preferred mode. If a particular combination is unsupported by a concrete API, it must be rejected explicitly before accepting the event, with a documented status. It must not be silently downgraded to another guarantee.

## 5. Guarantee scope and terminology

The phrase “delivery guarantee” is incomplete unless its scope is identified. The contract must distinguish:

- **Logical event:** one event identity and immutable event meaning.
- **Recipient/consumer delivery:** delivery of that event to one selected subscriber or recipient.
- **Attempt:** one invocation of the delivery operation.
- **Admission:** acceptance into a queue or scheduler.
- **Dispatch:** the point at which the delivery callable is invoked.
- **Completion:** the delivery operation returns or reports a terminal result.
- **Acknowledgement:** an explicit signal from the consumer or remote peer under its protocol.
- **Persistence:** durable storage has committed the event or delivery state according to the store contract.
- **Business effect:** the consumer's domain-side state change has committed.

The guarantee in this type applies to the delivery operation within the selected EventBus path. It must not be generalized into a global guarantee for all subscribers, all transports, or all business side effects.

A single event may be delivered to several subscribers. Each recipient has its own outcome and may have its own retry and concurrency policy. A failure for one recipient must not be represented as a global failure or global success without an explicit aggregation contract.

Timestamps alone do not establish event ordering. If ordered delivery is required, the owning queue/partition/transport contract must define the ordering key and its scope.

## 6. Relationship with retry policy

`DeliveryGuarantee` and `EventRetryPolicy` answer different questions:

- `DeliveryGuarantee`: may this logical delivery be attempted more than once?
- `EventRetryPolicy`: how many attempts are allowed, and how are their delays calculated?

The policy must not duplicate `maxAttempts`, `initialDelay`, `maxDelay`, `multiplier`, or `jitterRatio`.

Required consistency rules:

1. `AtMostOnce` must not schedule a second invocation, regardless of retry-policy defaults.
2. `AtLeastOnce` may use a validated retry policy; its maximum total-attempt interpretation must be taken from that policy's contract.
3. A retry must preserve the original event identity and stable idempotency key.
4. Retry metadata must not be incorporated into event identity.
5. A retry must not occur after cancellation or terminal shutdown has taken effect.
6. A retry scheduling failure must become a visible terminal condition, not an infinite loop or silent success.
7. Exceptions from user callbacks must be translated into the owning error/result model and must not escape a scheduler worker.
8. Completion/failure callbacks must not run while internal scheduler or EventBus locks are held.
9. The implementation must define whether retries are per subscriber, per event, per peer, or per outbox record. These scopes must not be conflated.

The in-process `EventDeliveryExecutor` uses an in-memory scheduler. Its existence does not make retry state durable. If retries must survive process termination, the delivery path must use the durable Outbox/recovery and acknowledgement contracts.

## 7. Relationship with EventResult

The policy describes requested behavior. `EventResult` describes an observed outcome. They must not be interchangeable.

In particular:

- `AcceptedQueued` means the asynchronous queue accepted work; it does not mean a callback ran.
- `Accepted` or `Stored` must be interpreted according to the exact API that produced the result.
- `Delivered` must only be returned when the owning path has evidence that its documented delivery operation completed.
- `NoSubscribers` is not proof that a consumer processed the event.
- `QueueFull`, `QueueTimeout`, `Stopped`, `Cancelled`, `ListenerFailed`, and `TransportFailed` must not be converted to success-shaped defaults.
- A timeout may leave the side-effect outcome unknown. Retrying an operation with an unknown outcome is safe only when idempotency or transactional semantics make it safe.

The policy must not add an implicit boolean conversion or success predicate that competes with `EventResult::Accepted()`.

## 8. Durability and process failure

The enum values do not, by themselves, promise survival across process or machine failure.

### 8.1 In-memory execution

When the selected path uses only an in-memory queue or scheduler:

- Pending work may be lost on process termination.
- A retry scheduled in memory may disappear on restart.
- A nonzero scheduler task identifier is not a durable receipt.
- A queue admission result is not a persistent commit.
- The documentation and API result must state these limitations.

### 8.2 Durable delivery

When the caller requires delivery recovery after restart, the implementation must use the owning durable delivery path. That path must define:

- The atomic boundary at which the event becomes durable.
- Stable event and recipient identity.
- Outbox state transitions and recovery behavior.
- Acknowledgement identity and validation.
- Retry ownership and persisted attempt state.
- Duplicate detection and consumer idempotency.
- Dead-letter behavior after exhaustion.
- Crash windows before/after send, side effect, acknowledgement, and checkpoint commit.
- Retention, quotas, corruption handling, and recovery diagnostics.

A durable outbox may provide durable publication/retry, but it does not automatically make a consumer's external side effect exactly once. The consumer must commit its side effect and deduplication/checkpoint state atomically, or use an equivalent protocol.

### 8.3 Exactly-once is deliberately absent

The current enum has no `ExactlyOnce` value. This is intentional and must remain so unless a concrete transaction protocol is designed, integrated, and tested end to end.

Do not add an `ExactlyOnce` enum member as a marketing label. A valid exactly-once claim must identify the transaction participants, commit protocol, failure recovery, deduplication boundary, and scope in which the guarantee is actually proven.

## 9. Ordering, concurrency and isolation

The policy does not define ordering or concurrency. Those belong to the queue, dispatcher, subscription, and transport contracts.

The integration must explicitly define:

- Whether callbacks for one subscriber can overlap.
- Whether event order is preserved per subscriber, partition, key, channel, or not at all.
- Whether different subscribers execute independently.
- Whether retry attempts may be interleaved with newer events.
- Whether priority scheduling can starve lower-priority deliveries.
- Whether callbacks may re-enter EventBus.
- Whether cancellation prevents queued callbacks, running callbacks, or only future retries.
- How unsubscription interacts with a previously captured subscriber snapshot.
- How shutdown drains or cancels accepted work.

No global FIFO or cross-process ordering may be inferred from `asynchronous`, `AtLeastOnce`, a worker count, or a timestamp.

Callbacks are application code. Internal locks must be released before invoking them unless a separately documented and proven contract requires otherwise. Callback exceptions and slow callbacks must be isolated and observable.

## 10. Backpressure, bounded resources and overload

The policy must be applied within the resource limits of the owning EventBus.

The integration must respect:

- Queue capacity and the selected `QueueOverflow` behavior.
- Producer enqueue timeout.
- Per-consumer `maxInFlight`, `maxAsyncInFlight`, and `maxPendingDeliveries` limits.
- Retry scheduler capacity and shutdown state.
- Event size and any payload/metadata bounds.
- Cancellation and shutdown deadlines.

When a limit is reached, the system must return or record an explicit overload/admission result. It must not silently allocate an unbounded queue, spawn unbounded workers, drop a non-droppable event, or claim delivery.

`DropOldest` is a queue policy with potentially destructive semantics. It must not be used for a delivery that promises stronger retention unless the owning contract explicitly excludes that event class from dropping.

## 11. Lifecycle and cancellation

A delivery policy is meaningful only while its owning EventBus and execution resources are alive.

The integration must define and test:

- Behavior before the bus starts.
- Behavior while the bus is running.
- Admission behavior after stopping begins.
- Whether accepted queued work is drained or cancelled during shutdown.
- Whether running callbacks are allowed to finish.
- Whether a retry can be scheduled while shutdown is beginning.
- Whether cancellation prevents a future attempt.
- What the caller can observe when cancellation races with callback completion.
- Idempotent shutdown behavior and the lifetime of callback-captured objects.

A cancellation request is not proof that an already-running side effect was rolled back. If the side-effect outcome is uncertain, the result must preserve that uncertainty.

The policy object itself must not own cancellation state. Cancellation belongs to the concrete subscription, delivery task, or lifecycle owner.

## 12. Security and privacy

The policy is not an authorization mechanism. A caller cannot gain permission to publish or receive an event by selecting a delivery guarantee or execution mode.

The integration must preserve the EventBus security boundary:

- Authenticate and authorize producers and subscribers according to the configured access controller.
- Validate event schema and context before admission where required.
- Preserve tenant, workspace, project, channel, and source isolation.
- Do not leak event payloads through policy diagnostics.
- Do not log secrets, credentials, raw confidential payloads, or private callback data.
- Ensure retries do not bypass authorization revocation or policy revalidation requirements.
- Define whether authorization is checked at admission, dispatch, or both for the relevant transport.
- Bound retry-generated diagnostics and dead-letter payloads.

The policy must not contain credentials, principal objects, payloads, filesystem paths, or transport secrets.

## 13. API and compatibility requirements

The header must remain self-contained and cheap to include.

Required properties:

- All public declarations remain in `GPlatform::Events`.
- Include only the standard headers and EventBus public contracts actually required by the declaration.
- No dependency on private `detail/` headers.
- No platform-specific APIs or third-party library types.
- No dynamic allocation, I/O, thread creation, global mutable state, or static initialization side effects.
- Default construction yields the documented safe default.
- The type remains a simple value type suitable for copying and passing by value.
- Invalid enum values received from deserialization or untrusted boundaries must be rejected by the consuming boundary; they must not be treated as a valid default.
- Do not serialize the in-memory enum ordinal as a durable/network contract. If serialization is introduced, define explicit stable wire values, versioning, validation, and unknown-value behavior.
- Adding fields or changing defaults must be reviewed for aggregate initialization, source compatibility, ABI, and downstream consumers.
- Avoid a constructor or private members that would unnecessarily break existing aggregate initialization unless a documented compatibility decision requires it.

The policy should not become a broad configuration object. Retry tuning, queue limits, authorization, ordering, durability, and diagnostics remain with their respective owners.

## 14. Required integration path

The intended integration is explicit and single-owner:

1. The producer or subscription selects an `EventDeliveryPolicy`.
2. The EventBus validates the enum value and whether the selected API supports the requested execution mode.
3. Routing selects the eligible recipient set under the EventBus routing/security contract.
4. The dispatcher applies the execution mode without changing the guarantee.
5. The guarantee controls whether a failed/uncertain delivery may be invoked again.
6. If retries are permitted, the owning retry contract supplies attempt limits and delay.
7. If durable recovery is required, the Outbox/acknowledgement path owns persistence and replay.
8. The consumer applies idempotency/transaction rules appropriate to repeated attempts.
9. The EventBus reports admission, completion, failure, cancellation, and persistence as distinct outcomes.
10. Metrics, audit and diagnostics record the actual lifecycle without exposing payload secrets.

The policy must be passed through the real path. Merely including this header, storing the struct in a configuration object, or adding a test that constructs it does not prove integration.

### 14.1 No duplicate policy source of truth

There must be one authoritative mapping from the public policy to runtime behavior. Do not independently reinterpret the same fields in the publisher, router, queue, retry executor, distributed sender, and consumer adapter.

If different delivery domains require different semantics, introduce explicit adapters at their boundaries while preserving the single public vocabulary and documenting the scope of each adapter.

### 14.2 Existing EventBus APIs

The EventBus currently exposes distinct synchronous publication, asynchronous publication, durable publication, subscription retry options, and distributed outbox retry mechanisms. Their existing contracts must be examined before adding policy parameters.

Do not assume that `EventDeliveryPolicy::asynchronous` automatically selects `PublishAsync`, or that `DeliveryGuarantee::AtLeastOnce` automatically activates `EventDeliveryExecutor`. The owning API must explicitly accept, propagate, validate, and apply the policy. If an API already has an equivalent execution-mode or retry contract, document the authoritative mapping rather than introducing a competing control.

## 15. Required tests

A dedicated policy contract suite should be added under the EventBus-owned test directory and registered in `tests/CMakeLists.txt`. Existing test files are useful supporting coverage, but their presence alone does not prove this policy is integrated.

### 15.1 Value and API tests

- Default construction selects `AtMostOnce` and synchronous execution.
- Both declared guarantee values are distinguishable.
- Both execution modes are distinguishable.
- All four guarantee/mode combinations can be represented.
- The type is copyable and assignable as intended.
- The header compiles when included alone in a clean translation unit.
- The public include path works through the exported EventBus target.
- Invalid enum values are rejected at the consuming boundary.

### 15.2 Guarantee tests

- At-most-once invokes a recipient no more than once after callback failure.
- At-most-once does not schedule a retry after an uncertain/failed result.
- At-least-once retries only within the configured total-attempt limit.
- At-least-once preserves the same event identity across every attempt.
- Retry exhaustion produces one terminal failure/dead-letter operation.
- Scheduler rejection is observable and does not cause a tight retry loop.
- A successful result is not retried.
- Repeated delivery does not mutate the original event identity or payload semantics.

### 15.3 Execution-mode tests

- Synchronous delivery executes on the documented calling/dispatch context.
- Synchronous result semantics distinguish callback completion from admission.
- Asynchronous publication returns an admission result before callback completion where applicable.
- Asynchronous callbacks execute on the documented worker/executor context.
- Queue saturation and consumer pending limits reject or backpressure according to contract.
- Asynchronous execution does not imply concurrent execution when limits require serialization.
- Callback exceptions do not terminate workers.
- Callback completion is not invoked more than once.

### 15.4 Cross-product tests

Test all four combinations independently:

- AtMostOnce + synchronous.
- AtMostOnce + asynchronous.
- AtLeastOnce + synchronous.
- AtLeastOnce + asynchronous.

For every combination, verify attempt count, callback context, result semantics, cancellation, shutdown, and failure visibility.

### 15.5 Durability and recovery tests

Where the policy is used with durable delivery:

- Crash after outbox commit but before send.
- Crash after send but before acknowledgement.
- Duplicate acknowledgement and lost acknowledgement.
- Consumer side effect committed before checkpoint/ack failure.
- Restart and replay with stable idempotency identity.
- Retry exhaustion and dead-letter persistence.
- Corrupt or unavailable durable store.
- Recovery must not claim exactly-once unless the consumer transaction proves it.

### 15.6 Concurrency and lifecycle tests

- Concurrent publishers using different policies.
- Concurrent shutdown and submission.
- Cancellation racing with a due retry.
- Unsubscription after asynchronous admission.
- Callback reentrancy.
- Slow callback and worker saturation.
- No callback is invoked while an internal mutex is held.
- No use-after-free when caller-owned callback state is destroyed.
- No unexpected retry after shutdown has become effective.

### 15.7 Test registration and evidence

Tests must be built and registered by the EventBus-owned CMake test target. The verification report must name the exact test command, configuration, compiler, and result. Source inspection or a successful compile must not be reported as runtime verification.

## 16. Build, packaging and dependency rules

- The header remains under the EventBus public include root.
- The existing EventBus install rule must continue to install it as part of `include/GPlatform/Events`.
- Consumers link the exported `GPlatform::Events` / `GPlatform::Level1::EventBus` target according to the package contract.
- No additional third-party dependency is justified by this value type.
- No private implementation header is required to construct or inspect the policy.
- Tests must be registered in the owning EventBus test CMake file.
- The public target remains C++20.
- Any new implementation source must be registered exactly once in the EventBus library target.
- Package/install validation must confirm the header is available to an external consumer.

## 17. Failure modes and required reporting

The integration must preserve distinctions among:

| Condition | Required interpretation |
|---|---|
| Invalid policy enum | Reject before dispatch; report invalid configuration/input |
| Queue full | Admission failure; no delivery claim |
| Queue timeout | Admission timed out; no delivery claim |
| Bus stopping/stopped | Reject new work; apply documented drain/cancel behavior to accepted work |
| Callback failure under AtMostOnce | Terminal delivery failure; no second invocation |
| Callback failure under AtLeastOnce | Retry only if the owning retry policy permits it |
| Retry scheduler rejection | Terminal scheduling failure, visible to diagnostics |
| Retry exhaustion | Terminal failure routed to the failure handler/dead-letter path |
| Consumer overload | Explicit overload/backpressure result |
| Durable store failure | Persistence failure; never report durable acceptance |
| Lost remote acknowledgement | Outcome may be uncertain; retry only under idempotent/acknowledged protocol |
| Cancellation race | Report the actual/uncertain outcome; do not imply rollback |
| Authorization revoked | Apply the owning security contract; retry must not bypass it |

Diagnostic messages must be bounded and must not include raw event payloads or secrets.

## 18. Non-goals

`EventDeliveryPolicy` does not provide:

1. Exactly-once delivery or exactly-once business effects.
2. Durable retry state or crash recovery by itself.
3. Acknowledgement from a local subscriber or remote peer.
4. Global FIFO or cross-partition ordering.
5. A worker pool, thread affinity, or parallelism guarantee.
6. Queue capacity, overflow, backpressure, or admission quotas.
7. Schema registration, validation, routing, authentication, or authorization.
8. Consumer-side idempotency or transactional side-effect handling.
9. A dead-letter store or persistent event journal.
10. Cancellation of a callback already executing.
11. A guarantee that an accepted asynchronous task will eventually run after process termination.
12. A guarantee that a callback returning success means an external business transaction committed.

These capabilities belong to the relevant EventBus owner contracts and must be composed explicitly.

## 19. Change-control checklist

Before changing this header or its semantics:

1. Search the entire repository for `EventDeliveryPolicy` and `DeliveryGuarantee`.
2. Identify every public API, internal dispatcher, subscription, retry executor, durable path, and distributed adapter that reads or should read the policy.
3. Verify that there is one authoritative interpretation of each field.
4. Inspect aggregate initializers and downstream source/ABI compatibility.
5. Check enum serialization, persistence, and protocol boundaries before changing enum values or order.
6. Define the guarantee scope and the meaning of admission, dispatch, completion, acknowledgement, and persistence.
7. Add tests for all four combinations and the failure/lifecycle boundaries.
8. Register tests and sources in the owning CMake files.
9. Update this contract and the EventBus system README when semantics change.
10. Verify package installation and a clean external consumer.
11. Inspect the diff for unrelated changes and confirm no higher-level dependency was introduced.

## 20. Related source map

Read and maintain this contract together with:

- `include/GPlatform/Events/EventDeliveryPolicy.hpp` — policy vocabulary and defaults.
- `include/GPlatform/Events/EventResult.hpp` — observed result and accepted-status semantics.
- `include/GPlatform/Events/EventRetryPolicy.hpp` — attempt count and delay calculation.
- `include/GPlatform/Events/EventRetryScheduler.hpp` — in-process delayed task scheduling.
- `include/GPlatform/Events/EventDeliveryExecutor.hpp` — attempt execution and terminal failure handling.
- `src/EventDeliveryExecutor.cpp` — current executor behavior.
- `src/EventRetryPolicy.cpp` — retry validation and delay implementation.
- `src/EventRetryScheduler.cpp` — scheduler lifecycle and worker behavior.
- `include/GPlatform/Events/EventQueuePolicy.hpp` — queue capacity and overflow vocabulary.
- `include/GPlatform/Events/EventSubscriptionOptions.hpp` — per-consumer limits and retry settings.
- `include/GPlatform/Events/EventBusConfig.hpp` — bus-wide configuration.
- `include/GPlatform/Events/EventBusTypes.hpp` — bus state and delivery receipts.
- `include/GPlatform/Events/detail/EventBusCore.hpp` — EventBus orchestration and actual publication paths.
- `include/GPlatform/Events/EventOutbox.hpp` — durable publication boundary.
- `include/GPlatform/Events/DistributedOutboxRetryWorker.hpp` — distributed retry and acknowledgement workflow.
- `tests/EventDeliveryExecutorTests.cpp` — current executor retry/failure tests.
- `tests/EventRetrySchedulerTests.cpp` — current scheduler tests.
- `tests/EventCoreTests.cpp` — current core publication and asynchronous-delivery coverage.
- `tests/CMakeLists.txt` — EventBus test registration.
- `CMakeLists.txt` — library sources, public includes, installation and export.
- `README.md` — EventBus system-level architecture and delivery semantics.
- `../README.md` — Level 1 Foundation responsibilities.
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — domain ownership and dependency direction.
- `Levels/TEST_OWNERSHIP.md` — test placement and suite boundaries.

## 21. Acceptance criteria

The policy contract is complete only when:

- [ ] The two guarantee values have precise, testable attempt semantics.
- [ ] The execution-mode flag has precise admission, callback-context, and result semantics.
- [ ] Guarantee and execution mode remain independent.
- [ ] The guarantee scope identifies the recipient and delivery path.
- [ ] Retry mechanics remain owned by `EventRetryPolicy` and the appropriate retry executor.
- [ ] At-most-once never retries a logical recipient delivery.
- [ ] At-least-once explicitly permits duplicates and requires an idempotency strategy for unsafe side effects.
- [ ] Admission, dispatch, completion, acknowledgement, and persistence are distinct.
- [ ] In-memory retry is not described as durable.
- [ ] Exactly-once is not claimed without a proven transactional protocol.
- [ ] Ordering, concurrency, cancellation, shutdown, and backpressure remain with their authoritative owners.
- [ ] Security and tenant isolation cannot be bypassed by policy selection or retries.
- [ ] The policy is applied through a real EventBus execution path, not merely stored or documented.
- [ ] All four policy combinations have registered behavioral tests.
- [ ] Public header, CMake installation/export, and external consumption remain correct.
- [ ] Documentation distinguishes required behavior from behavior actually implemented and verified.

---

**Governing rule:** `EventDeliveryPolicy` expresses what delivery behavior is requested; the EventBus execution path must prove what actually happened. A policy value is never an acknowledgement, a durable receipt, a retry implementation, or evidence of a committed business effect.
