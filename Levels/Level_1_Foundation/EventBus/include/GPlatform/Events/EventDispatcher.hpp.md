# EventDispatcher.hpp — Synchronous Listener Fan-Out Contract

## 1. Purpose

`EventDispatcher.hpp` defines the small, stateless dispatch primitive used to invoke an already-selected sequence of callbacks for one event value. Its responsibility is deliberately narrow: it performs ordered, synchronous fan-out and converts callback completion or failure into the shared `EventResult` contract.

The dispatcher is a low-level execution helper. It is not the EventBus, a subscription registry, a router, a queue, a scheduler, a persistence layer, or a distributed transport. It must remain small enough that its behavior can be understood without knowing the internal implementation of the complete EventBus.

The governing principle is:

> Select and authorize recipients before dispatch; then invoke the selected callbacks predictably, isolate callback failures, and report the aggregate outcome without changing the event.

This document specifies the intended architectural and behavioral contract of the header. It is a product-level specification, not a claim that every requirement described here is already implemented.

## 2. Ownership and architectural position

Canonical owner:

- Level: `Level_1_Foundation`
- System: `EventBus`
- Public header: `include/GPlatform/Events/EventDispatcher.hpp`
- Public namespace: `GPlatform::Events`
- Public type: `EventDispatcher`
- Primary result contract: `EventResult` and `EventStatus` from `EventResult.hpp`

The header is part of the public EventBus include surface and is exported with the EventBus public headers. It is also exposed through the `Events.hpp` umbrella header.

The intended relationship between the major responsibilities is:

1. EventBus owns publication, subscription registration, recipient selection, policy enforcement, queue admission, lifecycle, and delivery orchestration.
2. EventRouter owns route decisions and their policy evidence.
3. EventSchemaRegistry owns event schema identity, compatibility, validation, and consumer schema permissions.
4. EventMiddlewarePipeline owns the configured middleware stages and their execution contract.
5. EventDispatcher owns only the final synchronous invocation of a supplied listener sequence and aggregation of callback outcomes.

The dispatcher must not independently rediscover subscribers or re-evaluate routing, schema, authorization, tenant, workspace, project, or classification policy. It must receive an already-selected listener sequence from its caller. A caller must never use the dispatcher as a shortcut around EventBus policy enforcement.

## 3. Responsibility

For a supplied event object and an ordered collection of compatible listener callables, the dispatcher must:

- invoke each eligible callable synchronously on the calling thread;
- pass the same event object as a read-only reference to every listener;
- preserve the supplied listener order;
- isolate an individual listener exception so that one failing listener does not prevent later listeners from being attempted;
- count only callbacks that complete normally as delivered;
- produce one deterministic aggregate `EventResult`;
- avoid taking ownership of the event or the listener collection;
- avoid retaining references to either after the dispatch call returns.

The dispatcher must not mutate the event, mutate the caller's listener collection, or introduce hidden scheduling, queueing, retry, persistence, or network activity.

## 4. Public API and type contract

The public type is a final, lightweight class in `GPlatform::Events`. Its dispatch operation is a function template over the event type.

The established call shape is:

```cpp
template<class T>
EventResult Dispatch(
    const T& event,
    const std::vector<std::function<void(const T&)>>& listeners
) const;
```

The contract of this operation is:

- `T` is the concrete event payload type selected by the caller.
- `event` is borrowed for the duration of the call and is never copied or modified by the dispatcher.
- `listeners` is borrowed for the duration of the call.
- each listener receives `const T&`;
- listener invocation is synchronous and sequential;
- the return value describes the outcome of this dispatch attempt, not durable acceptance or end-to-end delivery.

The dispatcher should not grow a second event representation or introduce a parallel event identity, schema, context, or result type. Shared result semantics remain owned by `EventResult.hpp`.

Any future overload, callable abstraction, or range-based API must preserve these semantics and must be justified by measured use cases. It must not silently change ordering, exception isolation, lifetime, or result meaning.

## 5. Dispatch algorithm and ordering

A dispatch attempt follows one simple, observable sequence:

1. Initialize the aggregate outcome as `NoSubscribers` with zero successful deliveries.
2. Visit the supplied listener sequence from beginning to end.
3. Invoke each valid listener with the same immutable event reference.
4. On normal return, increment the successful-delivery count exactly once.
5. On an exception, record the failure according to the diagnostic rule below and continue with the next listener.
6. After all listeners have been considered, select the final status from the complete outcome.

The order is the order supplied by the caller. The dispatcher must not sort listeners, infer priority, deduplicate callbacks, or make the order dependent on addresses, hash iteration, thread scheduling, or implementation details.

If priority ordering is required, the owning EventBus selection/orchestration layer must provide the listener sequence in the required order. The dispatcher merely preserves it.

An empty listener sequence produces `EventStatus::NoSubscribers` and a delivered count of zero. It is a normal outcome, not an exceptional condition.

## 6. Result semantics

The result must preserve the distinction between a successful callback and an attempted callback.

| Outcome | Required status | Delivered count |
|---|---|---:|
| No listeners supplied | `NoSubscribers` | 0 |
| Every listener returns normally and at least one listener ran | `Delivered` | Number of normal returns |
| One or more listeners throw, whether or not others succeed | `ListenerFailed` | Number of normal returns |

A listener that throws is not counted as delivered. A listener that returns normally is counted once, even if another listener fails.

A `ListenerFailed` result with a non-zero delivered count represents partial fan-out: some callbacks completed and at least one callback failed. It must not be reported as complete success. Callers must not interpret a non-zero delivered count as proof that every listener succeeded.

The dispatcher reports only the local callback invocation outcome. It does not claim that a consumer committed a transaction, persisted data, completed an asynchronous operation, or performed an external side effect successfully.

### 6.1 Exception diagnostics

Both standard and non-standard exceptions must be contained at the listener boundary. The dispatcher must not allow an exception from one listener to escape and prevent later listeners from being attempted.

For a standard exception, its diagnostic text may be used as the primary failure message, subject to the repository's diagnostic redaction and size policies. For a non-standard exception, the result must contain a stable, non-sensitive fallback message.

When multiple listeners fail, the aggregate message must be deterministic and must not erase the existence of earlier failures. A stable primary failure (the first failure in dispatch order) is preferable to a last-writer-wins message. If richer multi-failure reporting is later required, it belongs in a bounded diagnostic structure that preserves the existing `EventResult` compatibility contract.

Exceptions must never be used as a hidden retry signal. Retrying a callback can repeat external side effects and is the responsibility of an explicitly configured delivery/retry policy at the owning orchestration layer.

## 7. Listener and event lifetime

The event and listener collection are non-owning inputs.

- The event must remain alive and unchanged for the complete synchronous call.
- The listener collection and its callable objects must remain alive for the complete synchronous call.
- A listener must not retain the supplied event reference beyond its invocation unless it independently copies or safely owns the required data.
- The dispatcher must not store a listener, event pointer, reference, or callable after returning.
- The dispatcher must not detach work or arrange a callback to run after the call returns.

The dispatcher cannot make references captured inside user callbacks safe. The caller and callback author remain responsible for the lifetime of captured objects.

## 8. Threading and reentrancy

The dispatcher owns no mutable instance state. Its dispatch operation is therefore intended to be reentrant: a callback may initiate another independent dispatch, subject to the behavior of the callbacks and their captured state.

The dispatcher invokes callbacks on the calling thread. It creates no threads, acquires no global lock, waits on no worker, and provides no cross-thread ordering guarantee.

Concurrent calls on the same dispatcher object are valid only insofar as the event objects, listener collections, callable targets, and all callback-captured state are safe for the corresponding concurrent access. The dispatcher does not serialize calls or make arbitrary user callbacks thread-safe.

A callback may block. The dispatcher does not impose a timeout and cannot safely terminate a blocked callback. Time budgets, cancellation, worker isolation, admission limits, and shutdown coordination belong to EventBus delivery orchestration and its configured execution facilities.

## 9. Failure isolation and safety boundaries

The exception boundary is per listener, not around the entire fan-out. The dispatcher must continue after a callback failure, while retaining an aggregate failure status.

The dispatcher must not:

- swallow a failure and return `Delivered`;
- count a throwing listener as delivered;
- stop at the first exception unless a separate, explicitly designed fail-fast API is introduced;
- retry a listener implicitly;
- invoke a listener more than once during one dispatch attempt;
- alter the event between listener invocations;
- expose exception text as trusted or sanitized data;
- treat callback completion as proof of a durable business effect.

The dispatcher is not an authorization boundary. It must not be called with recipients that have not already passed the applicable EventBus security and routing decisions. It must not receive untrusted serialized bytes and attempt to interpret them as a typed event.

## 10. Explicit non-responsibilities

The following capabilities belong to other EventBus components and must not be added to this class merely because they occur near callback invocation:

| Concern | Owning component or boundary |
|---|---|
| Publish API and public bus lifecycle | `EventBus` / `EventBusCore` |
| Subscription registration, removal, pause, and idle waiting | Subscription API and `SubscriptionRegistry` |
| Recipient selection and route policy | `EventRouter` |
| Event context and metadata validation | `EventContext` and publication pipeline |
| Schema registration, validation, and compatibility | `EventSchemaRegistry` |
| Authentication and authorization | Event security/access-controller boundary |
| Middleware ordering and execution | `EventMiddlewarePipeline` |
| Async queue admission and worker execution | `EventQueue` and `DispatchEngine` |
| In-flight limits, quotas, and subscription lifetime | `SubscriptionRegistry` and EventBus orchestration |
| Retry and delayed redelivery | `EventRetryPolicy`, `EventRetryScheduler`, and delivery orchestration |
| Durable journal, checkpoint, outbox, and recovery | Their respective persistence components |
| Distributed transport, acknowledgement, and peer state | `Distributed` components |
| Metrics, history, tracing, and audit | EventBus diagnostics/observability components |

This separation prevents a small synchronous helper from becoming a second EventBus implementation or a competing owner of policy and lifecycle.

## 11. Complexity and performance expectations

For `N` supplied listeners, the dispatch algorithm must perform exactly one ordered traversal and at most one invocation attempt per listener. Its dispatcher-owned time complexity is O(N), excluding callback execution time. Its dispatcher-owned auxiliary storage should remain O(1), excluding any bounded diagnostic representation explicitly adopted for multi-failure reporting.

The dispatcher must not allocate per-listener scheduling objects, create worker threads, copy the event payload, or build a second listener registry. Performance claims must be measured using representative callback counts and callback costs; the helper's loop overhead must not be confused with end-to-end EventBus latency.

## 12. Usage example

The dispatcher is appropriate when the caller already owns a valid, ordered set of callbacks and specifically needs synchronous fan-out:

```cpp
#include <GPlatform/Events/EventDispatcher.hpp>

#include <functional>
#include <vector>

struct AssetImported {
    int assetCount = 0;
};

using namespace GPlatform::Events;

void NotifySelectedListeners(const AssetImported& event)
{
    std::vector<std::function<void(const AssetImported&)>> listeners;
    listeners.emplace_back([](const AssetImported& value) {
        // Observe the event without modifying it.
        (void)value.assetCount;
    });
    listeners.emplace_back([](const AssetImported& value) {
        // A separate listener observes the same event value.
        (void)value.assetCount;
    });

    const EventDispatcher dispatcher;
    const EventResult result = dispatcher.Dispatch(event, listeners);

    if (result.status == EventStatus::ListenerFailed) {
        // Handle or report partial fan-out; do not treat it as full success.
    }
}
```

This example demonstrates only the dispatch primitive. A production EventBus publication path must continue to use the EventBus-owned validation, routing, authorization, subscription, lifecycle, and delivery contracts.

## 13. Verification and acceptance criteria

The behavior of this header should be covered by focused tests at the EventBus owner. The tests should verify observable contract guarantees rather than private implementation details.

### Functional behavior

- Empty listener collection returns `NoSubscribers` with zero deliveries.
- One successful listener returns `Delivered` with one delivery.
- Multiple successful listeners are invoked exactly once and in input order.
- A standard exception is contained, reported as `ListenerFailed`, and does not prevent later listeners from running.
- A non-standard exception is contained and reported with a stable fallback diagnostic.
- Mixed success and failure returns `ListenerFailed` with the exact count of callbacks that returned normally.
- Multiple failures preserve deterministic diagnostic behavior.
- The event observed by each listener is the same object and remains unchanged by the dispatcher.

### Lifetime and execution behavior

- The dispatcher does not retain callbacks or event references after returning.
- Dispatch occurs synchronously on the calling thread.
- A nested dispatch completes without corrupting the outer dispatch state.
- Independent concurrent calls do not share mutable dispatcher state.
- Tests use thread-safe callback state when exercising concurrent invocation.
- A callback that blocks demonstrates that dispatch remains synchronous; no test should imply that this helper provides cancellation or a timeout.

### Integration and compatibility

- The header remains consumable through its direct include and through `Events.hpp`.
- It continues to use the shared `EventResult` / `EventStatus` contract.
- It introduces no duplicate event, subscription, routing, security, or lifecycle types.
- It remains compatible with the EventBus C++20 public target and existing include/install layout.
- The full EventBus suite, concurrency profile, and applicable sanitizer profiles should be run by the repository owner when implementation changes are made. Documentation-only changes must not be represented as proof that those tests were executed.

## 14. API evolution rules

Any change to the public signature or result semantics must be reviewed as a public API change.

- Preserve source compatibility unless an explicitly approved breaking change is being made.
- Do not change the meaning of `delivered` from successful callback returns to attempted callbacks or accepted work.
- Do not make synchronous dispatch asynchronous under the same method name.
- Do not silently change listener ordering or exception continuation behavior.
- Do not add hidden retries, routing, authorization, or persistence.
- If a separate fail-fast, parallel, cancellable, or asynchronous dispatcher is needed, give it an explicit contract and keep it distinct from this synchronous helper.
- Update focused tests, the EventBus system documentation, and this per-header contract together.

## 15. Definition of done

The header fulfills its intended role when a caller can rely on all of the following without inspecting its implementation:

1. The supplied listeners are invoked synchronously, once each, in supplied order.
2. Every listener observes the same read-only event object.
3. One listener failure does not suppress attempts to invoke later listeners.
4. The result accurately distinguishes no listeners, complete success, and partial/failed fan-out.
5. The delivered count means successful callback completion only.
6. No hidden ownership, scheduling, retry, routing, persistence, or security policy is introduced.
7. The public contract is tested and remains aligned with the EventBus architecture.

