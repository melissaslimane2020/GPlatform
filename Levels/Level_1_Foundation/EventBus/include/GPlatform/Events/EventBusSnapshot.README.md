# EventBusSnapshot — Public Snapshot Contract

> **Status:** Architectural contract and implementation target  
> **Owning system:** Level 1 Foundation / EventBus  
> **Public header:** `include/GPlatform/Events/EventBusSnapshot.hpp`  
> **Language baseline:** C++20  
> **Audience:** EventBus maintainers, Foundation integrators, diagnostics/exporter authors, test authors

## 1. Purpose

`EventBusSnapshot` is the read-only diagnostic value returned by an EventBus when a caller needs a bounded view of its current lifecycle, workload, queue, worker, subscription, history, and health state.

It exists to answer operational questions without exposing the EventBus' mutable implementation state:

- Is the bus created, running, stopping, or stopped?
- What work is queued, pending, or actively being dispatched?
- How many active subscriptions and configured workers are present?
- What queue capacity and pressure indicators are visible?
- What cumulative delivery outcomes and latency distributions have been observed?
- Are the storage, transport, and retry-worker indicators healthy?
- How many history records are currently retained?

A snapshot is a diagnostic observation, not a command, a synchronization primitive, a durable checkpoint, or a promise that every field was sampled at one indivisible instant.

## 2. Ownership and architectural boundary

The EventBus system in `Levels/Level_1_Foundation/EventBus/` owns the snapshot contract because the snapshot describes EventBus-owned state.

The intended ownership split is:

| Concern | Owner | Snapshot responsibility |
|---|---|---|
| Bus lifecycle | EventBus lifecycle coordinator | Expose the observed lifecycle state |
| Aggregate counters and latency | EventMetrics | Carry a value copy of the metrics snapshot |
| Queue pressure and queue lifecycle | EventQueue | Carry a value copy of queue metrics |
| Active subscriptions | Subscription registry | Report a count, not subscription handles |
| Worker configuration | Dispatch engine | Report configured worker count, not thread handles |
| Retained history | EventHistory | Report the retained record count, not history records |
| Rendering, alerting, export, dashboards | Higher-level diagnostics/integrations | Consume the value without becoming an EventBus owner |

The snapshot must not become a second metrics system, a service locator, a mutable registry, or a back door into EventBus internals.

Level 1 owns the data contract and the observation operation. Higher levels may format, export, aggregate, or visualize it, but must not redefine its meaning or mutate the underlying EventBus through a snapshot.

## 3. Public-header responsibility

The public header should provide a small, stable, self-contained declaration surface for the snapshot value type and the enums/value types it directly requires.

The desired dependency direction is:

```
EventBusSnapshot.hpp
  ├── lifecycle-state value declaration
  ├── EventMetricsSnapshot
  └── EventQueueMetricsSnapshot

EventBus.hpp / EventBus facade
  └── exposes Snapshot() returning EventBusSnapshot by value
```

The snapshot declaration must not include the full EventBus facade merely to obtain its own type. That reverses the dependency direction and makes a data contract depend on the service that produces it.

Prefer narrow includes for the metric and queue value contracts. If a shared lifecycle enum is needed by multiple public headers, place it in a small neutral lifecycle-types header rather than creating a circular include.

The header must:
- use `#pragma once` or an equivalent conventional include guard;
- declare public types in `GPlatform::Events`;
- include every type it uses directly;
- avoid relying on transitive includes;
- avoid implementation-only headers and private `detail/` types;
- contain declarations and value semantics only, not worker or queue implementation;
- remain valid when included by itself in a minimal C++20 translation unit.

## 4. Snapshot data model

The public aggregate should represent the following categories. Existing field names may be retained where source compatibility requires it, but the semantics must remain explicit.

### 4.1 Lifecycle

The lifecycle field represents the state observed when the lifecycle coordinator is sampled.

Expected states:
- `Created`: the object exists but has not entered its operational state;
- `Running`: the bus accepts work according to its configured policies;
- `Stopping`: shutdown has begun; new work may be rejected while accepted work is drained or cancelled;
- `Stopped`: shutdown completed and the bus no longer owns running dispatch workers.

The snapshot must not infer lifecycle from worker count, queue closure, or a successful call to a shutdown method. The lifecycle coordinator is authoritative.

### 4.2 Aggregate EventBus metrics

The embedded metrics value should preserve the semantics defined by `EventMetricsSnapshot`, including:

- cumulative published, delivered, failed, rejected, queued, and cancelled counts;
- slow-callback and consumer-admission-rejection counts;
- queue depth, active dispatches, pending tasks, and oldest-event age gauges;
- storage and transport health indicators;
- retry-worker-running indicator;
- latency histogram snapshots for each declared latency kind;
- the enqueue-to-dispatch histogram;
- bounded dimension counters for consumer, event type, and tenant dimensions.

Counters are cumulative for the lifetime of the metrics owner unless an explicitly documented reset facility is introduced. Gauges describe a current observation and may rise or fall.

A counter must not be described as a current number of objects. A gauge must not be described as a lifetime total.

### 4.3 Queue metrics

The embedded queue value should retain the queue's declared observation fields:

- current depth and configured capacity;
- high-water mark;
- critical-priority depth;
- accepted, rejected, and dropped totals;
- blocked producer count;
- closed state;
- enqueue-to-dispatch latency histogram;
- age of the oldest queued item.

The queue snapshot describes the queue itself. It is not interchangeable with EventBus pending-task counts: a task can be pending or actively executing without remaining in the queue.

### 4.4 Structural counts

The aggregate may expose the following bounded counts:

- `subscriptions`: active subscriptions observed in the registry;
- `queued`: queue depth, preferably explicitly identified as a queue-derived convenience field if retained alongside `queueMetrics.depth`;
- `workers`: configured dispatch worker count, not a count of currently live operating-system threads unless the field is explicitly renamed and measured as such;
- `historyRecords`: number of records currently retained by the bounded EventHistory store.

Avoid duplicate fields unless their relationship is defined. If a convenience field duplicates a nested metric, document which value is authoritative and ensure the two values are sampled from the same queue observation.

## 5. Semantics of a snapshot

A snapshot is a **bounded, best-effort diagnostic observation**.

It is not:
- a globally atomic transaction across the lifecycle coordinator, metrics, queue, subscription registry, dispatch engine, and history store;
- a durable checkpoint or recovery image;
- a guarantee that counters and gauges correspond to the exact same CPU instruction or wall-clock instant;
- proof that a queued event will be delivered;
- proof that all active subscriptions are currently executing;
- a replacement for `ShutdownForStatus`, `ShutdownFor`, or other control operations;
- a security authorization decision.

If a consumer needs strict cross-field consistency, that requirement must be implemented explicitly with a versioned observation protocol or a coordinated lock/snapshot mechanism. It must not be inferred from the name `Snapshot`.

A future extension may add an observation timestamp, monotonic observation sequence, or consistency-quality marker. Such fields must be added through a documented compatibility decision and must not pretend to provide stronger consistency than the implementation can prove.

## 6. Concurrency and thread-safety contract

Snapshot collection must be safe while producers publish, consumers dispatch, subscriptions are added or removed, queue workers run, retry workers update their state, and shutdown progresses.

Required properties:

1. No data race while reading any included field.
2. Atomic counters and gauges are loaded using the synchronization policy of their owner.
3. Registry-derived counts are read under the registry's synchronization mechanism.
4. Queue-derived values are obtained through the queue's thread-safe metrics API.
5. The snapshot owns copies only. It must not retain references, pointers, iterators, spans, locks, or handles into mutable internals.
6. Collection must not invoke user callbacks, middleware, exporters, serializers, storage operations, or network operations.
7. Collection must not wait for queued work to complete or acquire a shutdown operation lock.
8. The collector must not hold multiple subsystem locks longer than required to copy their values.
9. Lock acquisition order must remain compatible with the subsystem lock-order policy; snapshot code must not introduce a reverse lock order.
10. Shutdown racing with collection must produce a valid observation of an allowed lifecycle state, not undefined behavior.

A returned value is safe to retain and inspect after the EventBus has moved to another lifecycle state, because it is an independent value copy.

## 7. Locking, latency, and resource bounds

Snapshot collection is a diagnostic operation and should remain inexpensive enough to call periodically.

The implementation should:
- perform bounded work proportional to the fixed metric arrays and currently registered subscription entries;
- avoid scanning queued event payloads;
- avoid copying event payloads, history records, subscriber callbacks, or arbitrary user data;
- avoid file I/O, network I/O, memory allocation where practical, and blocking waits;
- avoid logging from inside internal locks;
- avoid calling exporters while holding internal locks;
- avoid invoking arbitrary code while holding any registry or queue lock.

If the active subscription count requires traversing registry buckets, document that cost and keep the operation free of callback invocation. Do not claim constant-time complexity unless the implementation actually provides it.

The histogram and dimension arrays are fixed-size bounded structures. Their snapshot copy cost should therefore be predictable.

## 8. Metric interpretation

### 8.1 Counters

Counters such as `published`, `delivered`, `failed`, `rejected`, `queued`, and `cancelled` must retain the exact increment semantics of their owning instrumentation points.

Do not assume:
- `published == delivered + failed`;
- every accepted asynchronous enqueue has already been delivered;
- a transport-accepted frame has been processed by the remote consumer;
- a durable record has been acknowledged;
- all counters are mutually exclusive categories.

The EventBus has synchronous, asynchronous, durable, and distributed paths. Their result states differ. Documentation and dashboards must respect those distinctions.

### 8.2 Gauges

`queueDepth`, `activeDispatches`, `pendingTasks`, and `oldestEventAgeMicros` are observations, not totals.

A queue can be empty while work is executing. A pending-task count can include queued work and active work. Consumers must not calculate one gauge by subtracting another unless the implementation defines that relationship.

### 8.3 Histograms

A latency histogram contains count, sum, maximum, and fixed bucket counts. Consumers must:
- preserve the bucket boundaries and ordering;
- treat bucket counts as cumulative or non-cumulative exactly as implemented and documented by the histogram owner;
- avoid deriving percentiles from bucket data with more precision than the buckets support;
- avoid merging histograms with incompatible boundaries;
- account for overflow/saturation policy if counters ever move away from their current integer representation.

The enqueue-to-dispatch histogram is also represented by queue instrumentation. If it is exposed in more than one place, the contract must explain whether one field is a copy, alias-by-value, or merged aggregate. It must never be accidentally double-counted by exporters.

### 8.4 Bounded dimensions and cardinality

Dimension counters use a fixed number of hash buckets. They are approximate, collision-prone aggregates, not an exact per-consumer or per-tenant map.

Consumers must not:
- interpret a bucket index as a tenant or consumer identity;
- use the values as an exact billing or authorization source;
- assume collisions cannot occur;
- increase cardinality by adding unbounded strings to the snapshot;
- expose raw tenant identifiers in dashboards unless the receiving diagnostics layer is authorized to do so.

The fixed bucket count is a cardinality-control and bounded-memory property. Any change to hashing, bucket count, dimension order, or enum values is a metrics-contract change.

## 9. Health indicators

Health booleans are operational signals, not comprehensive proofs.

- `storageHealthy` indicates the observed state of the storage instrumentation and retry-worker storage results.
- `transportHealthy` indicates the observed state of transport instrumentation and retry-worker transport results.
- `retryWorkerRunning` indicates whether at least one observed retry worker is running according to its own snapshot.

A healthy flag does not prove that every configured storage or transport dependency is healthy. A false flag should not be silently overwritten by a later unrelated success unless the owner defines that as the intended recovery policy.

The aggregate should document whether health is:
- a last-operation result;
- an aggregate across active workers;
- a sticky failure state;
- or a dependency-level health evaluation.

The snapshot itself must not perform active health probes.

## 10. Lifetime and ownership

An EventBus snapshot is returned by value. It must not own the EventBus and must not extend the lifetime of:
- the EventBus core;
- worker threads;
- queue entries;
- subscriptions;
- middleware;
- retry workers;
- history records;
- storage or transport providers.

It must remain readable after the EventBus is destroyed. That requirement is one reason it must contain value data only.

Do not place `shared_ptr`, `unique_ptr`, raw pointers, references, callbacks, or views into internal state in the public snapshot contract.

## 11. Privacy and security

A snapshot should contain operational aggregates, not event payloads or unrestricted event metadata.

It must not include:
- event payload bytes or decoded payload objects;
- authentication proofs, credentials, keys, tokens, or secret material;
- raw serialized frames;
- callback targets or object addresses;
- file-system paths or connection secrets;
- unredacted audit records;
- arbitrary user-provided labels without a bounded and reviewed policy.

Tenant- and consumer-dimension metrics are potentially sensitive operational metadata. Exporters and dashboards must apply the platform's access-control and data-classification rules. Hash-bucket aggregation reduces direct identity exposure but is not a cryptographic anonymization guarantee.

## 12. API and usage expectations

The EventBus facade is the owner of the collection operation. The expected usage is conceptually:

```cpp
#include <GPlatform/Events/EventBus.hpp>

GPlatform::Events::EventBus bus;
const GPlatform::Events::EventBusSnapshot snapshot = bus.Snapshot();

if (snapshot.state == GPlatform::Events::EventBusState::Running) {
    // Read copied diagnostic values.
}
```

The dedicated snapshot header should also be usable by code that needs the value type without pulling in the full EventBus facade, where the public include graph permits it:

```cpp
#include <GPlatform/Events/EventBusSnapshot.hpp>

void ConsumeSnapshot(const GPlatform::Events::EventBusSnapshot& snapshot);
```

The second example is a type-only dependency target. It must not imply that including the snapshot header constructs or controls an EventBus.

Do not add mutation methods to the snapshot. Do not add setters, reset methods, subscription handles, queue operations, or lifecycle commands.

## 13. Relationship to adjacent contracts

| Contract | Relationship |
|---|---|
| `EventBus.hpp` | Public service facade that exposes the snapshot operation |
| `EventBusTypes.hpp` | Shared EventBus public value types; lifecycle and snapshot declarations must have one canonical owner |
| `EventMetrics.hpp` | Defines metric counters, gauges, latency histograms, and their value snapshot |
| `EventQueue.hpp` | Defines queue metrics and the thread-safe queue observation |
| `detail/EventBusCore.hpp` | Internal composition and collection implementation; not a public dependency of the snapshot type |
| `EventHistory.hpp` | Owns retained event-history data; snapshot reports only the retained count |
| `EventBusConfig.hpp` | Configures queue, worker, history, and security policies; snapshot reports observations, not configuration secrets |
| `EventMetricsExporter` | Exports metrics values; export must happen outside internal locks |
| `EventBusFacadeCompatibilityTests.cpp` | Existing facade-level compatibility coverage; snapshot-specific contract tests should be added alongside the EventBus tests |

Avoid duplicate definitions of `EventBusSnapshot` or `EventBusState`. There must be one canonical declaration for each public type, with compatibility headers forwarding to that declaration rather than maintaining parallel copies.

## 14. Required behavioral tests

A complete implementation should include focused tests proving the contract, not merely that the header compiles.

### 14.1 Header and type tests
- Include `EventBusSnapshot.hpp` in an otherwise minimal translation unit.
- Verify the snapshot type is publicly nameable from `GPlatform::Events`.
- Verify the type is copyable and assignable if it remains a plain value aggregate.
- Verify no implementation-only header is required by the consumer.
- Verify the public include graph has no circular dependency.

### 14.2 Initial-state tests
- Construct a bus with valid configuration.
- Collect a snapshot immediately.
- Verify lifecycle is the documented operational state after successful construction.
- Verify queue capacity and configured worker count match the supplied configuration.
- Verify initial counters and retained-history count are consistent with a fresh bus.

### 14.3 Workload tests
- Publish synchronously and verify the appropriate published/delivery counters and active subscription count.
- Enqueue asynchronously and verify queue/pending gauges without assuming they remain non-zero after workers complete.
- Exercise queue rejection, timeout, drop-oldest, and closure policies and verify their documented counters.
- Exercise subscription registration, reset, pause, and one-shot behavior and verify active subscription counting.
- Verify history count is bounded by the configured retention capacity.

### 14.4 Concurrency tests
- Collect snapshots repeatedly while multiple producer and consumer threads are active.
- Mutate subscriptions while snapshots are collected.
- Collect during queue saturation and drain.
- Collect while retry workers update their own state.
- Collect during shutdown and verify every result is structurally valid.
- Run under ThreadSanitizer where supported.
- Use stress tests to detect deadlocks, lock-order inversions, and unbounded snapshot latency.

### 14.5 Metric-integrity tests
- Verify histogram bucket totals agree with the histogram count under the histogram's defined bucket semantics.
- Verify fixed dimension buckets remain within their declared bounds.
- Verify queue histogram values are not double-counted during aggregate export.
- Verify cumulative counters do not unexpectedly decrease.
- Verify health flags follow the documented recovery/sticky-state policy.
- Verify duplicate convenience fields match their authoritative source when sampled together.

### 14.6 Lifetime and privacy tests
- Copy a snapshot, destroy the EventBus, and continue reading the copied value.
- Verify the snapshot contains no payload, credential, key, callback, or internal pointer.
- Verify tenant and consumer dimension buckets do not expose original identifiers.
- Verify export code does not retain references into EventBus internals.

## 15. Failure behavior

Snapshot collection should be a non-throwing observation where practical. If the public signature is declared `noexcept`, every operation used by the collector must satisfy that promise. Do not mark the collector `noexcept` merely because its current metric loads are atomic; registry traversal, allocation, or future subsystem changes may invalidate the assumption.

If a subsystem cannot provide an observation, define an explicit policy:
- return a documented unavailable/default value with a validity marker; or
- allow a documented exception from the collection operation.

Do not silently report a default healthy state when the actual subsystem state is unknown. A default value must not be confused with a successful health check.

## 16. Performance and allocation policy

The snapshot must remain a small diagnostic value. Its size is expected to be bounded by fixed metric arrays and scalar counts, not by the number of events ever published.

The collector should not:
- copy the EventHistory contents;
- enumerate every queued callback;
- serialize metrics to JSON or text;
- format strings;
- perform percentile calculations;
- perform filesystem or socket operations;
- trigger metrics exporters.

Export and formatting belong to the caller after the value has been returned.

## 17. Compatibility and evolution

The snapshot is a public C++ value contract. Changes can affect source compatibility, ABI, binary layout, and downstream diagnostics integrations.

Rules:
1. Do not reorder or remove public fields casually.
2. Do not change enum numeric values if they are persisted or externally encoded.
3. Do not change histogram bucket boundaries without a metrics-contract migration.
4. Do not change dimension bucket count or hashing semantics without documenting changed interpretation.
5. Prefer additive fields with safe defaults where source compatibility permits.
6. Version serialized representations independently if snapshots are ever persisted or sent over a wire.
7. Do not serialize the in-memory C++ object representation as a stable wire format.
8. Do not promise ABI stability unless the Foundation release policy explicitly guarantees it.
9. Keep compatibility forwarding headers thin and free of duplicate type definitions.
10. Add compile-time and behavioral compatibility tests for every public-contract change.

The snapshot is currently best understood as an in-process diagnostic value. Persistence and remote transport are separate contracts and must not be inferred from its C++ layout.

## 18. Build, installation, and consumption

The EventBus CMake target is `GPlatformLevel1EventBus`, with public aliases including `GPlatform::Level1::EventBus` and `GPlatform::Events`. The module installs the public `include/GPlatform/Events` directory under the configured include directory.

The snapshot header must therefore:
- remain under `include/GPlatform/Events/`;
- be included by the module's existing public-header installation rule;
- compile with the module's C++20 requirement;
- avoid exposing private source-tree paths;
- avoid adding a new production dependency solely for snapshot collection.

Any new implementation source or test target must be registered in the module's CMake configuration. A documentation-only addition must not alter production build dependencies.

## 19. Current repository observations (not the target contract)

The following notes describe the files inspected for this documentation and are intentionally separated from the required design:

- The current `EventBusSnapshot.hpp` contains only `#pragma once` and an include of `EventBus.hpp`.
- The current `EventBusSnapshot` aggregate is declared in `EventBusTypes.hpp`.
- The current aggregate contains lifecycle, metrics, queue metrics, subscription count, queued count, worker count, and history-record count.
- The current `EventBusCore::Snapshot() const` obtains lifecycle, metrics, queue metrics, configured workers, history size, and active subscription count. These values are sampled through their owning subsystems; the current implementation does not establish a single atomic snapshot across all of them.
- The current `Metrics()` operation updates gauges from queue and dispatch state, copies the metrics value, merges retry-worker latency/health information, and returns the resulting metrics snapshot.
- The current queue metrics value includes depth, capacity, high-water mark, critical depth, queue outcome counters, closure state, latency histogram, and oldest queued-item age.
- The current metrics value includes aggregate counters, gauges, health flags, latency histograms, and bounded dimension buckets.
- The inspected facade compatibility test verifies that the bus can publish and shut down, and checks that a post-shutdown snapshot reports `Stopped`. It is not a complete snapshot-contract test suite.

These observations must not be mistaken for proof that every requirement in this document is already implemented. The target contract is normative; implementation gaps should be addressed through code and tests rather than weakened documentation.

## 20. Definition of done

The snapshot contract is complete only when all of the following are true:

- [ ] The dedicated public header declares or narrowly exposes the canonical snapshot value type without depending on the full EventBus facade to define itself.
- [ ] Lifecycle and snapshot types have one canonical definition each.
- [ ] The EventBus facade returns a value-owned snapshot with documented semantics.
- [ ] All included fields have an authoritative owner and precise counter/gauge meaning.
- [ ] Queue, metrics, registry, worker, and history observations are thread-safe.
- [ ] The consistency level is explicitly documented and matches the implementation.
- [ ] Snapshot collection does not invoke user code, perform I/O, or block on work completion.
- [ ] No internal pointer, reference, callback, or payload escapes through the snapshot.
- [ ] Privacy and bounded-cardinality constraints are preserved.
- [ ] Snapshot-specific unit, concurrency, shutdown, lifetime, and compatibility tests pass.
- [ ] The public header is installed and consumable from an independent C++20 project.
- [ ] Exporters and dashboards interpret duplicated and approximate metrics correctly.
- [ ] Documentation, implementation, and tests agree on every exposed field.

A README file, a compilable declaration, or a successful build alone does not establish completion. The contract is complete only when the implementation and tests prove the guarantees stated above.
