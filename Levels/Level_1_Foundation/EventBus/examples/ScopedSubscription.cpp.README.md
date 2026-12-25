# ScopedSubscription.cpp — Scoped Event Subscription Example

## 1. Purpose

`ScopedSubscription.cpp` is the smallest executable demonstration of deterministic, scope-bound subscription ownership in the GPlatform EventBus.

The example teaches one central rule:

> A subscription is active only while its owning `EventSubscription` handle remains alive and has not been explicitly reset.

It demonstrates the complete lifetime transition:

1. Construct an `EventBus`.
2. Create a subscription inside a nested C++ scope.
3. Publish an event while the subscription is active and observe its callback.
4. Leave the scope, causing the subscription handle's destructor to unsubscribe automatically.
5. Publish again and verify that the bus reports `EventStatus::NoSubscribers`.

The file is an instructional executable, not a production event-processing service, benchmark, test-suite replacement, or demonstration of durable/distributed delivery.

## 2. Architectural ownership and boundaries

The example uses the public API exposed by:

- `GPlatform::Events::EventBus`, included through `<GPlatform/Events/Events.hpp>`.
- `GPlatform::Events::EventSubscription`, returned by `EventBus::Subscribe<T>()`.
- `GPlatform::Events::EventResult` and `EventStatus`, used to inspect the outcome of publication.

The public `EventBus` facade delegates implementation to the internal `Detail::EventBusCore`. Subscription registration and slot bookkeeping are owned internally by `Detail::SubscriptionRegistry`; the example must not reach into those implementation details.

The ownership relationship is:

- The bus owns the registry and the registered callback slot.
- The returned move-only `EventSubscription` is the caller's lifetime-control handle.
- The handle's destruction or `Reset()` deactivates its registration.
- The handle does not own the bus and does not transfer ownership of application objects captured by the callback.
- The callback and any objects it captures remain the application's responsibility.

The example must remain on the public `GPlatform::Events` API. It must not depend on internal headers under `detail/`, registry slot types, mutexes, worker internals, or implementation-specific storage.

## 3. Event model

The demonstration event is a small value type:

```cpp
struct SelectionChanged {
    int entity = 0;
};
```

It represents a notification that the selected entity has changed. Its integer field keeps the example focused on subscription lifetime rather than serialization, schema registration, routing metadata, persistence, or domain-specific payload design.

For this local in-process example, the event type should remain:

- A simple value type that can be passed to `Publish`.
- Independent of editor UI objects and engine subsystem ownership.
- Small enough that readers can focus on the callback and subscription handle.
- Free of pointers or references whose lifetime is shorter than the callback's use.

A real application event may require a stable schema, validation, classification, source metadata, routing policy, and authorization. Those concerns belong to the EventBus contracts and the application integration, not to this minimal lifetime example.

## 4. Required behavior

### 4.1 Registration

The example registers exactly one listener for `SelectionChanged` by calling:

```cpp
auto scoped = bus.Subscribe<SelectionChanged>(
    [](const SelectionChanged& event) {
        std::cout << event.entity << '\\n';
    });
```

The returned `EventSubscription` must be stored in a named local variable. Discarding the return value immediately would destroy the temporary handle at the end of the full expression and immediately deactivate the subscription.

The callback accepts the event as a const reference and does not mutate the published event. The example's output is deliberately simple and deterministic.

### 4.2 Publication while active

While the nested scope is still open, publishing `SelectionChanged{7}` must invoke the active listener once. The callback prints the entity value.

The first publication should be checked where useful for the expected successful delivery result. The example must not silently treat a rejected, stopped, invalid, or otherwise failed publication as proof that scoped unsubscription works.

### 4.3 Automatic unsubscription

The subscription is deliberately declared inside a nested block:

```cpp
{
    auto scoped = bus.Subscribe<SelectionChanged>(/* callback */);
    (void)bus.Publish(SelectionChanged{7});
} // scoped is destroyed here
```

When control leaves this block, the destructor of `EventSubscription` calls its non-blocking reset operation. The registration is deactivated without requiring a separate manual cleanup statement.

This is the defining behavior of this example. The scope boundary is part of the demonstration and must not be removed or replaced with a subscription handle whose lifetime extends to the end of `main`.

### 4.4 Publication after the scope

After the nested block has ended, publishing `SelectionChanged{8}` must not invoke the former callback. With no other matching listeners and assuming publication passes the bus's routing and validation policies, the result must be `EventStatus::NoSubscribers`.

The example's exit code should be zero only when that expected status is observed. Any other result must produce a non-zero exit code so the executable can be used as a meaningful smoke check.

The post-scope publication is essential: without it, the example would show registration but would not prove automatic unsubscription.

## 5. Subscription lifecycle contract

`EventSubscription` is a move-only RAII handle. Its relevant public operations have distinct meanings:

| Operation | Contract |
|---|---|
| Destructor | Calls `Reset()`; the handle releases its active registration. |
| `Reset()` | Deactivates the subscription and is safe to call repeatedly. It does not wait for an already-admitted callback to finish. |
| `ResetAndWait(timeout)` | Deactivates first, then waits for in-flight and queued admission activity covered by the subscription's idle condition. Returns false on timeout or a prohibited self-wait. |
| `WaitForIdle(timeout)` | Waits without deactivating the subscription. |
| `Pause()` | Temporarily prevents new callback admission while retaining the subscription. |
| `Resume()` | Re-enables admission for an active paused subscription. |
| `IsActive()` | Reports the handle's active state. |
| Move construction/assignment | Transfers the registration handle; the moved-from handle becomes inactive. |

The example intentionally demonstrates only destructor-driven reset. It should not grow into a catalogue of every lifecycle operation; those behaviors belong in focused lifecycle tests and dedicated documentation.

### Important concurrency distinction

Automatic scope exit guarantees deactivation, not synchronous completion of arbitrary user callback code that was already admitted by a concurrent publication.

If an application must ensure that no callback is still executing before destroying an object captured by that callback, it must use an explicit synchronization strategy such as `ResetAndWait()` with an appropriate timeout, and handle a timeout or self-wait failure. A plain destructor or `Reset()` is not a callback-join operation.

The lifecycle tests in `tests/EventSubscriptionLifecycleTests.cpp` define and exercise these distinctions, including move semantics, repeated reset, pause/resume, in-flight callback behavior, bounded waiting, and protection against waiting on the current callback itself.

## 6. Callback capture and object lifetime safety

The callback in this example captures no external object. This is intentional: it keeps the lifetime lesson unambiguous.

When adapting the pattern:

- Prefer value captures for small immutable state.
- Use `std::shared_ptr` only when shared ownership is genuinely required.
- Use `std::weak_ptr` when a callback must observe an object without extending its lifetime; lock it and handle expiration.
- Do not capture a raw pointer or reference to a stack object that may be destroyed while a callback is still in flight.
- If callback completion must precede owner destruction, deactivate and wait before destroying the captured object's state.
- Do not assume that destroying the subscription handle cancels a callback that has already begun.

The EventBus owns registration mechanics; it cannot infer or repair unsafe lifetimes in application-provided captures.

## 7. Synchronous publication and scope ordering

The example uses `EventBus::Publish`, not `PublishAsync`.

This keeps the basic demonstration easy to follow: publication is performed on the calling thread and the callback is dispatched as part of that publication path. The code does not need a worker-thread wait, promise, polling loop, or shutdown drain to demonstrate the scope boundary.

The nested block must end before the second publication. Reordering these operations would invalidate the example's teaching objective.

Asynchronous publication has a different execution model: work may be accepted into the queue before the callback runs, and the EventBus snapshots matching subscription slots for queued delivery. Applications must understand the documented asynchronous admission and shutdown semantics rather than extrapolating synchronous timing from this example.

## 8. Error handling and observable result

The program should remain a small executable with a meaningful process exit status:

- Return success only when the post-scope publication reports `NoSubscribers`.
- Return failure for any unexpected publication result.
- Do not swallow exceptions from subscription construction or other API misuse merely to force a successful exit.
- Do not report successful delivery based only on printed output; inspect the `EventResult` where the scenario requires it.

The result status is the contract being demonstrated. Console output is explanatory evidence for a human reader, not the program's correctness oracle.

## 9. Build integration

The example is registered by `examples/CMakeLists.txt` as the executable target:

```cmake
add_executable(EventsScopedSubscription ScopedSubscription.cpp)
target_link_libraries(EventsScopedSubscription PRIVATE GPlatform::Events)
```

The EventBus module exposes examples behind the opt-in CMake option:

```text
GPLATFORM_EVENTS_BUILD_EXAMPLES
```

That option defaults to `OFF`. To build this executable, configure the repository with the examples option enabled, build the `EventsScopedSubscription` target, and run that executable from the selected build configuration.

The EventBus production library is a C++20 target and publicly links its required thread and OpenSSL dependencies. Consumers should use the exported `GPlatform::Events` target rather than manually reconstructing include paths or transitive link dependencies.

This example is not a CTest test by virtue of being an executable. The authoritative lifecycle regression coverage remains in the EventBus test targets.

## 10. Relationship to neighboring examples and tests

The example has a deliberately narrow role in the examples collection:

- `BasicPublishSubscribe.cpp` demonstrates a retained subscription handle and basic publish/subscribe.
- `ScopedSubscription.cpp` demonstrates that lexical scope controls subscription lifetime.
- `AsyncDispatch.cpp` demonstrates queued asynchronous publication and worker delivery.
- `AdvancedEventBus.cpp` demonstrates a configured bus, schema registration, routing context, and asynchronous completion.

The lifecycle regression suite is broader than this example. In particular, `tests/EventSubscriptionLifecycleTests.cpp` is the authoritative place for move-only handle behavior, explicit reset, pause/resume, waiting, in-flight callbacks, re-entrant/self-wait protection, and consumer admission behavior.

Do not duplicate the full test suite in this small example. Its job is to provide a compact, compilable mental model for RAII subscription ownership.

## 11. Non-goals

This file must not imply that a scoped subscription provides any of the following:

- Exactly-once event delivery.
- Durable event storage or replay after process restart.
- Distributed transport, acknowledgements, or outbox guarantees.
- Cancellation of a callback that has already started.
- Automatic ownership of objects captured by the callback.
- A guarantee that every publication reaches a listener regardless of routing, schema, authorization, overload, or bus lifecycle policy.
- Thread safety for arbitrary state accessed by the callback.
- A replacement for explicit shutdown, drain, or synchronization contracts.

These are separate EventBus and application-level concerns.

## 12. Maintenance requirements

Future changes to this example should preserve the following invariants:

1. It must compile against the public installed EventBus headers.
2. It must keep the subscription handle in a visibly bounded lexical scope.
3. It must publish once while the handle is alive.
4. It must publish again after handle destruction.
5. It must verify `EventStatus::NoSubscribers` for the post-scope publication.
6. It must not introduce internal implementation-header dependencies.
7. It must not add unrelated schema, persistence, transport, retry, or threading machinery.
8. It must keep callback captures safe and minimal.
9. Any change to the lifecycle contract must be reflected first in the public API documentation and lifecycle tests, then in this example if its behavior changes.
10. The example must remain small enough that a reader can understand the RAII principle without reading the EventBus implementation.

## 13. Source map

| Path | Responsibility relevant to this example |
|---|---|
| `include/GPlatform/Events/Events.hpp` | Public umbrella header used by the example. |
| `include/GPlatform/Events/EventBus.hpp` | Stable public EventBus facade. |
| `include/GPlatform/Events/EventSubscription.hpp` | Move-only RAII subscription handle and lifecycle operations. |
| `include/GPlatform/Events/EventSubscriptionOptions.hpp` | Subscription filters, identity, and admission/concurrency configuration. |
| `include/GPlatform/Events/detail/EventBusCore.hpp` | Internal subscription registration and publication implementation. |
| `include/GPlatform/Events/detail/SubscriptionRegistry.hpp` | Internal ownership of subscription slots and consumer budgets. |
| `examples/CMakeLists.txt` | Builds the `EventsScopedSubscription` executable. |
| `tests/EventSubscriptionLifecycleTests.cpp` | Regression coverage for subscription lifecycle semantics. |

## 14. Expected reader takeaway

A subscription is not merely a callback registered somewhere in the bus. It is a resource with an explicit lifetime.

Keep the returned `EventSubscription` alive for exactly as long as the listener should remain eligible for new event deliveries. Letting the handle leave scope performs automatic deactivation. When already-running callbacks must also be finished before dependent state is destroyed, use the explicit wait contract rather than assuming that scope exit joins callback execution.
