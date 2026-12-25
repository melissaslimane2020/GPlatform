# EventBus Public Facade — API Contract and Integration Guide

## 1. Document purpose and authority

This document defines the intended public contract of:

`include/GPlatform/Events/EventBus.hpp`

It is written for application developers, system owners, maintainers, integrators, and reviewers who consume the Level 1 Foundation EventBus API.

The public header is deliberately small. It declares the stable `GPlatform::Events::EventBus` type and exposes the implementation-owned API by inheriting from `GPlatform::Events::Detail::EventBusCore`. It is not the event dispatcher, queue, subscription registry, persistence engine, transport, or lifecycle implementation.

The source declaration is authoritative for the exact C++ signatures. This document explains the intended public semantics and integration boundaries; it must be updated whenever those declarations or their observable behavior change.

**Important distinction:** this file documents the public facade and the contract visible through it. It does not claim that every optional capability is enabled merely because the facade exposes an operation.

## 2. Public identity

| Property | Contract |
|---|---|
| Public header | `<GPlatform/Events/EventBus.hpp>` |
| Namespace | `GPlatform::Events` |
| Public type | `GPlatform::Events::EventBus` |
| Type kind | `final` concrete class |
| Implementation base | `GPlatform::Events::Detail::EventBusCore` |
| Language requirement | C++20 |
| Owning system | Level 1 Foundation / EventBus |
| CMake target | `GPlatform::Events` (also exported as `GPlatform::Level1::EventBus`) |
| Compatibility name | `AdvancedEventBus` is an alias of `EventBus`, not a separate implementation |

The public facade intentionally contains no duplicate state, forwarding layer, independent worker pool, or second event-bus implementation. Its base class owns the runtime state and behavior.

## 3. Responsibility and non-responsibility

### 3.1 What the facade guarantees

- A stable, namespaced public type for constructing and using the EventBus.
- Access to the public operations implemented by `Detail::EventBusCore`.
- A single authoritative runtime implementation and state owner.
- Compatibility with code that includes the public Events header rather than an internal implementation path.
- A small include boundary that keeps callers away from the `detail/` implementation directory.

### 3.2 What the facade does not own

The facade does not independently implement or own:

- event identity, payload, context, schema, or serialization;
- subscription storage, callback admission, filtering, or subscription lifetime;
- synchronous dispatch or asynchronous queue execution;
- worker-thread creation, retry scheduling, or shutdown coordination;
- middleware execution, route policy, access control, or audit persistence;
- event history, metrics, checkpoints, dead-letter storage, or outbox journals;
- distributed transport, cryptographic security, peer state, or acknowledgement handling.

Those responsibilities are implemented by the EventBus core and its collaborating public/internal components. Do not add parallel state or duplicate behavior to this facade.

## 4. Include and link contract

### 4.1 Header inclusion

Use the stable public include path:

```cpp
#include <GPlatform/Events/EventBus.hpp>
```

Do not include `detail/EventBusCore.hpp` from application or cross-level code. The `detail/` directory is an implementation boundary and is not a supported downstream extension point.

### 4.2 CMake consumption

For an installed package:

```cmake
find_package(GPlatformEvents CONFIG REQUIRED)

target_link_libraries(MyTarget
    PRIVATE
        GPlatform::Events
)
```

The owning CMake target publishes the EventBus include directory and C++20 requirement. Its current production link dependencies are `Threads::Threads` and `OpenSSL::Crypto` (OpenSSL 3.0 or newer); Windows builds additionally link `ws2_32`. Consumers should link the exported target rather than manually reconstructing the dependency list.

The compatibility aliases `GPlatformEvents` and `GPlatform::Level1::EventBus` refer to the same library target. They do not represent additional binaries.

### 4.3 Header-only versus compiled behavior

The facade is a header declaration, but EventBus is not a header-only product. The owning static library compiles its implementation sources and exports the public include tree. A consumer must link the owning EventBus target.

## 5. Construction and configuration

The public constructor is inherited from `Detail::EventBusCore`:

```cpp
GPlatform::Events::EventBus bus;
```

or:

```cpp
GPlatform::Events::EventBusConfig config;
config.workerCount = 2;
config.queue.capacity = 4096;

GPlatform::Events::EventBus bus{config};
```

The configuration contract is defined by `EventBusConfig` and the associated queue policy. Current configuration fields include:

- queue policy and capacity;
- worker count;
- schema-validation switch;
- enqueue timeout;
- bounded in-memory history capacity;
- requirements for event source metadata;
- producer/subscriber authentication requirements;
- registered-schema requirements;
- persistent route-policy bootstrap requirements;
- optional access controller and audit sink.

Configuration is validated during construction. Invalid configuration causes `std::invalid_argument`; a required persistent route-policy bootstrap that fails or leaves the router unhealthy also prevents construction. Worker creation is part of initialization. If worker creation fails part-way through, already-created workers are stopped and joined before the exception is propagated.

The default configuration currently starts one worker, uses schema validation, sets a 250 ms enqueue timeout, and allocates a bounded history capacity of 4096 records. Queue capacity and overflow behavior are defined by `EventQueuePolicy`; do not assume a different default without checking that type's current declaration.

**Construction is an active lifecycle transition:** a successfully constructed bus is already running. There is no separate public `Start()` call on this facade.

## 6. Object ownership, copying, and lifetime

- `EventBus` is non-copyable because it owns a unique logical runtime and its lifecycle.
- Do not copy, assign, or attempt to share the bus by value.
- Keep the bus alive for as long as its subscriptions, callbacks, and in-flight operations are expected to operate.
- Keep callback-captured objects alive until the subscription has been deactivated and any required in-flight work has completed.
- The bus destructor performs shutdown. Explicit shutdown is preferred where the application must observe completion or timeout status.
- A stopped bus is not restartable; construct a new instance for a new runtime lifecycle.

The current facade inherits the core's destructor and non-copyable semantics. The facade must not introduce a custom destructor or hide base lifetime behavior.

## 7. Subscription contract

### 7.1 Basic subscription

The principal subscription operation is:

```cpp
auto subscription = bus.Subscribe<MyEvent>(
    [](const MyEvent& event) {
        // Handle the immutable event value.
    });
```

Callbacks may accept either the event value or the event together with its `EventContext`:

```cpp
auto subscription = bus.Subscribe<MyEvent>(
    [](const MyEvent& event, const EventContext& context) {
        // Inspect event metadata without mutating the published event.
    });
```

The callback receives a const event reference. A consumer must not mutate the event in place or retain a reference beyond the callback unless it makes its own safe copy.

The returned `EventSubscription` is a move-only RAII handle. Keep it alive while the subscription is required. Destroying it or calling `Reset()` deactivates the subscription. It also exposes pause/resume and idle-wait operations; use `ResetAndWait(timeout)` when the caller needs to deactivate and then wait for in-flight callbacks to finish.

A successful subscription registration does not mean a callback has already run. It means the subscription was accepted by the bus, subject to its options, schema and authorization checks.

### 7.2 Filtered subscriptions

`SubscribeFiltered<T>(predicate, callback, options)` registers a typed predicate together with the callback. The predicate is evaluated as part of delivery. Predicates and callbacks must be bounded, thread-safe for the configured execution pattern, and free of assumptions about global ordering unless the subscription options explicitly provide the required serialization.

### 7.3 Subscription options

`EventSubscriptionOptions` controls the subscription's delivery scope and admission behavior. Depending on the selected options, this includes consumer identity, tenant/workspace/project/channel/source scope, principal, schema version, priority, retry policy, maximum in-flight work, asynchronous in-flight quota, pending-delivery limit, admission timeout, slow-callback threshold, and one-shot behavior.

Subscriptions that share a non-empty consumer identity and scope share a consumer budget. Their concurrency and pending-delivery quotas must agree; inconsistent quotas are rejected rather than silently merged.

### 7.4 Transactional and checkpointed consumers

Use `SubscribeTransactional<T>` only with an application-owned `TransactionalEventConsumer<T>` adapter that atomically commits the consumer side effect and its durable cursor. This is the supported way to bind those two application-owned effects into one transaction.

Use `SubscribeCheckpointed<T>` when a consumer needs a persisted progress checkpoint. The callback is serialized for its checkpoint scope, and a non-zero event sequence plus a valid consumer/stream key are required. A callback succeeding followed by checkpoint persistence failing is still a failure that may cause redelivery. A checkpoint alone does not make an arbitrary external side effect exactly-once.

### 7.5 Callback and cancellation rules

- Callbacks can execute on the publishing thread or on EventBus worker threads, depending on the publication path.
- Do not assume all callbacks run on one thread.
- Do not block indefinitely inside a callback.
- Do not call blocking shutdown or wait-for-idle operations reentrantly from the callback whose completion they are waiting for.
- Treat callback exceptions as delivery failures; the bus applies the configured retry policy and reports the resulting outcome.
- Use subscription cancellation and idle-wait APIs rather than destroying callback state while a callback may still be executing.

## 8. Publication contract

### 8.1 Synchronous publication

```cpp
const EventResult result = bus.Publish<MyEvent>(event);
```

The synchronous operation validates context and applicable schema/security/routing policies, then executes the matching delivery path before returning. Its `EventResult` describes the observed dispatch outcome.

Do not interpret a generic truthy result as proof that every downstream business effect was committed. Inspect the status and the documented meaning of the result.

### 8.2 Asynchronous publication

```cpp
const EventResult accepted = bus.PublishAsync<MyEvent>(
    event,
    context,
    [](const EventResult& completed) {
        // Observe the eventual dispatch result.
    });
```

The event is copied/moved into the asynchronous queue and dispatched by the worker pool. An `AcceptedQueued` result means queue admission succeeded; it is not a delivery acknowledgement. The completion callback receives the eventual dispatch result.

Queue saturation, timeout, closure, or consumer admission limits can reject work. The caller must handle these outcomes and must not treat a queued result as proof that listeners completed successfully.

### 8.3 Durable publication

The core exposes durable publication operations that serialize the event and append it to an application-supplied `EventOutbox`. The durable path requires an appropriate serializer and event identity/type/sequence metadata, and applies schema, routing, middleware, and security requirements relevant to the event classification and configuration.

A stored result means the event has been persisted according to the outbox contract. It does not, by itself, mean a consumer has processed the event. Replay and acknowledgement operations are separate steps.

The asynchronous durable variant also uses an `EventDeliveryExecutor` and retry policy. A durable receipt distinguishes persistence from the eventual delivery result.

### 8.4 Distributed publication and receive

The public core surface also includes distributed publish, durable distributed publish, receive, replay, acknowledgement, and quarantine operations. These require the corresponding distributed node, peer/topic identity, proof/security material, serializer, and persistence/checkpoint collaborators.

Transport acceptance is not remote processing acknowledgement. For reliable receive, the implementation requires explicit checkpoint and peer-state collaborators plus consumer and local-peer identities. Do not describe a successful socket send as successful remote business processing.

Distributed operations are opt-in integrations. Constructing a local `EventBus` does not automatically establish peers, open network listeners, configure cryptographic credentials, or activate a distributed topology.

## 9. Result semantics and failure handling

The EventBus uses `EventResult` and `EventStatus` to distinguish materially different outcomes. The public contract must preserve the distinction between:

- delivery completed;
- accepted into an asynchronous queue;
- stored durably but not yet acknowledged as delivered;
- no matching subscribers;
- listener failure;
- consumer overload or admission rejection;
- queue full, timeout, or closed;
- validation or schema incompatibility;
- routing rejection or authorization denial;
- middleware rejection;
- storage or transport failure;
- stopped lifecycle.

The exact enum members are defined by `EventResult.hpp`; callers should switch on the status rather than parse human-readable messages. The message is diagnostic context, not a stable machine-readable protocol.

A partial delivery result is possible when some matching consumer scopes reject admission while other eligible consumers are processed. Consumers must inspect the delivered count and status rather than assume all-or-nothing fan-out.

## 10. Schema, context, routing, and security

### 10.1 Event context

`EventContext` carries event identity and metadata such as event type, source, producer, sequence, schema version, tenant/workspace/project, channel, partition key, idempotency key, correlation/causation identifiers, trace identifiers, timestamps, priority, and data classification.

Populate stable metadata at the producer boundary. Do not use wall-clock timestamps alone as a distributed ordering guarantee.

### 10.2 Schema registry

The bus exposes `Schemas()` to access its `EventSchemaRegistry`. Register stable, versioned event descriptors and validators before relying on schema enforcement. Schema descriptors govern event naming/ownership, compatibility, payload/context budgets, classification, retention, and permitted consumers.

The configuration may require registered schemas. Confidential/restricted event paths require registered schema policy and an access controller; do not bypass these checks to make publication succeed.

### 10.3 Routing

The bus exposes `Router()` for the EventRouter policy surface. Routing decisions can constrain event type, metadata fields, channel and scope. Persistent route-policy deployments must supply a successful bootstrap when configured to require it.

### 10.4 Authorization and audit

When an access controller is configured, producer and subscriber principals are authenticated and authorized for their operations. Configuration can require authenticated producers/subscribers. Sensitive event classifications require the appropriate access-control configuration.

An optional audit sink receives operation outcomes. The implementation redacts selected identity/context fields according to classification before recording. Applications remain responsible for configuring the correct sink, protecting its storage, and defining retention/access controls.

Do not log raw confidential payloads, proofs, credentials, or secret-bearing metadata from callbacks or diagnostics.

## 11. Middleware, history, metrics, and snapshots

The facade exposes the core-owned extension/inspection surfaces:

- `Middleware()`: the `EventMiddlewarePipeline` for phase-ordered middleware.
- `Schemas()`: the `EventSchemaRegistry`.
- `Router()`: the `EventRouter`.
- `Metrics()`: a snapshot of bus, queue, latency, retry, storage and transport measurements available from the current implementation.
- `ExportMetrics(exporter)`: exports the current metrics snapshot through the supplied exporter.
- `ConsumerMetrics(consumerId, tenantId, workspaceId, projectId)`: inspects a consumer-scope metrics snapshot.
- `History(filter)`: queries the bounded in-memory event history.
- `Snapshot()`: reports lifecycle state, metrics, queue metrics, subscription/queue/worker counts, and history size.

History is bounded by configuration and is not a substitute for durable event storage, an audit journal, or the outbox. Metrics are observations, not delivery guarantees. A snapshot is point-in-time telemetry and may change immediately after it is returned.

Middleware must obey its descriptor, phase, capability, classification, and timeout contracts. Middleware must not silently rewrite event meaning or manufacture a success result after a failure.

## 12. Lifecycle and shutdown

The lifecycle states exposed by the EventBus model are `Created`, `Running`, `Stopping`, and `Stopped`. A successfully constructed instance transitions to `Running` after configuration/bootstrap and worker startup.

Available shutdown forms include:

```cpp
bus.Shutdown();                       // Request shutdown and drain by default.
const bool stopped = bus.ShutdownFor(
    std::chrono::seconds{5}, true);   // Bounded wait; true only if stopped.
const auto status = bus.ShutdownForStatus(
    std::chrono::seconds{5}, true);   // Detailed timeout/reentrancy/argument status.
```

The `drain` parameter controls whether queued work is allowed to drain or pending queue work is cancelled according to the queue's close semantics. Shutdown stops retry workers, waits for pending tasks and active dispatches, joins workers, deactivates subscriptions, and marks the bus stopped when completion succeeds.

A timed-out shutdown leaves the instance in a stopping lifecycle; it is not a successful stop and must not be treated as restartable. A reentrant shutdown request from inside a callback is reported distinctly because the current callback cannot synchronously wait for itself to finish.

Call shutdown from an owning application thread, outside EventBus callbacks, and inspect the returned status when bounded shutdown matters. The destructor is a final safety boundary, not a replacement for an observable application shutdown sequence.

## 13. Thread-safety and ordering expectations

The implementation uses synchronized subscription/consumer registries, bounded queue admission, worker threads, per-consumer budgets, and lifecycle coordination. These mechanisms do not imply a universal total order across all event types, subscribers, worker threads, or distributed peers.

The application must define the required ordering scope and configure subscription/partition behavior accordingly. In particular:

- concurrent workers can process independent queued tasks in parallel;
- a consumer's concurrency quota limits concurrent callback admission for its scope;
- asynchronous publication captures a matching subscription set at enqueue time;
- subscription changes after enqueue must not be assumed to retroactively alter that queued publication's selected set;
- distributed sequence checks are scoped by the peer/partition/consumer state contract;
- callback code must provide its own synchronization for shared application state.

Avoid holding application locks while calling into EventBus if callbacks can re-enter application code. Avoid unbounded work, synchronous network I/O, or long blocking waits inside callbacks.

## 14. Recommended usage pattern

```cpp
#include <GPlatform/Events/EventBus.hpp>

#include <chrono>
#include <iostream>

struct AssetImported {
    std::string assetId;
};

int main() {
    using namespace GPlatform::Events;

    EventBusConfig config;
    config.workerCount = 2;

    EventBus bus{config};

    auto subscription = bus.Subscribe<AssetImported>(
        [](const AssetImported& event, const EventContext& context) {
            std::cout << "Imported asset: " << event.assetId
                      << " (event: " << context.id.value << ")\\n";
        });

    const auto result = bus.Publish(AssetImported{"asset-001"});
    if (result.status != EventStatus::Delivered) {
        std::cerr << "Event publication did not complete as delivered: "
                  << result.message << '\\n';
    }

    subscription.ResetAndWait(std::chrono::seconds{2});

    const auto shutdown = bus.ShutdownForStatus(
        std::chrono::seconds{5}, true);
    return shutdown == EventShutdownStatus::Stopped ? 0 : 1;
}
```

This example demonstrates local synchronous delivery and explicit cleanup only. It does not configure persistence, authorization, schema registration, or distributed transport.

## 15. Compatibility facade: AdvancedEventBus

`AdvancedEventBus` is currently a type alias of `EventBus`. It does not add features, state, configuration, or stronger guarantees. Both names use the same implementation and have identical type identity and lifecycle semantics.

New code should generally use the canonical `EventBus` name. Preserve the alias while compatibility requires it; do not create a second AdvancedEventBus implementation or binary target.

## 16. Build, test, and verification map

The EventBus CMake project provides independently selectable profiles:

| Option | Purpose | Default |
|---|---|---|
| `GPLATFORM_EVENTS_BUILD_TESTS` | Unit and integration tests | Follows repository test option; otherwise OFF |
| `GPLATFORM_EVENTS_BUILD_STRESS_TESTS` | Concurrency/stress coverage | OFF |
| `GPLATFORM_EVENTS_BUILD_FUZZERS` | Clang libFuzzer binary parser harness | OFF |
| `GPLATFORM_EVENTS_BUILD_BENCHMARKS` | Benchmarks | OFF |
| `GPLATFORM_EVENTS_BUILD_EXAMPLES` | Examples | OFF |
| `GPLATFORM_EVENTS_SANITIZER` | NONE, ADDRESS, THREAD, or UNDEFINED | NONE |

The focused facade compatibility test is:

- `tests/EventBusFacadeCompatibilityTests.cpp`: verifies that the public header constructs the facade from `EventBusConfig`, that the type is non-copyable, and that a basic subscribe/publish/reset/shutdown flow behaves as expected.

The broader EventBus test suite is registered in `tests/CMakeLists.txt` and includes core, queue, concurrency, subscription lifecycle, middleware, routing, schema persistence, security, audit, history, checkpoint, outbox, retry, dead-letter, distributed reliability, transport and process integration coverage.

Example build commands from the repository root:

```bash
cmake -S . -B build \
  -DGPLATFORM_BUILD_TESTS=ON \
  -DGPLATFORM_EVENTS_BUILD_TESTS=ON

cmake --build build --target EventBusFacadeCompatibilityTests
ctest --test-dir build --output-on-failure \
  -R GPlatform.Events.EventBusFacadeCompatibilityTests
```

For an isolated EventBus profile, configure the owning project with the required dependencies and the corresponding `GPLATFORM_EVENTS_*` options. Fuzzing requires a supported Clang/libFuzzer toolchain. ThreadSanitizer and platform-specific tests are only meaningful on supported hosts.

**Verification rule:** the existence of a test target is not evidence that it was executed. Record the actual compiler, platform, configure/build/test commands, exit codes, and unavailable profiles in delivery reports.

## 17. Public API and implementation map

| Path | Role |
|---|---|
| `include/GPlatform/Events/EventBus.hpp` | This public facade |
| `include/GPlatform/Events/EventBusTypes.hpp` | Public lifecycle, snapshot, receipt and metrics value types |
| `include/GPlatform/Events/EventBusConfig.hpp` | Construction and policy configuration |
| `include/GPlatform/Events/EventContext.hpp` | Event metadata/context contract |
| `include/GPlatform/Events/EventResult.hpp` | Publication/delivery result contract |
| `include/GPlatform/Events/EventSubscription.hpp` | Move-only subscription lifetime handle |
| `include/GPlatform/Events/EventSubscriptionOptions.hpp` | Subscription scope and admission options |
| `include/GPlatform/Events/EventSchemaRegistry.hpp` | Schema registration, validation and compatibility |
| `include/GPlatform/Events/EventMiddlewarePipeline.hpp` | Middleware pipeline contract |
| `include/GPlatform/Events/EventRouter.hpp` | Routing policy and decision contract |
| `include/GPlatform/Events/detail/EventBusCore.hpp` | Core implementation and inherited public operations |
| `include/GPlatform/Events/detail/DispatchEngine.hpp` | Queue/worker execution state |
| `include/GPlatform/Events/detail/SubscriptionRegistry.hpp` | Subscription and consumer-budget state |
| `include/GPlatform/Events/detail/LifecycleCoordinator.hpp` | Stop-state coordination |
| `include/GPlatform/Events/detail/DurableDelivery.hpp` | Durable retry-worker ownership |
| `include/GPlatform/Events/detail/DistributedGateway.hpp` | Distributed router ownership |
| `src/EventBus.cpp` | Compiled public-header/version compatibility translation unit |
| `tests/EventBusFacadeCompatibilityTests.cpp` | Public facade contract test |
| `CMakeLists.txt` | Owning target, dependencies, tests and install/export rules |

Internal paths are listed to help maintainers navigate the implementation. They are not invitations for downstream code to depend on internal headers.

## 18. Change rules for maintainers

Any change to this facade must preserve the following invariants unless an explicit architecture/API decision authorizes a change:

1. Keep `GPlatform::Events::EventBus` as the single canonical public type.
2. Keep the facade `final` and avoid duplicating core state or dispatch logic.
3. Keep the implementation owner in the Level 1 EventBus system.
4. Do not expose internal helper types as public extension points accidentally.
5. Preserve non-copyable ownership and explicit shutdown semantics.
6. Preserve C++20 and the exported include/package contract.
7. Update API documentation, examples, compatibility tests, and package tests together when public behavior changes.
8. Do not claim exactly-once, global ordering, remote processing, or durable delivery without the corresponding end-to-end proof.
9. Do not weaken schema, routing, authorization, classification, audit, queue-bound, or lifecycle protections to simplify a caller.
10. Keep this document aligned with the actual public declarations and tested behavior; mark future behavior as planned rather than implemented.

## 19. Current implementation facts versus deployment responsibilities

The facade provides access to the capabilities implemented in the EventBus core. Some behaviors require external configuration or collaborators:

- schema enforcement depends on registered descriptors and configuration;
- confidential/restricted flows require schema policy and an access controller;
- durable publication requires an application-supplied outbox and serializer;
- checkpointed delivery requires a checkpoint store and stable consumer/stream identity;
- transactional delivery requires the application's transactional consumer adapter;
- distributed delivery requires configured node/transport/security/peer state and acknowledgement collaborators;
- audit export requires an audit sink;
- persistent route policies require the configured bootstrap to succeed.

A public method existing is not proof that an application has provisioned its dependencies or that an end-to-end deployment is healthy. Verify each integration at its owning boundary.

---

**Document scope:** public contract for `EventBus.hpp`.  
**Owning system:** Level 1 Foundation / EventBus.  
**Canonical implementation owner:** `Detail::EventBusCore`.  
**Last reviewed against:** repository `main` baseline `fbedf4b1022a920471d0a59dac132149fc9e0ec4`.
