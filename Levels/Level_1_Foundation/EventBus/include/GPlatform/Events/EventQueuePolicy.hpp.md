# EventQueuePolicy.hpp — Normative Queue Capacity and Overflow Contract

> **Document type:** Normative target-contract specification  
> **Status:** Defines what this public header and its consuming queue must guarantee. It is not an implementation-status report and does not imply that every requirement is already implemented or verified.  
> **Owning level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Canonical public header:** `include/GPlatform/Events/EventQueuePolicy.hpp`  
> **Primary consumer:** `EventQueue`  
> **Operational enforcement:** `src/EventQueue.cpp`  
> **Related specification:** `EventQueue.hpp.md`  
> **Language baseline:** C++20

---

## 1. Purpose and architectural position

`EventQueuePolicy.hpp` defines the public configuration vocabulary for the capacity boundary and overflow behavior of one in-process EventBus queue.

It has exactly two responsibilities: define the maximum number of pending entries that one queue may retain, and select the admission strategy used when a new entry arrives while that queue is full.

This header is a value-contract boundary. It does not implement a queue, own tasks, synchronize threads, create workers, schedule callbacks, route events, retry failures, persist messages, or provide delivery guarantees. Its consumer, `EventQueue`, owns the operational interpretation and enforcement of the configured values.

## 2. Ownership and responsibility boundaries

| Concern | Canonical owner |
|---|---|
| Capacity and overflow configuration | `EventQueuePolicy.hpp` |
| Overflow strategy identifiers | `QueueOverflow` |
| Policy validation at queue creation | `EventQueue` construction boundary |
| Admission, capacity enforcement and overflow execution | `EventQueue` / `src/EventQueue.cpp` |
| Admission result vocabulary | `QueuePushStatus` in `EventQueue.hpp` |
| Pending-task priority and retrieval order | `EventPriority.hpp` / `EventQueue` |
| Worker creation, execution and joining | Owning dispatcher/execution component |
| Callback failure handling and retry | EventBus delivery/failure components |
| Durable publication, outbox and recovery | EventBus persistence/delivery components |
| Process-wide job scheduling | Level 1 JobSystem, not this policy |

The dependency direction is one-way: EventQueue consumes EventQueuePolicy. The policy header must not include EventQueue, EventBusCore, dispatchers, EventMetrics, or higher-level application systems.

No higher-level system may create a competing definition of `QueueOverflow` or silently reinterpret these values. A genuinely different queue contract requires a separately named abstraction with an explicit owner and compatibility decision.

## 3. Public contract

The intended public declaration is:

```cpp
#pragma once

#include <cstddef>

namespace GPlatform::Events {

enum class QueueOverflow {
    RejectNewest,
    DropOldest,
    BlockProducer
};

struct EventQueuePolicy {
    std::size_t capacity = 4096;
    QueueOverflow overflow = QueueOverflow::RejectNewest;
};

} // namespace GPlatform::Events
```

The header must compile independently as the first project include in a C++20 translation unit. It must include only the standard headers required by its declarations and must not depend on include order.

### 3.1 QueueOverflow

`QueueOverflow` is a closed set of three admission strategies:

| Strategy | Required behavior when full | Consequence |
|---|---|---|
| `RejectNewest` | Reject the incoming task immediately; preserve all existing pending tasks. | No displacement of previously accepted pending work. |
| `DropOldest` | Select and remove one eligible pending task, then admit the incoming task atomically. | Explicitly lossy for eligible pending work. |
| `BlockProducer` | Wait until capacity becomes available, the queue closes, or the caller's finite wait expires. | Applies backpressure to the producer. |

These are semantic identifiers. Implementations must not use an enumerator name while providing materially different behavior.

#### RejectNewest

When the queue is full, the incoming task is not admitted, previously accepted pending tasks remain unchanged, the producer receives the documented full/rejection outcome, no implicit retry/block/replacement occurs, and rejection accounting is incremented exactly once.

This is the default because it preserves existing pending work and makes overload visible to the producer.

#### DropOldest

When the queue is full, the queue must select a victim only from entries eligible for displacement, apply a deterministic selection rule, and make victim removal plus new-task admission atomic relative to other producers and consumers.

If no eligible victim exists, the incoming task must be rejected. Cumulative drop accounting and any per-operation dropped count must report the actual displacement. A displaced callable and its captured objects should be destroyed after releasing the queue mutex, because destruction may execute user-controlled code.

For the EventQueue priority model, Critical entries are protected from ordinary overflow displacement. Among eligible entries, the queue should prefer the lowest-importance priority class, then the oldest entry within that class. This selection algorithm belongs to EventQueue's runtime contract, not to this policy header.

DropOldest is suitable only for explicitly replaceable or best-effort work. It is not appropriate for commands, state transitions, persistence operations, or deliveries whose contract requires pending accepted work to remain available.

#### BlockProducer

When full, the producer waits using a predicate that checks capacity and closure. The queue mutex is released while the producer is suspended. Spurious wakeups are tolerated, and capacity is rechecked under the synchronization boundary before admission commits.

A finite timeout returns the timeout outcome if admission did not commit. Closure wakes all blocked producers and causes non-committed admissions to return the closed outcome. Concurrent producers must never overfill the queue after a slot becomes available.

The policy selects blocking behavior but does not contain a timeout. Timeout is a per-admission concern exposed by EventQueue. Callers must not use an indefinitely blocking convenience call on UI, render, audio-callback, or other latency-critical threads.

## 4. Capacity semantics

`capacity` is the maximum number of tasks pending inside one EventQueue instance.

```text
0 <= pending queue entries <= policy.capacity
```

Capacity is measured in pending queue entries, not bytes, payload size, execution time, or total process memory. It includes all pending priorities and excludes tasks already retrieved by consumers, tasks currently executing, callable captures retained after retrieval, and producers waiting outside the queue.

A positive finite capacity is mandatory. Zero must never mean unbounded, disabled, or implementation-defined capacity. Such an interpretation removes the resource-exhaustion boundary this policy exists to provide.

The default capacity is **4096 pending entries**. It is a bounded starting point, not a universal performance optimum. A product owner may choose another positive value after considering arrival rate, sustainable consumer throughput, burst duration, per-entry retained memory, and acceptable queueing latency.

The queue must copy the policy by value at construction. It must not retain a pointer or reference to caller-owned policy storage.

## 5. Default policy

Default construction yields `capacity = 4096` and `overflow = QueueOverflow::RejectNewest`.

This default provides finite resource usage and avoids silently displacing already accepted pending work. It does not guarantee that every publication is admitted, that accepted work executes, that work survives process termination, or that EventBus provides exactly-once delivery.

Callers must select a policy based on workload semantics, not throughput preference alone.

## 6. Validation requirements

The queue must validate the supplied policy before publishing the queue to producer or consumer threads.

Validation must reject a zero capacity and any `QueueOverflow` representation outside the three declared enumerators. Invalid configuration must fail explicitly. It must not silently fall back to defaults or reinterpret an unknown enum value as a supported strategy.

Validation belongs at the queue construction/configuration boundary. The policy header itself should remain a lightweight value contract and should not acquire dependencies on exceptions, logging, diagnostics, or queue internals merely to validate itself.

The current public API does not define a separate policy-validation result type. Any future non-throwing construction or richer diagnostic contract must be introduced as an explicit API evolution and reviewed for source and ABI compatibility.

## 7. Immutability and runtime reconfiguration

The effective policy is fixed for the lifetime of an EventQueue instance.

Runtime mutation would require explicit rules for shrinking below current depth, selecting entries to remove, waking blocked producers after an increase, racing reconfiguration with admission and close, and interpreting metrics across policy changes.

This contract does not define runtime reconfiguration. The implementation must not mutate stored policy values behind the caller's back or expose a mutable reference to the queue's internal policy.

If runtime reconfiguration becomes a product requirement, it must be specified as a separate operation with a linearization point, failure semantics, and concurrency tests.

## 8. Relationship to EventQueue and admission results

EventQueuePolicy configures an EventQueue; it does not perform admission.

The queue owns the operational mapping between policy and admission outcomes:

- `Accepted`: the queue took ownership of the pending callable.
- `Full`: admission did not occur because the queue was full under a non-blocking policy. The current API also uses this outcome for some invalid inputs.
- `TimedOut`: a finite blocking wait ended before admission.
- `Closed`: the queue had closed before admission could commit.

The boolean `Push` API must return true if and only if admission was accepted. Acceptance is not a delivery acknowledgement.

A caller must never implement a check-then-act reservation using `Size()` or `Metrics()`. Those methods provide observations, not reservations. Only the admission operation can decide atomically whether the policy permits an entry.

## 9. Priority is a separate concern

Capacity and overflow mode are not event priorities:

- `QueueOverflow` answers what happens when no slot is available.
- `EventPriority` answers which pending task should be retrieved first.
- `QueuePushStatus` answers what happened to an admission attempt.

Critical priority must not bypass capacity, validation, access control, or queue lifecycle. Under DropOldest, protecting Critical entries is a victim-selection rule; it does not create an unlimited-capacity priority lane.

Priority ordering and starvation resistance are specified by `EventPriority.hpp` and `EventQueue.hpp.md`.

## 10. Resource safety, concurrency and security

Although EventQueue is in-process, its policy is a resource-exhaustion boundary.

The design must guarantee finite capacity for every valid policy; no zero-capacity loophole; no silent fallback for invalid overflow values; no capacity bypass based on priority; no hidden blocking under RejectNewest or DropOldest; explicit timeout and close behavior for BlockProducer; and no silent change from lossy to non-lossy behavior or the reverse.

The enum's underlying integer representation is not a wire-format contract. Persisted settings and external APIs should use a versioned, validated representation and map it to the in-process enum. Unknown persisted values must fail validation rather than be blindly cast.

## 11. Configuration selection guidance

| Workload | Appropriate starting point | Reason and caller obligation |
|---|---|---|
| Commands and state transitions | RejectNewest | Preserve pending work and make overload visible; caller handles rejection. |
| Best-effort telemetry with replaceable samples | DropOldest | Bound queue depth while explicitly accepting loss of eligible samples. |
| Background work whose producer can safely wait | BlockProducer with finite PushFor timeout | Propagate backpressure within a caller-controlled time budget. |
| UI, render, or audio callback thread | Usually RejectNewest with explicit overload handling | Avoid blocking a latency-sensitive thread. |
| Durable business/event delivery | EventBus outbox/persistence path | Queue policy alone cannot provide durability or recovery. |

Capacity sizing should be based on measured peak arrival rate, sustainable consumer throughput, burst duration, memory retained per entry, and acceptable queueing latency. Increasing capacity delays overload visibility; it does not fix a permanently slower consumer.

Do not choose DropOldest merely because a producer cannot conveniently handle a full result. That would hide a caller-side design problem by discarding work.

## 12. Compatibility and evolution

This is a public header installed as part of the EventBus include surface. Changes require public API review.

Compatibility-sensitive changes include renaming/removing an enumerator, changing an enumerator's meaning, changing defaults, changing the type or signedness of `capacity`, adding fields that affect aggregate initialization, changing layout/ABI, treating raw enum values as stable serialized values, or introducing mutable runtime policy.

Because `EventQueuePolicy` is an aggregate and callers may initialize it positionally, adding or reordering fields can silently change source behavior. Any expansion must include a deliberate compatibility decision and updated downstream tests.

Do not introduce a duplicate policy type elsewhere in EventBus. This header remains the canonical definition.

## 13. Required verification strategy

Tests must verify public behavior and invariants, not private container layout.

### 13.1 Defaults and value semantics

- Default construction yields capacity 4096 and RejectNewest.
- Explicit valid values are preserved.
- Copying a policy produces an independent value.
- Queue construction does not retain caller-owned policy references.

### 13.2 Validation

- Zero capacity is rejected.
- Each declared overflow enumerator is accepted.
- An invalid enum representation is rejected.
- Invalid configuration fails before concurrent use.
- Invalid construction does not publish a partially initialized queue.

### 13.3 Policy-to-behavior mapping

- RejectNewest rejects the incoming task and preserves pending tasks.
- DropOldest displaces only an eligible task and admits atomically.
- DropOldest rejects when no eligible victim exists.
- BlockProducer waits for capacity and commits only after a successful recheck.
- Finite waits return TimedOut when the deadline expires before admission.
- Blocked producers return Closed when the queue closes.
- All modes preserve the capacity invariant under concurrent producers.

### 13.4 Integration and regression

- EventBusConfig accepts and validates the policy.
- EventBus constructs its queue using the configured policy.
- Admission is not reported as delivery.
- Queue rejection propagates through the owning EventBus outcome path.
- No higher-level system duplicates the overflow policy.
- Package installation exposes the canonical header.
- A downstream C++20 consumer can include the header independently.

### 13.5 Concurrency and lifecycle

- Concurrent producers cannot exceed capacity.
- Close racing with admission produces one unambiguous outcome.
- Close wakes every blocked producer.
- No policy mode deadlocks when consumers stop.
- Stress tests use bounded timeouts and reproducible failure context.
- ThreadSanitizer or an equivalent race detector is used where supported.

The ordinary unit suite should remain deterministic and fast. Longer stress and sanitizer profiles should be independently selectable.

## 14. Build, packaging and public-header requirements

- The owning library is `GPlatformLevel1EventBus` and its canonical public aliases.
- The header remains under `include/GPlatform/Events/`.
- The EventBus installation rule includes the complete public Events header tree.
- The header compiles as the first project include in a C++20 translation unit.
- Consumers link the canonical EventBus target rather than compiling a private implementation.
- API/ABI changes are checked against package exports and downstream consumers.

## 15. Change-control requirements

A change to this policy must include:

1. the reason the contract needs to change;
2. affected workloads and their data-loss/backpressure semantics;
3. source/ABI compatibility assessment;
4. updated EventQueue and EventBusConfig validation tests;
5. concurrency coverage when admission or blocking behavior changes;
6. updated EventQueue and EventBus documentation;
7. review of installation and downstream package compatibility;
8. evidence distinguishing inspection, compilation, test execution, sanitizer execution, and runtime validation.

Do not claim a behavior is implemented or verified merely because it is specified here. This document is the target contract against which implementation and tests should be evaluated.

---

## 16. Related source of truth

- `EventQueuePolicy.hpp` — canonical capacity and overflow declarations.
- `EventQueue.hpp` — queue API, admission outcomes, lifecycle and metrics.
- `src/EventQueue.cpp` — operational enforcement of capacity and overflow.
- `EventPriority.hpp` — independent priority vocabulary.
- `EventBusConfig.hpp` — EventBus-level configuration and validation.
- `detail/EventBusCore.hpp` — EventBus orchestration and queue integration.
- `tests/EventQueueTests.cpp` — policy-to-queue behavior tests.
- `tests/EventConcurrencyTests.cpp` — concurrent publication and execution coverage.
- `tests/CMakeLists.txt` — test registration.
- `CMakeLists.txt` — owning library and public installation contract.
- `EventQueue.hpp.md` — complete queue runtime contract.
- `README.md` — EventBus system-level architecture and ownership.
