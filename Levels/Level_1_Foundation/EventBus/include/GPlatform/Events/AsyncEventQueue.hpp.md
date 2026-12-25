# AsyncEventQueue — Public Contract and Engineering Guide

## 1. Purpose

`AsyncEventQueue` is the asynchronous task-admission and hand-off queue exposed by the GPlatform EventBus public API. It provides a bounded, thread-safe place where producer threads can submit deferred work and consumer threads can retrieve that work without requiring producers and consumers to execute on the same call stack.

The queue is a scheduling boundary, not an execution engine:

- Producers submit callable tasks.
- The queue applies capacity, overflow, priority, and admission rules.
- Consumers wait for available work, remove a task, and execute it.
- The owner coordinates consumer threads, task execution, exceptions, cancellation, and shutdown.

The queue must not be described as creating worker threads, running callbacks itself, or guaranteeing completion merely because a task was accepted.

## 2. Ownership and architectural placement

| Concern | Owner |
|---|---|
| Public compatibility name `AsyncEventQueue` | `include/GPlatform/Events/AsyncEventQueue.hpp` |
| Queue implementation and synchronization | `EventQueue` in `EventQueue.hpp` and `src/EventQueue.cpp` |
| Capacity and overflow policy | `EventQueuePolicy` |
| Priority classification | `EventPriority` |
| Queue-level operational snapshot | `EventQueueMetricsSnapshot` |
| Event routing, asynchronous publication, and worker orchestration | EventBus / `Detail::EventBusCore` |
| Callback execution and callback failure policy | The EventBus dispatch/execution layer or the standalone queue consumer |

The queue belongs to Level 1 Foundation. Higher-level systems may depend on its public contract; the queue must not depend on editor, project, scene, rendering, or other higher-level application systems.

The public include is:

```cpp
#include <GPlatform/Events/AsyncEventQueue.hpp>
```

The implementation include that defines the underlying type is:

```cpp
#include <GPlatform/Events/EventQueue.hpp>
```

Both names live in `GPlatform::Events`.

## 3. Public type identity and compatibility

The current public header deliberately defines:

```cpp
namespace GPlatform::Events {
using AsyncEventQueue = EventQueue;
}
```

This is a type alias, not a second queue implementation and not a wrapper with separate state. An `AsyncEventQueue` and an `EventQueue` therefore have identical construction, behavior, object identity rules, ABI characteristics, and limitations.

The alias exists to communicate intent at call sites that specifically use the queue for asynchronous dispatch, while preserving one implementation and one source of truth.

### Compatibility requirements

- Keep `AsyncEventQueue` source-compatible with `EventQueue` while it remains an alias.
- Do not introduce a parallel implementation or duplicate synchronization state.
- Do not add behavior to the alias that callers cannot obtain from `EventQueue`.
- If a future design requires genuinely different semantics, treat that as an explicit API and ABI design decision. Define migration and compatibility policy before replacing the alias with a distinct class.
- Keep the alias header self-contained and installable through the EventBus public include tree.

## 4. Core responsibilities

A production-quality asynchronous queue contract has the following responsibilities:

1. **Bounded admission:** never allow accepted pending work to exceed the configured queue capacity.
2. **Thread-safe producers:** allow multiple producer threads to submit concurrently without corrupting queue state.
3. **Thread-safe consumers:** allow multiple consumer threads to wait for and retrieve work safely.
4. **Explicit backpressure:** make full, timed-out, and closed admission distinguishable.
5. **Overflow policy:** apply the configured policy deterministically when capacity is exhausted.
6. **Priority-aware selection:** select higher-priority work first while preventing indefinite starvation of older low-priority work.
7. **Lifecycle control:** wake blocked producers and consumers during closure and support either draining or non-draining shutdown.
8. **Observability:** expose bounded, low-overhead counters and queue-age/latency measurements.
9. **Separation of concerns:** return work to the consumer; do not execute arbitrary user callbacks while holding the queue mutex.
10. **Predictable failure behavior:** do not silently convert rejected or discarded work into successful delivery.

The queue is not a durable message broker. In-memory acceptance does not survive process termination.

## 5. Public API

The underlying `EventQueue` currently exposes the following API, which is also the API of the `AsyncEventQueue` alias:

```cpp
explicit EventQueue(EventQueuePolicy policy = {});

bool Push(std::function<void()> task);
bool Push(std::function<void()> task, EventPriority priority);

QueuePushStatus PushFor(
    std::function<void()> task,
    std::chrono::milliseconds timeout,
    bool critical = false,
    std::size_t* dropped = nullptr);

QueuePushStatus PushFor(
    std::function<void()> task,
    std::chrono::milliseconds timeout,
    EventPriority priority,
    std::size_t* dropped = nullptr);

bool WaitPop(std::function<void()>& task);

std::size_t Close(bool drain = true) noexcept;
std::size_t Size() const noexcept;
EventQueueMetricsSnapshot Metrics() const noexcept;
```

### 5.1 Construction

Construction accepts an `EventQueuePolicy`:

```cpp
struct EventQueuePolicy {
    std::size_t capacity = 4096;
    QueueOverflow overflow = QueueOverflow::RejectNewest;
};
```

Capacity must be greater than zero. An unknown overflow enumerator is invalid. Invalid policy construction fails with `std::invalid_argument`; callers should validate configuration before starting producer or consumer threads.

The default policy is bounded and conservative: capacity 4096 with `RejectNewest`.

### 5.2 Admission result

```cpp
enum class QueuePushStatus {
    Accepted,
    Full,
    TimedOut,
    Closed
};
```

These outcomes have distinct meanings:

| Result | Meaning | Producer action |
|---|---|---|
| `Accepted` | The task was admitted into the in-memory queue. | Treat as queue acceptance only, not task completion. |
| `Full` | Admission could not proceed under the configured non-blocking overflow behavior, or the input was invalid in the current API implementation. | Apply caller-specific rejection, shedding, or retry policy. |
| `TimedOut` | A blocking admission wait reached its timeout without capacity becoming available. | Record backpressure and decide whether a bounded retry is appropriate. |
| `Closed` | The queue no longer accepts new work. | Stop producing or route work to an explicitly owned fallback. |

A successful return from `Push` means only that `PushFor` returned `Accepted`. It does not mean that a consumer has retrieved the task, that the callable has run, or that an event subscriber has completed successfully.

The current status enum does not contain a dedicated invalid-argument value. Callers that need to distinguish invalid task input from capacity rejection should validate their inputs before calling the queue; a future API evolution may add an explicit invalid-input result without silently changing existing meanings.

### 5.3 Push

`Push(task)` submits a normal-priority task. `Push(task, priority)` submits a task with an explicit priority. Both return `true` only when admission succeeds.

The convenience overloads use an effectively unbounded timeout. This matters when the configured overflow policy is `BlockProducer`: a producer may wait until capacity becomes available or the queue closes. Do not call a potentially blocking `Push` from a latency-sensitive thread, a thread required to make consumer progress, or while holding a lock that a consumer needs.

Use `PushFor` when the caller needs a finite admission budget.

### 5.4 PushFor

`PushFor` accepts a timeout and returns the detailed admission status. The boolean overload maps `critical=true` to `EventPriority::Critical` and `critical=false` to `EventPriority::Normal`. The priority overload accepts all declared priority levels.

A finite timeout is an admission-wait limit, not an execution deadline. It does not interrupt a task after admission and does not bound the time a consumer spends running the callable.

When the optional `dropped` output is supplied, it is initialized to zero and reports how many queued tasks this admission operation displaced under `DropOldest`. It is not a cumulative metric and does not report tasks discarded by a separate `Close(false)` operation.

### 5.5 WaitPop

`WaitPop(task)` blocks until either:

- a task is available, in which case it moves one callable into `task` and returns `true`; or
- the queue is closed and no queued task remains, in which case it returns `false`.

The consumer executes the returned callable after `WaitPop` returns. The queue does not invoke it. This separation is essential: arbitrary user code must not execute while the internal queue mutex is held.

A consumer loop should stop when `WaitPop` returns false:

```cpp
std::function<void()> task;
while (queue.WaitPop(task)) {
    try {
        task();
    } catch (...) {
        // Report the failure through the owning execution/error policy.
        // A standalone queue has no event-specific retry or dead-letter policy.
    }
    task = {};
}
```

The example illustrates ownership of execution and exception handling. Production consumers should report failures through their actual diagnostics and delivery policy rather than silently swallowing them.

### 5.6 Close

`Close(drain)` permanently closes admission and wakes blocked producers and consumers.

- `Close(true)` stops new admission but preserves all already queued tasks. Consumers can continue retrieving those tasks until the queue is empty; subsequent `WaitPop` calls return false.
- `Close(false)` stops new admission and removes queued non-critical tasks. Critical tasks are retained for consumers to retrieve. The returned count is the number of tasks removed by that call.
- Repeated calls are safe. Once closed, the queue remains closed; a repeated call does not reopen it.
- Closing does not interrupt a callable already removed by a consumer.
- Closing does not join worker threads. The owner of the consumer threads must coordinate and join them.

A non-draining close is therefore not an unconditional purge: the current contract deliberately protects critical queued work. The owner must decide how retained critical tasks are consumed before destroying the queue.

### 5.7 Size and Metrics

`Size()` returns the current number of queued tasks. It does not include tasks already removed by consumers or currently executing.

`Metrics()` returns a snapshot:

| Field | Meaning |
|---|---|
| `depth` | Number of tasks currently queued. |
| `capacity` | Configured maximum queue depth. |
| `highWatermark` | Highest observed queue depth since construction. |
| `criticalDepth` | Number of currently queued Critical tasks. |
| `accepted` | Cumulative tasks admitted since construction. |
| `rejected` | Cumulative admission attempts rejected by the queue. |
| `dropped` | Cumulative queued tasks discarded by overflow or non-draining close. |
| `blockedProducers` | Cumulative count of producer paths that entered the blocking-admission branch; it is not a live waiter gauge. |
| `closed` | Whether admission has been closed. |
| `enqueueToDispatch` | Histogram snapshot for time from enqueue to successful retrieval by a consumer. |
| `oldestEventAgeMicros` | Age of the oldest currently queued task, in microseconds. |

Snapshots are observations, not synchronization primitives. Do not implement check-then-act admission logic using `Size()` or `Metrics()`; call `PushFor` and inspect its result instead.

## 6. Overflow and backpressure policies

```cpp
enum class QueueOverflow {
    RejectNewest,
    DropOldest,
    BlockProducer
};
```

### 6.1 RejectNewest

When the queue is full, reject the incoming task immediately.

Use this policy when producers can handle an explicit rejection and the queue must not discard previously accepted work. It is the default policy.

The producer must inspect the result. A rejected task was not admitted and must not be reported as delivered.

### 6.2 DropOldest

When the queue is full, remove an eligible queued task to make room for the new task.

The current implementation protects Critical tasks. Among non-critical tasks it selects from the lowest-priority class first, choosing the oldest task within that class. The displaced count is reflected in the cumulative dropped metric and, when requested, the per-call `dropped` output.

This policy is suitable only when the application explicitly permits loss of queued, non-critical work. It must not be selected for commands, persistence operations, or events whose loss would violate their delivery contract.

### 6.3 BlockProducer

When the queue is full, wait for a consumer to free capacity, for the queue to close, or for the supplied timeout to expire.

Use this policy only when producer blocking is safe and bounded by the call site. Avoid blocking while holding unrelated locks or on a thread that is responsible for consuming from the same queue.

Backpressure must propagate to the producer. A timeout or closure must remain visible; callers must not translate either into successful admission.

## 7. Priority and starvation prevention

The priority levels are ordered from highest to lowest:

1. `Critical`
2. `High`
3. `Normal`
4. `Low`
5. `Background`

The queue uses age-based priority promotion. A queued task gains one effective priority level for each 250 ms of waiting, capped at Critical. When effective priorities are equal, the older task is selected first.

This policy provides two important properties:

- urgent work is preferred when tasks have comparable waiting ages;
- an old Low or Background task can eventually outrank newly arriving Critical work, preventing indefinite starvation.

Priority is a scheduling hint, not a delivery guarantee. It does not preempt a task already executing, establish a global order across multiple queues, or guarantee ordering among independent EventBus consumers.

The priority-aging interval is an implementation policy. If it changes, update the tests and this contract together.

## 8. Thread-safety and synchronization contract

The queue is designed for concurrent producers and consumers. Its internal state, capacity checks, admission decisions, task selection, closure state, and metric counters are synchronized.

The implementation uses a mutex and condition variables to coordinate:

- consumer readiness;
- producer capacity availability;
- wake-up on closure;
- queue mutation and metrics snapshots.

The following rules govern safe use:

- A task is owned by the queue after successful admission and is moved to one consumer at retrieval.
- A task must not be executed by more than one consumer as a result of a single queue admission.
- Consumer execution occurs outside the queue's internal mutex.
- Closing wakes both blocked producers and blocked consumers.
- The queue object must outlive every thread currently calling one of its methods.
- The owner must stop and join consumer threads before destroying the queue.
- Captured references, pointers, and handles inside `std::function` remain the producer's responsibility. Queue ownership of the callable does not extend the lifetime of its captured objects.
- No callback should call back into a queue while relying on a lock held by a consumer or producer that is waiting for that callback to finish.

The queue does not provide cancellation of an already retrieved callable. If cancellation is required, it must be represented in the task payload or provided by the owning execution layer.

## 9. Lifecycle and shutdown protocol

A safe owner-managed shutdown sequence is:

1. Stop or gate upstream producers so no new application work is generated.
2. Call `Close(true)` when accepted work must be drained, or `Close(false)` only when the loss policy explicitly allows removal of non-critical queued tasks.
3. Allow consumer threads to continue calling `WaitPop`.
4. Let each consumer exit after `WaitPop` returns false.
5. Join all consumer threads.
6. Inspect final metrics and report any dropped or rejected work through the owning diagnostics path.
7. Destroy the queue only after no thread can access it.

Do not destroy the queue from a consumer while that consumer or another thread may still be using it. Do not assume `Close` is equivalent to joining, cancellation, or completion.

## 10. Relationship to EventBus asynchronous delivery

The queue is a lower-level scheduling primitive used by the EventBus dispatch architecture. EventBus owns the event semantics around it: routing, subscriber admission, per-consumer limits, callback execution, delivery results, retries, and diagnostics.

Keep these concepts distinct:

| Queue concept | EventBus concept |
|---|---|
| Task admitted | Work accepted for scheduling; not proof of subscriber delivery |
| Task retrieved | A consumer has taken responsibility for execution |
| Callable returns | The task's local execution has returned |
| Queue overflow | Scheduling capacity/backpressure outcome |
| Event delivery result | Event/subscriber-level outcome governed by EventBus |
| Queue close | Queue admission and retrieval lifecycle |
| EventBus shutdown | Coordinated shutdown of routing, dispatch, consumers, and owned workers |

Do not bypass EventBus routing, access checks, schema validation, subscriber quotas, failure handling, or delivery guarantees by placing arbitrary subscriber callbacks directly into a queue. The queue must remain an implementation detail or an explicitly owned primitive, not a second event-routing API.

A queue's in-memory acceptance is not durable persistence and does not provide at-least-once or exactly-once delivery. Those guarantees require the appropriate EventBus persistence, outbox, acknowledgement, retry, and recovery mechanisms.

## 11. Error handling and observability

The queue reports admission outcomes and operational metrics. It does not know the semantic meaning of a task and cannot decide whether a failed callable should be retried, dead-lettered, compensated, or ignored.

The owner must:

- record rejected and timed-out submissions with enough context to identify the producer and workload;
- distinguish queue overflow from queue closure;
- surface intentional drops and non-draining shutdown losses;
- measure queue depth, high-water mark, oldest age, and enqueue-to-retrieval latency;
- record task execution failures outside the queue;
- avoid logging sensitive task payloads or captured state;
- apply rate limits to repeated overload diagnostics;
- alert on sustained saturation rather than treating a single full observation as proof of a system failure.

Metrics should be interpreted together. A high depth with rising oldest age indicates backlog; a high rejection count indicates producer demand exceeded the configured admission policy; a high enqueue-to-dispatch latency indicates delayed consumer retrieval. Queue metrics alone do not reveal callback execution duration or end-to-end event latency.

## 12. Performance and resource requirements

A production queue should preserve these engineering properties:

- bounded pending task count;
- no unbounded internal retry or wait list;
- move-based transfer of callable ownership;
- minimal work while holding the queue mutex;
- no arbitrary user callback execution under the queue mutex;
- wake-up behavior that does not require busy polling;
- predictable memory use for queue bookkeeping, while recognizing that captured callable state is externally owned and can vary in size;
- metrics collection that does not turn the queue into a high-contention diagnostics bottleneck.

Capacity is a task-count limit, not a byte limit. A small number of tasks can still retain large captured objects. Systems that enqueue variable or large payloads should enforce payload-size and memory budgets at the producer or owning EventBus layer.

Do not increase capacity as the only response to overload. Capacity absorbs bursts; it does not repair a permanently slower consumer.

## 13. Security and trust boundaries

A callable is executable code. The queue is intended for trusted in-process producers and consumers, not for deserializing or executing arbitrary code supplied by an external peer.

- Validate external event data before it is transformed into an internal task.
- Do not place secrets or sensitive payloads in task names, diagnostics, or metrics labels.
- Avoid capturing raw pointers to objects whose lifetime is not guaranteed through execution.
- Apply authorization and tenant/workspace/project routing before scheduling protected subscriber work.
- Keep network authentication, event schema validation, and payload security in their owning EventBus boundaries.
- Treat queue capacity and blocking policy as denial-of-service controls: untrusted producers must not be able to monopolize admission or indefinitely block critical threads.

## 14. Usage examples

### 14.1 Bounded queue with explicit rejection

```cpp
#include <GPlatform/Events/AsyncEventQueue.hpp>

using namespace GPlatform::Events;

AsyncEventQueue queue({256, QueueOverflow::RejectNewest});

const auto status = queue.PushFor(
    [] {
        // Perform bounded, non-blocking application work.
    },
    std::chrono::milliseconds{0},
    EventPriority::Normal);

if (status != QueuePushStatus::Accepted) {
    // Record backpressure or apply an explicit caller-owned policy.
}
```

### 14.2 Priority-aware producer

```cpp
const auto status = queue.PushFor(
    [] {
        // Process urgent internal work.
    },
    std::chrono::milliseconds{50},
    EventPriority::High);

switch (status) {
case QueuePushStatus::Accepted:
    break;
case QueuePushStatus::Full:
case QueuePushStatus::TimedOut:
    // The task was not admitted. Report or retry according to policy.
    break;
case QueuePushStatus::Closed:
    // The owner is shutting down. Stop producing.
    break;
}
```

### 14.3 Consumer and graceful drain

```cpp
void Consume(AsyncEventQueue& queue)
{
    std::function<void()> task;
    while (queue.WaitPop(task)) {
        // Execute outside the queue's internal synchronization.
        task();
        task = {};
    }
}

// Owner shutdown:
queue.Close(true);
// Join every thread running Consume(queue) before queue destruction.
```

For production code, wrap task execution in the owning exception-reporting boundary. The queue itself cannot infer a task's retry or dead-letter semantics.

## 15. Build, installation, and test ownership

The implementation is part of the `GPlatformLevel1EventBus` static library and is exported through the EventBus package as `GPlatform::Events`. The public `include/GPlatform/Events` directory is installed as part of the package, so the alias header must remain in that directory and compile for downstream consumers.

Relevant build options:

| Option | Purpose |
|---|---|
| `GPLATFORM_EVENTS_BUILD_TESTS` | EventBus unit and integration tests |
| `GPLATFORM_EVENTS_BUILD_STRESS_TESTS` | Concurrency/stress coverage |
| `GPLATFORM_EVENTS_BUILD_BENCHMARKS` | Optional performance benchmarks |
| `GPLATFORM_EVENTS_SANITIZER` | `NONE`, `ADDRESS`, `THREAD`, or `UNDEFINED`, subject to compiler/platform support |

The direct queue regression suite is `EventQueueTests`, registered as `GPlatform.Events.EventQueueTests`. It covers bounded rejection, drop-oldest behavior, blocking producer wake-up, close behavior, priority-aware eviction, and priority aging under a replenished Critical workload.

A standalone EventBus configure/build/test sequence can be run with a supported C++20 toolchain, CMake 3.20 or newer, Threads, and OpenSSL 3.0 or newer:

```sh
cmake -S Levels/Level_1_Foundation/EventBus \
  -B build/eventbus \
  -DGPLATFORM_EVENTS_BUILD_TESTS=ON

cmake --build build/eventbus --config Release

ctest --test-dir build/eventbus -C Release \
  -R 'GPlatform\\.Events\\.EventQueueTests' --output-on-failure
```

The repository's full build may impose additional platform requirements. A successful configure or compile is not a substitute for executing the queue test. Concurrency sanitizer runs should be performed where the compiler and platform support them.

## 16. Required regression coverage

Changes to the queue implementation or its public contract should preserve or add tests for:

- default policy and custom positive capacity;
- rejection when full under `RejectNewest`;
- each overflow policy at capacity boundaries;
- preservation of Critical work during eviction and non-draining close;
- exact dropped counts and cumulative metrics;
- finite timeout, zero timeout, and closure while a producer is blocked;
- multiple concurrent producers and consumers;
- no duplicate retrieval of one admitted task;
- FIFO selection among tasks with equal effective priority;
- priority promotion at the aging boundary and starvation prevention;
- close while empty, close while populated, repeated close, and drain after close;
- consumer wake-up after close;
- metrics consistency under concurrent admission and retrieval;
- queue destruction only after all accessing threads have stopped;
- exception behavior in the consumer execution boundary.

Tests must use bounded waits and deterministic synchronization where possible. Avoid relying on arbitrary sleeps as the only proof of a concurrency property.

## 17. Non-goals and guarantees that must not be implied

The queue does not, by itself, provide:

- worker-thread creation or thread-pool ownership;
- callback execution, callback result collection, or exception policy;
- cancellation or preemption of running tasks;
- durable storage or crash recovery;
- network transport or cross-process communication;
- event routing, subscriber authorization, or schema validation;
- exactly-once, at-least-once, or transactional delivery;
- a global ordering guarantee across multiple queues or consumers;
- a byte-accurate memory quota;
- automatic retry of rejected tasks;
- automatic joining of consumer threads.

Any such capability must be supplied and documented by the owning layer that actually implements it.

## 18. Change checklist

Before changing `AsyncEventQueue`, `EventQueue`, or their contract, verify:

- [ ] There is still one authoritative queue implementation.
- [ ] The public alias remains source-compatible or a deliberate migration is documented.
- [ ] Capacity and overflow outcomes are explicit and tested.
- [ ] Blocking behavior cannot deadlock a producer/consumer dependency.
- [ ] Priority selection and starvation behavior are deterministic.
- [ ] Close wakes waiters and has documented drain semantics.
- [ ] No user callable runs while the queue mutex is held.
- [ ] Metrics distinguish cumulative counters from live gauges.
- [ ] EventBus delivery semantics are not confused with queue admission.
- [ ] Public headers remain self-contained and installed.
- [ ] Tests are registered in the owning EventBus test target.
- [ ] Documentation, implementation, and tests describe the same contract.

## 19. Source map

| Path | Responsibility |
|---|---|
| `include/GPlatform/Events/AsyncEventQueue.hpp` | Public asynchronous queue compatibility alias |
| `include/GPlatform/Events/EventQueue.hpp` | Queue API, state, metrics snapshot, and synchronization declarations |
| `include/GPlatform/Events/EventQueuePolicy.hpp` | Capacity and overflow policy |
| `include/GPlatform/Events/EventPriority.hpp` | Priority levels |
| `src/EventQueue.cpp` | Admission, selection, closure, and metrics implementation |
| `tests/EventQueueTests.cpp` | Queue behavior and regression tests |
| `tests/CMakeLists.txt` | Test executable and CTest registration |
| `CMakeLists.txt` | EventBus library, options, public includes, dependencies, and package installation |
| `README.md` | System-level EventBus architecture and integration contract |

---

**Contract summary:** `AsyncEventQueue` is the asynchronous-use name for GPlatform's single bounded, thread-safe `EventQueue` implementation. It admits work, applies backpressure and priority policy, and hands tasks to consumers. Execution, delivery guarantees, retries, persistence, and worker lifecycle remain responsibilities of the owning execution/EventBus layer.
