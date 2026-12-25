# EventQueue.hpp — Target Contract and Engineering Specification

> **Document type:** Normative target-contract specification  
> **Status:** Describes the required public contract and product-quality behavior; it is not a claim that every requirement is already implemented or verified.  
> **Owning level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Canonical public header:** `include/GPlatform/Events/EventQueue.hpp`  
> **Implementation owner:** `src/EventQueue.cpp`  
> **Primary tests:** `tests/EventQueueTests.cpp`, `tests/EventConcurrencyTests.cpp`  
> **Language baseline:** C++20  
> **Scope:** Bounded in-process task admission, backpressure, overflow, priority-aware retrieval, queue lifecycle, synchronization, and queue-local observability.

---

## 1. Purpose and architectural position

`EventQueue` is the bounded, thread-safe admission and hand-off primitive used by EventBus execution paths. It accepts deferred callable work from producers and transfers each accepted callable to one consumer for execution.

The queue is a scheduling boundary. It is not a worker pool, callback executor, event router, durable broker, retry engine, or subscriber registry.

Its contract must make five things unambiguous:

1. whether a task was admitted;
2. what happens when capacity is exhausted;
3. which queued task is selected next;
4. what closure means for producers, consumers, and pending work;
5. what the queue's metrics measure and what they do not measure.

The queue must remain small enough to serve as a foundational primitive. Event-specific policy belongs to EventBus and its delivery components, not inside this class.

## 2. Ownership and responsibility boundaries

| Concern | Canonical owner |
|---|---|
| Queue object, pending callable ownership, synchronization, admission and retrieval | `EventQueue` |
| Capacity and overflow configuration | `EventQueuePolicy` |
| Overflow mode vocabulary | `QueueOverflow` in `EventQueuePolicy.hpp` |
| Priority vocabulary and stable ordering meaning | `EventPriority` in `EventPriority.hpp` |
| Queue-local metric value type | `EventQueueMetricsSnapshot` |
| Latency histogram primitive | `EventLatencyHistogram` / `EventLatencyHistogramSnapshot` in `EventMetrics.hpp` |
| Event routing, subscriber selection and publication semantics | `EventBus` / `Detail::EventBusCore` |
| Worker-thread creation, execution loop and joining | The owning dispatcher/execution component |
| Callback exception handling, retry, dead-letter and durable delivery | EventBus delivery/failure/recovery components |
| Process-wide job scheduling | Level 1 JobSystem, not EventQueue |

The queue may depend only on lower-level standard-library facilities and the EventBus foundational contracts it directly consumes. It must not depend on Level 2 project/asset systems, Level 3 scenes, Level 5 rendering, Level 6 game runtime, Level 7 audio, Level 10 Studio, or Level 11 automation.

No higher-level component may create a shadow queue implementation merely to obtain slightly different admission semantics. A genuinely different queue contract requires a separately named abstraction, a documented owner, and an explicit compatibility decision.

## 3. Non-goals and guarantees that must not be implied

The queue does not:

- create, own, or join worker threads;
- execute a callable inside `Push`, `PushFor`, or `WaitPop`;
- guarantee that an accepted callable will complete;
- guarantee exactly-once event delivery;
- persist pending tasks across process termination;
- serialize a `std::function` or make its captures durable;
- provide event schema validation, authorization, routing, or subscriber fan-out;
- retry failed callables or move them to a dead-letter store;
- preempt a callable already retrieved by a consumer;
- establish a global order across separate queues or processes;
- make raw pointers, references, or handles captured by a callable live longer;
- provide cancellation of a callable after a consumer has taken ownership.

Acceptance means only that the queue took responsibility for retaining the callable in memory until it is retrieved or discarded under the selected lifecycle/overflow policy.

Durability and delivery guarantees must be implemented by the owning EventBus persistence and delivery layers. They must never be inferred from this in-memory queue.

## 4. Public contract surface

The public API is intentionally narrow:

```cpp
namespace GPlatform::Events {

enum class QueuePushStatus {
    Accepted,
    Full,
    TimedOut,
    Closed
};

struct EventQueueMetricsSnapshot {
    std::size_t depth = 0;
    std::size_t capacity = 0;
    std::size_t highWatermark = 0;
    std::size_t criticalDepth = 0;

    std::uint64_t accepted = 0;
    std::uint64_t rejected = 0;
    std::uint64_t dropped = 0;
    std::uint64_t blockedProducers = 0;

    bool closed = false;
    EventLatencyHistogramSnapshot enqueueToDispatch{};
    std::uint64_t oldestEventAgeMicros = 0;
};

class EventQueue final {
public:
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
};

}
```

This listing describes the public shape, not a requirement to expose private storage or synchronization details. The implementation must preserve the public namespace, header path, type identity, and source/ABI compatibility policy established by the project.

### 4.1 Construction and policy validation

The queue receives an immutable policy for its lifetime:

```cpp
enum class QueueOverflow {
    RejectNewest,
    DropOldest,
    BlockProducer
};

struct EventQueuePolicy {
    std::size_t capacity = 4096;
    QueueOverflow overflow = QueueOverflow::RejectNewest;
};
```

Required rules:

- Capacity is strictly positive.
- The overflow enumerator must be one of the declared values.
- Invalid configuration fails construction explicitly; it must not silently fall back to defaults.
- The effective policy is fixed for the queue lifetime. Changing capacity or overflow behavior requires a separately designed reconfiguration operation with defined concurrency semantics.
- The default is bounded and non-lossy with respect to already accepted pending tasks: capacity 4096 and `RejectNewest`.
- The policy is copied into the queue and must not retain a reference to caller-owned configuration memory.

Construction failure must occur before the object is published to producer or consumer threads.

### 4.2 Admission status semantics

| Status | Normative meaning |
|---|---|
| `Accepted` | The callable has been moved into the queue and occupies one capacity slot. |
| `Full` | Admission did not occur because the queue was full under a non-blocking policy, or the supplied task/priority/timeout input was invalid under the current API's representable outcomes. |
| `TimedOut` | A blocking admission attempt did not obtain capacity before its finite timeout elapsed. |
| `Closed` | The queue had entered the closed state before the admission could commit. |

The result must describe the final admission decision made while holding the queue's synchronization boundary. A producer must never infer acceptance from a prior `Size()` or `Metrics()` snapshot.

The existing status vocabulary has no dedicated invalid-input result. Until an explicit compatible status is introduced, callers that require invalid-input diagnostics must validate task, timeout, and priority before calling the queue. The implementation must not relabel invalid input as accepted.

`Push` returns true if and only if its corresponding admission result is `Accepted`. It is a convenience API, not a delivery acknowledgement.

### 4.3 Push and PushFor

- `Push(task)` submits a Normal-priority callable.
- `Push(task, priority)` submits a callable at the supplied priority.
- `PushFor` returns the detailed admission outcome.
- The boolean `critical` overload is a compatibility/convenience form: true maps to Critical and false maps to Normal.
- A finite timeout limits only the time spent waiting for admission. It does not limit queue residence time or callable execution time.
- A zero timeout means do not wait for capacity.
- A negative timeout is invalid and must fail without modifying queue contents.
- The optional per-call dropped output is initialized to zero before the admission attempt and reports only the number of queued tasks displaced by that attempt.
- A null callable is never admitted.
- A priority value outside the declared domain is never admitted.

The unbounded convenience behavior of `Push` under `BlockProducer` must be treated as potentially blocking indefinitely until capacity becomes available or closure wakes the producer. Callers must not use it while holding locks needed by consumers, on latency-critical/UI threads, or from a thread whose progress is required to free the same queue.

### 4.4 WaitPop and transfer of ownership

`WaitPop(task)` waits until a task is available or the queue is closed and empty.

- On success, exactly one consumer obtains ownership of one callable and the function returns true.
- On terminal closed-and-empty state, it returns false.
- It must not return false while a task remains eligible for retrieval.
- The callable is moved to the output object; it is not invoked by the queue.
- The callable must be executed after `WaitPop` returns, outside the queue mutex.
- The consumer owns exception handling and must route failures through its actual execution/delivery policy.
- After successful retrieval, the queue no longer counts that task in `Size()` or queue depth.

The output parameter's state on a false return must be explicitly documented and tested. The preferred contract is to leave it empty so callers cannot accidentally execute stale work.

A typical consumer loop is:

```cpp
std::function<void()> task;
while (queue.WaitPop(task)) {
    try {
        task();
    } catch (...) {
        // Report through the owning execution and diagnostics policy.
    }
    task = {};
}
```

The example is illustrative. Production code must not silently discard exceptions.

## 5. Capacity, overflow and backpressure

The queue must enforce the invariant:

```text
0 <= queued task count <= configured capacity
```

The capacity bounds pending tasks only. It does not bound the number of producers blocked outside the queue, the number of tasks already retrieved, or the number of tasks currently executing.

### 5.1 RejectNewest

When full, reject the incoming callable immediately.

- Existing accepted tasks remain untouched.
- The incoming callable is not retained.
- The producer receives `Full`.
- The rejection is counted exactly once.
- No implicit retry or fallback occurs.

This is the default policy and is appropriate when producers can explicitly handle admission failure.

### 5.2 DropOldest

When full, select one eligible pending task for displacement, then admit the new callable atomically with respect to other producers and consumers.

The target policy must:

1. protect Critical tasks from ordinary overflow displacement;
2. prefer displacing the lowest-importance eligible priority class;
3. choose the oldest task within the selected class;
4. use a deterministic tie-break rule;
5. reject the new callable if no eligible task can be displaced;
6. account for the displaced task in both cumulative metrics and the per-call output;
7. never destroy or invoke the displaced callable while holding the mutex if its destructor could execute user-controlled captured-object destruction with re-entrant behavior.

The last rule requires careful implementation: move the displaced callable to a local object under the lock, complete the queue mutation, release the lock, then allow its destruction. The exact mechanism must preserve exception safety and queue invariants.

This policy explicitly permits loss of eligible pending work. It is unsuitable for commands, persistence operations, or events whose contract requires every accepted item to be retained until consumption.

### 5.3 BlockProducer

When full, the producer waits for capacity, closure, or timeout.

- The wait must use a predicate to tolerate spurious wakeups.
- Capacity must be rechecked under the mutex before committing admission.
- Closure must wake every blocked producer.
- A finite timeout must return `TimedOut` only if admission did not commit before the deadline.
- A producer awakened by closure must return `Closed`.
- Multiple producers racing for one freed slot must not over-admit.
- No queue mutex may be held while the producer is suspended on the condition variable.

The implementation must avoid lost wakeups and must not rely on notification count as a capacity count.

## 6. Priority-aware selection and fairness

The canonical priority order is:

| Priority | Numeric value | Relative importance |
|---|---:|---|
| `Critical` | 0 | Highest |
| `High` | 1 | High |
| `Normal` | 2 | Default |
| `Low` | 3 | Low |
| `Background` | 4 | Lowest |

The numeric convention is that a smaller value represents greater importance. Priority is a scheduling preference, not a delivery guarantee or a permission to bypass validation, security, or capacity limits.

### 6.1 Selection order

When several tasks are pending:

1. compare their effective scheduling priority;
2. select the most important effective priority;
3. break ties by enqueue time (FIFO);
4. use a stable deterministic final tie-break if timestamp resolution is insufficient.

Selection must not depend on pointer addresses, unspecified container iteration order, or thread scheduling luck.

### 6.2 Aging and starvation resistance

The scheduler must prevent a continuous stream of new high-priority tasks from starving older Low or Background tasks forever.

The current queue policy uses age-based promotion at a 250 ms interval. The intended contract is:

- enqueue time is captured from a monotonic clock when admission commits;
- effective priority may improve as a task waits;
- promotion is capped at Critical;
- the original priority remains unchanged and observable;
- equal effective priorities are resolved FIFO;
- aging affects selection only, not event identity or serialized event metadata.

The aging interval is a policy constant, not a wall-clock deadline. It must be centralized, tested at boundary values, and changed only together with the associated contract and tests. If the algorithm changes, the new policy must retain a provable starvation bound under its stated assumptions.

Priority aging does not preempt work already executing and does not establish ordering across independent queues.

## 7. Lifecycle and shutdown semantics

The queue has a one-way lifecycle:

```text
Open  ->  Closed
```

There is no implicit reopen operation. A new operational lifecycle requires a new queue instance.

### 7.1 Close(true): graceful drain

- Atomically transition to Closed.
- Reject all subsequent admissions.
- Wake all blocked producers and consumers.
- Preserve all tasks already accepted and pending.
- Allow consumers to retrieve the pending tasks until empty.
- Return false from `WaitPop` only after the closed queue becomes empty.

This mode is the default graceful-shutdown path.

### 7.2 Close(false): non-draining close

The target contract must define the fate of every priority class explicitly. The current product policy protects queued Critical work and removes eligible non-Critical work. The normative behavior is therefore:

- transition to Closed and reject new admissions;
- remove queued non-Critical tasks;
- retain queued Critical tasks for consumers to retrieve;
- return the number of tasks removed by the transition;
- account removed work as dropped/cancelled according to the owning metric vocabulary;
- wake all blocked producers and consumers.

Retained Critical tasks are still volatile in-memory work. Their retention does not make them durable and does not promise execution if the owner destroys the queue before consumers drain them.

### 7.3 Idempotency and concurrent close

- The first successful close transition determines the shutdown mode.
- Repeated close calls are safe and do not reopen the queue.
- A later call with a different drain argument must not silently reinterpret the already completed transition.
- Concurrent close calls must produce one coherent final state.
- The returned removal count must be well-defined for repeated calls (zero after the transition has already been applied).
- A close racing with admission must linearize so each producer receives either Accepted before closure or Closed after closure, never an ambiguous partial admission.
- A close racing with retrieval must not duplicate or lose a task beyond the selected drain policy.

The owner of worker threads remains responsible for stopping its production sources, consuming retained work as required, and joining all workers before destroying the queue.

## 8. Thread-safety, ownership and re-entrancy

All shared queue state is protected by the queue's synchronization mechanism. Public methods may be called concurrently unless a method's contract explicitly states otherwise.

Required invariants:

- A successful admission transfers callable ownership to the queue.
- A successful retrieval transfers that callable to exactly one consumer.
- A callable is never returned to two consumers.
- Capacity checks and queue mutation are one atomic critical section.
- Close and admission have a well-defined linearization order.
- Queue state and queue-local counters are observed consistently by `Metrics()`.
- User callables are never invoked while the queue mutex is held.
- Destruction of displaced or discarded callables should occur outside the mutex wherever their captured-object destructors may be user-controlled or re-entrant.
- Condition-variable waits always use predicates.
- Notifications occur after state transitions that satisfy the corresponding wait predicate.
- No method may access the object after its lifetime ends.

The queue object must outlive every thread currently executing one of its methods. The owner must stop and join consumers and ensure producers have exited before destruction.

The queue does not own the objects captured by reference or raw pointer in a callable beyond the callable's own stored captures. Producers must use value captures, shared ownership, weak ownership, or another explicit lifetime strategy as appropriate.

### 8.1 Locking discipline

The implementation must document the mutex as the sole owner of queue structure, closure state, admission counters, and high-watermark updates unless a future design explicitly introduces a different synchronization model.

- Do not call external observers, logging sinks, exporters, or arbitrary callbacks under the queue lock.
- Do not acquire unrelated subsystem locks while holding the queue lock.
- Do not make calls into EventBusCore while holding the queue lock.
- Keep critical sections limited to state inspection and mutation.
- Ensure exception paths preserve invariants and release locks through RAII.

### 8.2 Exception safety

- Invalid policy construction fails before publication of the object.
- Admission either commits fully or leaves queue contents and counters in a coherent state.
- A failed allocation must not increment accepted or leave a partially inserted entry.
- Retrieval transfers ownership exactly once.
- Metric snapshot creation must not mutate queue state.
- `Close` is noexcept and must not perform operations that can propagate exceptions.
- If a callable's destruction may throw, the system must respect C++ destructor/noexcept rules and must not rely on throwing destructors for control flow.

## 9. Queue-local observability

`Metrics()` returns a value snapshot, not a live view or synchronization primitive.

| Field | Required meaning |
|---|---|
| `depth` | Number of pending callables currently held by the queue. |
| `capacity` | Configured maximum pending depth. |
| `highWatermark` | Maximum observed pending depth since construction. |
| `criticalDepth` | Number of pending tasks whose original priority is Critical. |
| `accepted` | Cumulative successful admissions. |
| `rejected` | Cumulative admission attempts rejected by closure, capacity, timeout, or invalid input according to the metric policy. |
| `dropped` | Cumulative accepted pending tasks later displaced or removed by overflow/non-draining close. |
| `blockedProducers` | A clearly defined count of producer paths that entered blocking admission; it must not be misrepresented as a live waiter gauge. |
| `closed` | Whether the queue has completed its one-way transition to Closed. |
| `enqueueToDispatch` | Histogram of elapsed monotonic time from successful enqueue commit to successful consumer retrieval. |
| `oldestEventAgeMicros` | Age of the oldest currently pending entry at snapshot time, in microseconds. |

Metrics must use monotonic time for durations. Counters must have documented reset/lifetime semantics and must not wrap silently in a way that invalidates operational interpretation.

The histogram records queue residence until retrieval, not callback execution duration or end-to-end event delivery latency. Those belong to the dispatcher and EventBus metrics.

A snapshot is suitable for diagnostics and monitoring. It must not be used for check-then-act admission, because another producer or consumer may change the queue immediately after the snapshot.

The term `blockedProducers` must remain precise. If operators need the number of producers currently waiting, expose a separately named live gauge rather than changing the meaning of the cumulative counter.

## 10. Time, ordering and measurement rules

- Use `std::chrono::steady_clock` for enqueue timestamps, wait deadlines, aging and latency measurements.
- Do not use wall-clock time for queue ordering or timeout correctness.
- Capture enqueue time at the admission commit point, not before a potentially long blocking wait.
- Use one consistent timestamp per selection decision so all entries are compared against the same observation time.
- Define duration conversion and rounding consistently.
- Clamp negative/zero elapsed values safely when converting to unsigned metric values.
- Avoid overflow in age-to-promotion calculations and integer conversions.
- Keep the queue's scheduling algorithm deterministic for a fixed queue state and observation time.

## 11. Security and robustness

Although the queue is in-process, it is a resource-exhaustion boundary.

- Capacity must be finite and validated.
- Blocking admission must be an explicit policy, not an accidental unbounded wait hidden from callers.
- Producers must receive observable rejection/timeout/closure outcomes.
- A Critical priority must not bypass admission limits, access control, schema validation, or resource quotas.
- The queue must not log callable contents, captured data, secrets, or user payloads.
- Metrics must not expose event payloads or high-cardinality sensitive identifiers.
- A caller must not be able to create an unbounded queue by passing zero capacity.
- Malformed enum values and invalid timeouts must be rejected safely.
- The queue must not interpret an accepted callable as trusted code; execution policy belongs to the consumer/owner.

## 12. Integration with EventBus

The queue is an internal execution primitive consumed by the EventBus orchestration layer.

The integration must preserve these boundaries:

- EventBus decides which event deliveries become queued work.
- EventQueue decides whether a callable can be admitted and which pending callable is retrieved next.
- The dispatcher owns worker execution and callback invocation.
- The failure handler owns callback failure classification.
- Retry scheduling owns retry timing and resubmission.
- Dead-letter and persistence components own durable failure records and recovery.
- EventMetrics aggregates broader delivery and system-level measurements.

The queue must not implement subscriber lookup, middleware execution, schema handling, durable outbox acknowledgement, network transport, or replay logic.

A queue admission result must be translated by the caller into the appropriate EventBus-level outcome. In particular, `Accepted` must not be reported as Delivered, and `Full`, `TimedOut`, or `Closed` must not be hidden as successful publication.

## 13. Required verification strategy

Tests must verify public behavior and invariants rather than private container layout.

### 13.1 Construction and input validation

- default construction uses the documented bounded policy;
- zero capacity is rejected;
- unknown overflow policy is rejected;
- null callable is rejected;
- negative timeout is rejected;
- every valid priority is accepted;
- invalid priority representations are rejected without undefined behavior;
- invalid inputs do not mutate queue contents.

### 13.2 Capacity and overflow

- depth never exceeds capacity under concurrent producers;
- RejectNewest preserves previously accepted tasks;
- DropOldest selects the documented eligible victim;
- Critical tasks are protected according to the stated policy;
- DropOldest rejects when no eligible victim exists;
- per-call dropped output is initialized and accurate;
- cumulative accepted/rejected/dropped counters match the operations;
- BlockProducer resumes after a consumer frees capacity;
- finite BlockProducer timeout returns TimedOut;
- closure wakes blocked producers with Closed.

### 13.3 Priority and fairness

- Critical precedes High, Normal, Low and Background when effective priority differs;
- FIFO is preserved for equal effective priority;
- aging promotes older low-priority work according to the defined interval;
- aging does not mutate original priority;
- a sustained stream of new high-priority work does not starve older low-priority work under the documented assumptions;
- tie-breaking remains deterministic.

### 13.4 Consumer and lifecycle behavior

- multiple consumers never retrieve one admission more than once;
- WaitPop blocks while open and empty;
- WaitPop wakes after admission;
- Close(true) rejects new work and permits all pending work to drain;
- Close(false) removes and counts the documented classes while retaining Critical work;
- closed-and-empty WaitPop returns false;
- repeated and concurrent Close calls are idempotent;
- close racing with Push has a single observable outcome;
- close wakes all blocked producers and consumers;
- already retrieved callables are unaffected by queue closure.

### 13.5 Metrics and time

- depth, capacity and high-watermark are correct;
- criticalDepth reflects currently pending Critical tasks;
- cumulative counters match the documented lifetime semantics;
- blockedProducers is not confused with a live waiter count;
- enqueue-to-retrieval histogram increments only for successful retrievals;
- oldest age uses monotonic elapsed time and is zero for an empty queue;
- snapshots do not mutate queue state.

### 13.6 Concurrency and stress

- many producers and consumers operate without data races or duplicate retrieval;
- producer contention never exceeds capacity;
- shutdown under producer/consumer contention terminates without deadlock;
- repeated open-use-close-destroy cycles preserve lifetime safety;
- long-running mixed-priority load exercises starvation resistance;
- ThreadSanitizer or an equivalent race detector is used where supported;
- stress tests have bounded timeouts and report reproducible failure context.

The ordinary unit suite must remain deterministic and fast. Longer stress, sanitizer and performance profiles must be separately selectable and must not be silently run as part of every default build.

## 14. Build, packaging and compatibility

- `EventQueue.cpp` must remain part of the owning EventBus library target.
- The public header must be included in the EventBus install/export surface.
- Consumers must link the canonical EventBus target rather than compiling a private copy of the implementation.
- The public header must be self-contained and compile as the first include in a translation unit.
- The implementation must follow the repository's C++20, warning, formatting and platform conventions.
- Tests must be registered under the EventBus test target and must execute with assertions enabled.
- Any public API, enum, metric-field, or ABI change must be checked against EventBus consumers, compatibility tests, package exports and downstream builds.
- Do not add a second public queue header or duplicate implementation to work around this contract.

## 15. Operational guidance for callers

Choose policy based on the semantics of the work, not merely throughput:

| Workload | Recommended policy | Reason |
|---|---|---|
| Commands or state changes that must not be silently discarded | RejectNewest or bounded BlockProducer with explicit caller recovery | Preserves visibility of admission failure. |
| Best-effort telemetry or replaceable background refresh work | DropOldest only when loss is explicitly acceptable | Bounds memory while shedding stale eligible work. |
| Producer can safely slow down and has a finite budget | BlockProducer through PushFor | Propagates backpressure without an unbounded wait. |
| UI/render/frame-critical producer | Non-blocking admission with explicit rejection handling | Avoids stalling a latency-sensitive thread. |
| Durable business/event delivery | EventBus persistence/outbox path, not EventQueue alone | In-memory queue acceptance is not durability. |

Never use `Size()` followed by `Push()` as a reservation protocol. Never execute the returned callable while holding an application lock that can create a lock cycle with producers or other consumers.

## 16. Change-control requirements

A change to EventQueue must include:

1. a documented reason and owning-system justification;
2. an explicit statement of whether public source or ABI compatibility changes;
3. updated deterministic unit tests;
4. concurrency or stress coverage when synchronization, admission, selection or shutdown changes;
5. updated metrics semantics if counters or histograms change;
6. review of EventBus dispatcher integration and all callers;
7. review of CMake registration, installation and package exports;
8. evidence distinguishing source inspection, compilation, test execution, sanitizer execution and runtime validation.

Do not claim that a behavior is implemented or verified merely because it is specified here. This document is the target contract against which implementation and tests should be evaluated.

---

## 17. Related source of truth

- `EventQueue.hpp` — public queue type and API.
- `src/EventQueue.cpp` — queue implementation.
- `EventQueuePolicy.hpp` — capacity and overflow policy.
- `EventPriority.hpp` — priority levels and their shared meaning.
- `EventMetrics.hpp` — latency histogram primitives and broader EventBus metrics.
- `AsyncEventQueue.hpp` — compatibility alias to the same queue implementation.
- `tests/EventQueueTests.cpp` — queue behavior tests.
- `tests/EventConcurrencyTests.cpp` — concurrent queue/EventBus execution coverage.
- `CMakeLists.txt` and `tests/CMakeLists.txt` — library, test and package registration.
- `README.md` — EventBus system-level architecture and ownership.
