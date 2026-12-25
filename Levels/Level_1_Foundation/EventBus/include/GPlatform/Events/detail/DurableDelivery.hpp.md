# DurableDelivery.hpp

## 1. Purpose

`DurableDelivery.hpp` defines the EventBus-internal ownership boundary for durable distributed-delivery retry workers.

Its responsibility is deliberately narrow: it keeps one live `DistributedOutboxRetryWorker` associated with each registered `EventOutbox` identity, serializes concurrent registration attempts, and gives the EventBus a single place from which to coordinate worker lifetime during shutdown.

The component is an ownership registry, not a delivery engine. It does not serialize events, persist outbox records, send network frames, acknowledge remote delivery, calculate retry delays, quarantine exhausted events, or execute consumer callbacks. Those responsibilities belong to `EventOutbox`, `DistributedOutboxRetryWorker`, the distributed transport/gateway, and the EventBus orchestration layer.

The intended dependency direction is:

```text
EventBusCore
    |
    +-- DurableDelivery
    |      |
    |      +-- owns registry synchronization
    |      +-- indexes workers by EventOutbox identity
    |      +-- retains shared worker handles
    |
    +-- DistributedOutboxRetryWorker
           |
           +-- owns/uses its Outbox according to the selected constructor
           +-- executes retry scheduling and transport attempts
           +-- exposes stop, wake, and snapshot operations

EventOutbox
    +-- owns durable event and retry state
    +-- replays pending records after process restart
```

## 2. Architectural ownership

### 2.1 What this component owns

- The mutex protecting the worker registry.
- The mapping from an `EventOutbox*` identity to its registered shared worker handle.
- The uniqueness rule that prevents concurrent callers from creating multiple registered retry workers for the same Outbox identity.
- The synchronization boundary used by EventBusCore when it enumerates, requests the stop of, snapshots, or releases registered retry workers.

### 2.2 What it does not own

- The Outbox journal, its filesystem path, record encoding, compaction, retention, or recovery.
- Retry policy, retry counters, acknowledgement deadlines, transport health, or dead-letter policy.
- The sender callback, its transport, security provider, or any objects captured by those callbacks.
- EventBus shutdown policy, timeout calculation, queue draining, or worker-thread joining policy.
- A process-wide worker registry shared between EventBus instances.
- A guarantee that an event has reached or been processed by a remote consumer.

The presence of a worker in this registry means only that the EventBus has registered and retained that worker. It is not evidence that the Outbox is empty or that any remote delivery has succeeded.

## 3. Namespace and visibility

The type belongs to `GPlatform::Events::Detail`. It is an implementation detail of the Level 1 EventBus and is not a supported application-facing API.

Applications should use the public EventBus facade and its durable-publication/retry-worker entry points. They should not include this header directly, instantiate `DurableDelivery`, or depend on its container layout.

The `detail` namespace communicates that the type may evolve with the EventBus implementation without creating a public source-compatibility promise. Its behavior must nevertheless remain deterministic and testable because it participates in shutdown and resource-lifetime safety.

## 4. Core data model

The registry is conceptually:

```cpp
std::mutex mutex;
std::unordered_map<
    EventOutbox*,
    std::shared_ptr<DistributedOutboxRetryWorker>
> workers;
```

### 4.1 Registry key

The key is the address identity of the `EventOutbox` instance. It is not an event ID, filesystem path, project ID, destination peer, or logical Outbox name.

Consequences:

- Two different Outbox objects are distinct registrations even if they refer to the same path.
- Repeated requests using the same live Outbox object resolve to the same registered worker.
- The registry must not dereference the raw key merely to compare identities.
- A key must not be reused while its previous registration can still be observed.
- The registry itself does not extend the Outbox lifetime merely because it stores its address.

The worker's ownership model must keep the Outbox and all sender dependencies alive for as long as the worker can access them. New integrations should prefer the shared-ownership worker constructors and supply an explicit lifetime owner for every object referenced by sender or exhaustion callbacks. Reference-based compatibility constructors require the caller to keep the referenced Outbox alive until the worker has completely stopped.

### 4.2 Worker value

The value is a `std::shared_ptr<DistributedOutboxRetryWorker>`. Shared ownership allows EventBusCore to take a stable local snapshot of registered workers while coordinating shutdown without holding the registry mutex throughout potentially blocking stop/join operations.

A returned handle is a shared handle to the registered worker, not a newly-created worker on every call. Callers may retain that handle, inspect its snapshot, or request a wake/stop through the worker's documented API. The EventBus remains responsible for the lifecycle of workers it registered.

## 5. GetOrStart contract

The template operation has the conceptual signature:

```cpp
template<class Factory>
std::shared_ptr<DistributedOutboxRetryWorker> GetOrStart(
    EventOutbox* outbox,
    bool stopping,
    Factory&& factory);
```

Its contract is:

1. A null Outbox identity is invalid input and produces an empty handle without invoking the factory.
2. A request made after the EventBus has entered its stopping phase produces an empty handle and must not create or register a worker.
3. For an already-registered Outbox identity, return the existing non-empty worker handle. Do not invoke the factory.
4. For an unregistered identity, serialize creation with the registry mutex so that concurrent callers cannot register competing workers for the same identity.
5. Invoke the factory at most once for a successful first registration of that identity.
6. Register only a non-empty worker handle.
7. Return the exact handle stored in the registry.
8. If factory construction throws, propagate the exception and leave the registry unchanged for that identity.
9. If a factory returns an empty handle, return an empty handle and leave the registry unchanged. Do not use an unchecked map lookup after a failed insertion.
10. Do not silently replace an existing worker. A different sender, policy, timeout, or lifetime bundle supplied by a later caller does not reconfigure the first registered worker.

### 5.1 First-registration-wins semantics

The first successful registration for a given Outbox identity establishes that worker's sender, sender-lifetime bundle, retry policy, acknowledgement timeout, exhaustion callback, and polling interval.

Subsequent calls for the same identity receive that worker. They do not update its configuration. Integrations must therefore configure the intended sender and lifetime bundle before the first call.

If reconfiguration is required, it must be an explicit lifecycle operation: stop and fully retire the old worker, remove its registration under the registry lock, and only then register the replacement. Replacing a running worker in place is not part of `GetOrStart` semantics.

### 5.2 Factory requirements

The factory is an internal construction callback. It should be small, deterministic, and limited to constructing the worker and its immediately-owned dependencies.

It must not:

- Re-enter the same `DurableDelivery` instance.
- Call EventBus shutdown or any operation that needs the registry mutex.
- Wait for the worker to finish.
- Perform network I/O, disk recovery, or unbounded work.
- Retain references to temporary arguments whose lifetime ends when `GetOrStart` returns.

Factory exceptions must not leave a partially registered entry. A failed construction must be safely retryable by a later call.

## 6. Concurrency and linearization

The registry mutex is the serialization point for lookup, first-time creation, insertion, and registry enumeration/clearing. The implementation must preserve the following invariants:

- At most one non-empty registered worker exists for one Outbox identity.
- No two concurrent first callers can both publish different workers as the registered value for that identity.
- A caller that observes an existing registration receives the same shared worker object.
- A failed factory does not poison the key or leave an empty placeholder.
- Registry operations do not expose iterators or references beyond the protected critical section.
- Worker stop/join operations are not performed while holding the registry mutex.

### 6.1 Shutdown race and stopping-state linearization

The stopping decision and registration decision must form one coherent lifecycle boundary.

It is not sufficient to read a stopping flag before acquiring the registry mutex and then use that potentially stale value after waiting for the mutex. Shutdown could otherwise begin between the read and insertion, allowing a new worker to be registered after shutdown has already taken its worker snapshot.

The caller and implementation must guarantee this ordering:

- If registration wins the lifecycle boundary, the new worker is visible to the subsequent shutdown enumeration and is stopped by that shutdown.
- If shutdown wins the lifecycle boundary, registration is rejected and the factory is not invoked.
- No worker may become newly registered after shutdown has completed its final worker enumeration/retirement phase.

This may be implemented by evaluating the stopping state while holding the same synchronization boundary used for insertion, or by an equivalent lifecycle protocol that proves the same ordering. A boolean sampled outside the critical section is only safe when the caller independently guarantees that the state cannot change during the operation.

### 6.2 Lock scope

The mutex protects registry state only. It must not be held while:

- Waiting for a sender callback or transport operation.
- Waiting for a worker thread to exit.
- Joining a worker thread.
- Performing Outbox I/O.
- Running user-provided sender or exhaustion callbacks.
- Exporting or formatting diagnostics beyond copying the required shared handles.

Shutdown should copy shared handles while holding the mutex, release the mutex, request stop and wait on those handles, then reacquire the mutex to retire the registry after the workers are known to be stopped. This avoids blocking registration-state readers behind potentially long worker shutdown.

## 7. Lifecycle integration

A registered worker normally follows this lifecycle:

```text
Unregistered
    |
    | first successful GetOrStart
    v
Registered and running
    |
    | EventBus enters stopping
    v
Stop requested
    |
    | worker observes cancellation and exits
    v
Stopped
    |
    | EventBus retires registry entry
    v
Unregistered / registry cleared
```

### 7.1 Startup

- The EventBus validates its own configuration before accepting normal work.
- A durable retry request supplies a valid Outbox and a complete sender-lifetime owner.
- The registry returns an existing worker or creates exactly one worker.
- A failed worker construction is reported to the caller through the established exception/result behavior; it must not leave a false registration.

### 7.2 Normal operation

- The worker independently polls/wakes and processes pending Outbox records.
- The registry retains a shared handle so the EventBus can observe and control the worker.
- Metrics and diagnostics may take a shared-handle snapshot under the registry lock, then inspect worker snapshots without exposing the map itself.
- A worker's running state and health are properties of the worker, not of the registry.

### 7.3 Shutdown

- The lifecycle coordinator transitions the EventBus to stopping before new durable workers can be admitted.
- The EventBus takes a snapshot of registered worker handles under the registry mutex.
- It releases the registry mutex before requesting cancellation and waiting for worker termination.
- Bounded shutdown uses the caller's absolute deadline and reports timeout if any worker cannot stop within the remaining budget.
- A timeout must not pretend that a worker has stopped or that its resources are safe to destroy.
- After all registered workers have stopped, the EventBus clears the registry under the mutex.
- Shared handles held by external callers may keep the stopped worker object alive, but must not keep its worker thread running.

A retryable shutdown timeout must preserve enough ownership state for a later shutdown attempt to finish safely. Clearing the registry before worker termination would lose the EventBus's authoritative handles and is forbidden.

### 7.4 Destruction and Outbox lifetime

The registry's raw pointer key is non-owning. The worker's own Outbox ownership contract is authoritative.

For shared-ownership registration, the worker must retain the `shared_ptr<EventOutbox>` and sender-lifetime owner until its thread exits. For deprecated reference-based registration, the caller must ensure the Outbox and all callback dependencies outlive the worker and its completed stop/join. The registry cannot make a borrowed reference safe by storing its address.

## 8. Failure and exception safety

The registry must provide the following failure behavior:

| Situation | Required behavior |
|---|---|
| Null Outbox pointer | Return empty; do not call factory |
| EventBus is stopping | Return empty; do not call factory |
| Existing worker | Return existing handle; do not call factory |
| Factory throws | Propagate; do not insert an entry |
| Factory returns empty | Return empty; do not insert an entry |
| Map insertion fails | Propagate allocation/standard container failure; do not expose a partial registration |
| Worker stops unexpectedly | Keep lifecycle/health reporting in the worker and EventBus; do not misreport the worker as running successfully |
| Shutdown deadline expires | Retain sufficient ownership to permit a later safe shutdown attempt |

The registry must not swallow construction errors, manufacture a success handle, or translate a worker-construction failure into a successful durable-delivery result.

## 9. Complexity and resource characteristics

Let `n` be the number of Outbox identities registered with one EventBus.

- Lookup is expected `O(1)` using the unordered map.
- Successful insertion is expected amortized `O(1)`, excluding worker construction.
- Registry enumeration and snapshot-copying are `O(n)`.
- Registry memory is `O(n)` shared handles plus unordered-map overhead.
- Worker execution, retry scans, Outbox storage, and transport costs are outside this component's complexity.

The registry should remain small relative to the number of pending events: its cardinality is the number of active Outbox identities, not the number of events.

## 10. Threading and callback safety

`DurableDelivery` is a synchronization utility. Its public operations may be called from multiple EventBus threads and must be data-race-free.

The registry mutex protects the map and all structural changes. A worker's internal mutexes protect its own state; the registry mutex must not be treated as a substitute for worker synchronization.

No sender, exhaustion, consumer, or transport callback should execute while the registry mutex is held. Callback ownership and cancellation belong to `DistributedOutboxRetryWorker` and its lifetime bundle.

The helper must not introduce detached threads. Thread creation, cancellation, joining, and re-entrant-stop handling remain the worker's responsibility, coordinated by EventBusCore.

## 11. Security and data handling

This registry stores object handles and pointer identities only. It must not copy event payloads, credentials, authentication tokens, transport secrets, or sensitive event metadata.

It must not log raw pointer values as stable identifiers or expose internal worker addresses through public diagnostics. Operational diagnostics should use safe logical identifiers supplied by the Outbox/EventBus layer and follow the EventBus classification/redaction policy.

The sender-lifetime bundle is an ownership mechanism, not a security boundary. Authentication, authorization, peer validation, encryption, and payload protection remain responsibilities of the distributed gateway and transport/security provider.

## 12. Relationship to neighboring components

| Component | Responsibility relative to DurableDelivery |
|---|---|
| `EventBusCore` | Requests worker registration, exposes aggregate health/metrics, and coordinates shutdown |
| `LifecycleCoordinator` | Owns the EventBus stopping state and shutdown serialization |
| `DistributedOutboxRetryWorker` | Performs retry polling, cancellation, transport attempts, and worker metrics |
| `EventOutbox` | Persists pending events, retry state, acknowledgements, expiry, and recovery |
| `DistributedGateway` | Evaluates routing and policy decisions before distributed delivery |
| `DistributedOutboxSender` / transport | Sends the event envelope and handles the transport-level exchange |

No neighboring component should duplicate the worker registry or bypass its uniqueness and lifecycle rules.

## 13. Required verification

Changes to this component or its callers should be covered by focused tests. At minimum, verification should establish:

1. Null input does not invoke the factory.
2. A stopping EventBus rejects registration.
3. The first successful call invokes the factory once and stores one worker.
4. Repeated calls for the same Outbox identity return the same shared object.
5. Concurrent first calls cannot create multiple registered workers.
6. A factory exception leaves the key unregistered and permits a later successful attempt.
7. An empty factory result does not create a map entry or trigger an unchecked lookup failure.
8. Different Outbox object identities receive independent workers.
9. The shutdown/registration race is deterministic: either registration is included in shutdown's snapshot or it is rejected.
10. Shutdown does not hold the registry mutex while waiting for a blocked sender or joining a worker.
11. A bounded shutdown timeout preserves the ability to complete shutdown safely on a later attempt.
12. Shared Outbox and sender dependencies remain alive until the worker thread has exited.
13. A stopped worker is not accidentally replaced or reported as running merely because a caller retains a shared handle.

The EventBus test suite should exercise these behaviors through the public EventBus entry points as well as through focused internal tests where the internal target permits them. Existing distributed retry-worker tests are complementary: they verify retry execution, cancellation, sender lifetime, and shutdown behavior, while registry-specific tests must verify uniqueness and registration/shutdown synchronization.

Useful existing verification areas include:

- `tests/DistributedOutboxRetryWorkerTests.cpp`
- `tests/EventDurabilityTests.cpp`
- `tests/DistributedReliabilityTests.cpp`
- `tests/DistributedProcessIntegrationTests.cpp`
- `tests/CMakeLists.txt`

Tests should use temporary Outbox storage, deterministic retry policies, explicit synchronization primitives rather than timing-only assumptions, and bounded waits. Concurrency tests should be suitable for ThreadSanitizer where supported.

## 14. Build and integration constraints

- The header is part of the EventBus implementation include tree and is compiled as C++20.
- It must remain self-contained with respect to the standard-library facilities it directly uses.
- It must not introduce a new external package or platform-specific dependency.
- It must not move retry execution into the header or add transport implementation there.
- Any new source-level responsibility must be reflected in the EventBus CMake target and its tests, not hidden in an unrelated target.
- Public application code should continue to include the stable EventBus facade rather than this detail header.

## 15. Change discipline

When modifying `DurableDelivery`:

1. Preserve the one-worker-per-Outbox-identity invariant.
2. Preserve shared ownership of the registered worker handle.
3. Make registration and shutdown ordering explicit and testable.
4. Keep the registry critical section short and free of blocking operations.
5. Preserve exception safety and avoid empty or partially initialized entries.
6. Do not change the public EventBus API merely to expose this internal helper.
7. Update this document whenever ownership, key identity, factory semantics, synchronization, or shutdown behavior changes.

## 16. Summary

`DurableDelivery` is the EventBus's per-instance registry for durable distributed retry workers. Its quality is measured not by how much delivery logic it contains, but by whether it guarantees unique registration, clear ownership, race-free shutdown coordination, and failure-safe lifetime management while leaving persistence and retry execution to their dedicated components.
