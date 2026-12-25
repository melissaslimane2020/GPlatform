# AdvancedEventBus.hpp — Public Contract and Architecture

> **Document type:** Normative, file-specific API contract  
> **Canonical header:** `include/GPlatform/Events/AdvancedEventBus.hpp`  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Public namespace:** `GPlatform::Events`  
> **Language baseline:** C++20  
> **Intended role:** Source-compatible naming facade for the canonical EventBus

## 1. Purpose and interpretation

This document defines what the public header `AdvancedEventBus.hpp` is expected to guarantee to its consumers. It describes the intended contract, not a promise that the name `AdvancedEventBus` denotes a second event engine or an independently implemented feature set.

The header's architectural purpose is deliberately narrow: provide the `AdvancedEventBus` spelling as a type alias for the canonical `EventBus`. It must not introduce another implementation, object state, scheduler, worker pool, subscription registry, queue, persistence layer, transport, or lifecycle.

The name is a compatibility and discoverability convenience. It is not a runtime mode, a stronger delivery guarantee, or a separate tier of service.

## 2. Normative public declaration

The public contract is equivalent to:

```cpp
#pragma once

#include "EventBus.hpp"

namespace GPlatform::Events
{
    using AdvancedEventBus = EventBus;
}
```

The declaration must preserve all of the following:

- The public namespace is exactly `GPlatform::Events`.
- `AdvancedEventBus` is a direct alias of `GPlatform::Events::EventBus`.
- The canonical implementation remains `EventBus`; no second class is defined.
- The header remains self-contained for its documented public include path.
- The alias adds no data members, methods, constructors, overloads, virtual dispatch, or policy.
- The alias does not own or extend the lifetime of the underlying bus.
- The alias does not change ABI, object layout, exception behavior, threading semantics, or delivery semantics of `EventBus`.

The type-identity requirement is testable:

```cpp
#include <GPlatform/Events/AdvancedEventBus.hpp>
#include <GPlatform/Events/EventBus.hpp>

#include <type_traits>

static_assert(std::is_same_v<
    GPlatform::Events::AdvancedEventBus,
    GPlatform::Events::EventBus>);
```

Replacing the alias with inheritance, composition, a wrapper, a proxy, or a second concrete class would violate this contract.

## 3. Ownership and source of truth

The sole owner of the event system is:

`Levels/Level_1_Foundation/EventBus/`

The public facade is:

`include/GPlatform/Events/EventBus.hpp`

The facade derives its implementation from the internal `Detail::EventBusCore` implementation. `AdvancedEventBus.hpp` must depend on the public facade, not on the internal implementation header.

| Concern | Canonical owner | Responsibility of AdvancedEventBus.hpp |
|---|---|---|
| Public bus type and behavior | `GPlatform::Events::EventBus` | Alias only |
| Core coordination and state | `detail/EventBusCore.hpp` | None |
| Subscription registry and consumer budgets | EventBus internal subscription components | None |
| Queue, dispatch workers and draining | EventBus dispatch components | None |
| Subscription handle lifetime | `EventSubscription` | Exposes the same type through inherited API usage |
| Subscription policy | `EventSubscriptionOptions` | None |
| Event context and identity | `EventContext`, `EventId` | None |
| Schema validation and compatibility | `EventSchemaRegistry` | None |
| Routing and authorization | `EventRouter`, `EventSecurity` | None |
| Middleware | `EventMiddlewarePipeline` | None |
| History, metrics and diagnostics | EventBus history/metrics components | None |
| Durable storage and replay | Journal, Outbox, Checkpoint and recovery components | None |
| Distributed transport and security | EventBus Distributed components | None |
| Build, package and installation | EventBus `CMakeLists.txt` | No independent build target |

A consumer using the alias is using the same bus implementation and the same owning system. There must never be parallel state or duplicated policy behind the two names.

## 4. Public include and dependency contract

The supported include is:

```cpp
#include <GPlatform/Events/AdvancedEventBus.hpp>
```

The canonical spelling for new code is:

```cpp
#include <GPlatform/Events/EventBus.hpp>
```

Both names resolve to the same C++ type. New code should generally prefer `EventBus`; `AdvancedEventBus` should be retained only where the more explicit spelling improves readability or where source compatibility requires it.

The header must:

- Include the canonical public `EventBus.hpp`.
- Avoid direct inclusion of `detail/EventBusCore.hpp` and other implementation-only headers.
- Avoid platform headers, operating-system APIs, network headers, storage headers, and third-party headers.
- Avoid defining CMake targets, compile definitions, package configuration, or link dependencies.
- Remain installable with the EventBus public include tree.
- Work for both build-tree consumers and installed-package consumers.

The owning EventBus target is C++20 and exports the public include directory. The system-level build currently links its implementation to Threads and OpenSSL Crypto, with the Windows socket library added on Windows. Those are dependencies of the EventBus target, not dependencies to be re-declared by this alias header.

A consumer should link the exported EventBus target, normally `GPlatform::Events`, rather than attempting to link a fictitious `AdvancedEventBus` library:

```cmake
find_package(GPlatformEvents CONFIG REQUIRED)

target_link_libraries(MyTarget
    PRIVATE
        GPlatform::Events
)
```

There must be no separate `AdvancedEventBus` binary, package, export set, or runtime service.

## 5. Inherited API surface

Because the alias is type-identical, every public member and template operation exposed by `EventBus` is available through `AdvancedEventBus` without forwarding wrappers.

The API surface is owned by `EventBus.hpp` and its documented public dependencies. Relevant operation families include:

| API family | Representative operation | Contract source |
|---|---|---|
| Construction | `AdvancedEventBus bus(config)` | `EventBusConfig` and `EventBus` |
| Subscription | `Subscribe<T>(callback, options)` | `EventSubscription`, `EventSubscriptionOptions` |
| Filtered subscription | `SubscribeFiltered<T>(predicate, callback, options)` | EventBus subscription contract |
| Transactional consumption | `SubscribeTransactional<T>(consumer, options)` | `TransactionalEventConsumer<T>` |
| Checkpointed consumption | `SubscribeCheckpointed<T>(consumerId, store, callback, options)` | `EventCheckpointStore` |
| Synchronous publication | `Publish<T>(event, context, principal)` | `EventResult` |
| Asynchronous publication | `PublishAsync<T>(event, context, completion, principal)` | `EventResult` and queue policy |
| Durable publication | `PublishDurable<T>(...)` | `EventOutbox` and serializer contract |
| Distributed publication/receive | Distributed EventBus operations | Distributed protocol and security contracts |
| Inspection | `Snapshot()`, `Metrics()`, `History(filter)` | Snapshot, metrics and history contracts |
| Extension points | `Router()`, `Schemas()`, `Middleware()` | Respective public subsystem contracts |
| Shutdown | `Shutdown()`, `ShutdownFor()`, `ShutdownForStatus()` | EventBus lifecycle contract |

This table is an orientation aid, not an independent or exhaustive API specification. The actual declarations and detailed semantics in the canonical public headers remain authoritative. The alias must not selectively hide, rename, reinterpret, or wrap any operation.

## 6. Publication semantics remain unchanged

The alias must preserve the distinction between publication acceptance and consumer delivery.

### 6.1 Synchronous publication

A synchronous `Publish<T>()` executes the canonical EventBus dispatch path and returns its `EventResult`. The result communicates the outcome according to the EventBus status model, including validation, routing, authorization, middleware, listener and delivery outcomes.

A successful return must not be reinterpreted by the alias or converted into a different status.

### 6.2 Asynchronous publication

`PublishAsync<T>()` submits work to the EventBus asynchronous queue. An `AcceptedQueued` result means that the queue accepted the publication; it does not mean that all subscribers have completed successfully.

The completion callback reports the eventual dispatch result. Queue capacity, overflow behavior, enqueue timeout, consumer admission limits and worker count remain controlled by the canonical configuration and subscription policies.

### 6.3 Durable and distributed publication

Durable publication and distributed transport are explicit EventBus capabilities with their own serializers, schemas, persistence stores, authorization rules, acknowledgement protocols and failure states.

The word `Advanced` in the alias name does not automatically enable any of them. Their use requires the appropriate public API, configuration, storage, security provider and operational setup.

The alias must never claim exactly-once effects merely because a durable or distributed method is used. Delivery and side-effect guarantees remain those explicitly defined by the relevant Outbox, checkpoint, acknowledgement and consumer transaction contracts.

## 7. Subscription and callback lifetime

An `AdvancedEventBus` subscription is an ordinary `EventSubscription` owned by the canonical EventBus implementation.

The expected usage pattern is:

```cpp
#include <GPlatform/Events/AdvancedEventBus.hpp>

#include <cassert>

struct AssetImported
{
    unsigned long long assetId = 0;
};

int main()
{
    GPlatform::Events::AdvancedEventBus bus;

    unsigned long long observed = 0;

    auto subscription = bus.Subscribe<AssetImported>(
        [&](const AssetImported& event)
        {
            observed = event.assetId;
        });

    const auto result = bus.Publish(AssetImported{42});

    assert(result.status == GPlatform::Events::EventStatus::Delivered);
    assert(observed == 42);

    subscription.Reset();
    bus.Shutdown();
}
```

The subscription handle is move-only. Its destruction or `Reset()` deactivates the subscription. The handle must be retained for as long as delivery is desired.

The inherited subscription contract also includes pause/resume and idle-wait operations where supported by `EventSubscription`. In particular:

- `Reset()` closes admission for future callback work; it does not imply that a callback already admitted has been forcibly terminated.
- `WaitForIdle(timeout)` waits for already-admitted and queued work to become idle, subject to its timeout and re-entrancy restrictions.
- `ResetAndWait(timeout)` deactivates first and then waits for idle completion.
- A callback must not destroy resources that are still being accessed by another admitted callback without appropriate synchronization.
- A subscription handle must not outlive external objects captured by its callback unless those objects have independent safe ownership.

The alias adds no stronger cancellation, joining, callback lifetime, or ownership guarantee.

## 8. Threading, ordering and re-entrancy

All concurrency behavior comes from EventBus. The alias adds no locks and creates no worker threads.

The EventBus contract must remain the sole source of truth for:

- Concurrent publishers and subscription changes.
- Callback execution and per-consumer in-flight limits.
- Queue admission and backpressure.
- Callback ordering and priority ordering.
- Asynchronous completion callback execution.
- Shutdown while callbacks are running.
- Re-entrant publication and shutdown calls from callbacks.
- Timeout and retry behavior during draining.

Consumers must not infer a global ordering guarantee from priority or from the alias name. Ordering is bounded by the actual EventBus dispatch policy and the configured execution model. Parallel execution can allow independent callbacks to overlap.

Callbacks are application code. They should be bounded, avoid unbounded blocking, and synchronize any shared mutable state they access. A callback should not assume that it runs on the publisher's calling thread unless the selected EventBus operation explicitly guarantees that behavior.

## 9. Lifecycle and shutdown contract

Constructing the alias constructs the canonical EventBus object. It enters the same lifecycle and starts the same configured dispatch workers as the canonical type.

The alias must preserve the EventBus lifecycle:

```text
Construction / Created
        |
        v
      Running
        |
        v
     Stopping
        |
        v
      Stopped
```

Shutdown is a terminal operation for that bus instance. The canonical EventBus shutdown contract determines whether queued work is drained or cancelled, how worker threads exit, and how timeouts and re-entrant calls are reported.

Use the bounded shutdown API when the caller needs an explicit deadline and result:

```cpp
const auto status = bus.ShutdownForStatus(
    std::chrono::seconds{5},
    true);
```

A timeout is not proof that all callbacks have stopped. If shutdown reports a timeout, the owner must preserve the lifetime of resources still reachable by in-flight callbacks and follow the EventBus recovery/shutdown contract.

The alias must not introduce a second destructor policy, implicit global shutdown, singleton lifetime, detached worker, or hidden background service.

## 10. Configuration, validation and security

The alias accepts the same `EventBusConfig` as `EventBus`. Configuration validation and constructor failure behavior are unchanged.

The configuration and related public contracts govern:

- Queue capacity and overflow policy.
- Worker count and enqueue timeout.
- Schema validation and registered-schema requirements.
- Source identity requirements.
- Producer/subscriber authentication requirements.
- Access-controller integration.
- Persistent route-policy bootstrap.
- History capacity and audit integration.

Sensitive and restricted events must continue to follow the canonical schema, classification, route policy, authentication and authorization requirements. A different type spelling is never a trust boundary and must not bypass security checks.

The alias must not introduce permissive defaults, bypass authorization, weaken schema validation, or silently downgrade a failed security or persistence prerequisite.

## 11. Errors and exception behavior

The alias must preserve the canonical EventBus error model exactly.

- It must not swallow exceptions that the canonical constructor or API is specified to propagate.
- It must not translate an `EventResult` status into a different status.
- It must not convert validation, queue, authorization, storage, transport or listener failures into success.
- It must not add hidden retries or duplicate callback execution.
- It must not log and suppress a failure in place of returning the canonical result.
- It must not invent a second error type or error-code namespace.

Callers should inspect the returned `EventResult` and, for bounded shutdown, the `EventShutdownStatus`. The relevant public result/status declarations are authoritative.

## 12. Performance and resource behavior

A type alias has no runtime dispatch or storage cost of its own. Using `AdvancedEventBus` instead of `EventBus` must not create an additional allocation, wrapper object, virtual call, queue, lock, or worker.

All runtime resource budgets remain owned by EventBus configuration and its internal components. The alias must not:

- Duplicate event payloads or contexts.
- Create another subscription registry.
- Copy the queue or worker state.
- Add a second routing pass.
- Add a second middleware pipeline.
- Add a new history or metrics store.
- Change the number of workers.
- Alter backpressure or retention policy.

Performance claims must be measured against the canonical EventBus benchmark targets and workload definitions. The alias itself should be performance-neutral by construction.

## 13. Non-goals and prohibited interpretations

The following interpretations are explicitly invalid:

1. `AdvancedEventBus` is not a second EventBus implementation.
2. It is not an inheritance-based extension point.
3. It is not a separate asynchronous bus.
4. It is not a distributed-only bus.
5. It is not a durable-only bus.
6. It does not imply stronger delivery guarantees.
7. It does not own a separate configuration type.
8. It does not provide a second subscription-handle type.
9. It does not own an independent lifecycle or shutdown sequence.
10. It does not bypass EventBus schema, routing, security, audit or queue policy.
11. It does not create a separate CMake target or installable library.
12. It must not become a dumping ground for future advanced features.

If a future requirement needs genuinely different behavior, that behavior must first be designed as an explicit EventBus-owned public contract, with clear ownership, compatibility, tests and documentation. It must not be smuggled into this alias.

## 14. Compatibility and evolution policy

The alias is a public source-compatibility surface. Changes must be conservative.

Permitted changes are limited to those that preserve type identity and the public include contract, such as formatting or comments. Any change to the target type, namespace, include dependency or public header location requires an explicit compatibility review.

Before removing the alias, the owning system must establish all of the following:

- No supported consumer still requires the `AdvancedEventBus` spelling.
- All in-repository references and documented examples have been migrated.
- The removal is scheduled for an explicit compatibility-breaking release.
- Migration guidance names `GPlatform::Events::EventBus` as the replacement.
- The public include/install surface is updated and verified.
- The owning EventBus documentation and compatibility tests are updated together.

Until that decision is made, the alias should remain a thin, deterministic and behavior-neutral facade.

## 15. Verification requirements

The file-specific verification suite should prove the alias contract, not retest the entire EventBus implementation through a second artificial path.

### Compile-time contract tests

At minimum, compile-time assertions should verify:

- `AdvancedEventBus` and `EventBus` are the same type.
- The alias is constructible with `EventBusConfig`.
- Copy construction and copy assignment remain unavailable, matching EventBus.
- The public header compiles when included on its own.
- The alias works with the installed public include tree.

### Runtime compatibility tests

A small compatibility test should:

1. Include only `<GPlatform/Events/AdvancedEventBus.hpp>` for the alias.
2. Construct an alias instance.
3. Subscribe to a typed event.
4. Publish the event and verify the canonical result and callback observation.
5. Reset the subscription.
6. Shut down the bus.
7. Verify the stopped snapshot state.

### Owner-level regression coverage

The broader EventBus suite remains responsible for the underlying behavior. Relevant owner-level coverage includes:

- Subscription lifecycle, move, reset, pause/resume and idle waiting.
- Concurrent publication and subscription churn.
- Queue saturation and consumer admission limits.
- Synchronous and asynchronous delivery.
- Callback failure and middleware failure.
- Shutdown draining, timeout and re-entrancy.
- Schema validation, routing and authorization.
- Durable and distributed delivery contracts.

Do not duplicate the full EventBus suite under an `AdvancedEventBus` test prefix. The alias must be proven equivalent, while the owning implementation is tested once through its canonical contract.

### Build and package verification

The owner should verify:

- The EventBus library builds with C++20.
- The header is installed under `GPlatform/Events`.
- A downstream consumer can include the header and link `GPlatform::Events`.
- No separate AdvancedEventBus library or target is required.
- No implementation-only include path leaks into the consumer's public requirements.

Sanitizer, stress, fuzz and benchmark profiles belong to the EventBus owner build. They should be selected explicitly and must not be triggered merely by including this header.

## 16. Change checklist

Any proposed modification to `AdvancedEventBus.hpp` must answer yes to all applicable questions:

- [ ] Is the declaration still a direct alias of `GPlatform::Events::EventBus`?
- [ ] Is the canonical public header the only dependency?
- [ ] Is all implementation and state ownership still in EventBus?
- [ ] Are API, lifecycle, threading, error and delivery semantics unchanged?
- [ ] Is there no additional allocation, wrapper, worker, queue or runtime target?
- [ ] Does the standalone public include still compile?
- [ ] Does the compile-time type-identity test pass?
- [ ] Does the consumer compatibility test pass?
- [ ] Are package installation and downstream linking unaffected?
- [ ] Have the EventBus owner README and relevant tests been updated if the contract changed?

A single failed answer requires correction or an explicit architecture decision before merge.

## 17. Related owner references

- `include/GPlatform/Events/EventBus.hpp` — canonical public facade.
- `include/GPlatform/Events/detail/EventBusCore.hpp` — internal orchestration implementation; not a consumer include.
- `include/GPlatform/Events/EventBusConfig.hpp` — bus configuration and validation.
- `include/GPlatform/Events/EventSubscription.hpp` — move-only subscription handle and lifetime operations.
- `include/GPlatform/Events/EventSubscriptionOptions.hpp` — consumer identity, filtering, concurrency and retry options.
- `include/GPlatform/Events/EventBusTypes.hpp` — public state, snapshot and shutdown result types.
- `tests/EventBusFacadeCompatibilityTests.cpp` — canonical facade compatibility test.
- `tests/EventSubscriptionLifecycleTests.cpp` — subscription lifecycle behavior.
- `tests/EventConcurrencyTests.cpp` — concurrent publication and subscription churn.
- `CMakeLists.txt` — owning target, public include installation and optional verification profiles.
- `README.md` — EventBus system-level architecture and operational contract.

---

**Ownership rule:** `AdvancedEventBus.hpp` may name the canonical EventBus, but it must never become another owner of event-bus behavior.
