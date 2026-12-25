# EventQueue.cpp — Normative Implementation Contract and Engineering Specification

> **Document type:** Normative target-state specification for the implementation translation unit.
>
> **Status:** This document defines what `src/EventQueue.cpp` is required to be. It is not a statement that the current implementation already satisfies every requirement, nor evidence that the requirements have been tested.
>
> **Owning level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Canonical implementation:** `Levels/Level_1_Foundation/EventBus/src/EventQueue.cpp`  
> **Public contract:** `include/GPlatform/Events/EventQueue.hpp`  
> **Policy contract:** `include/GPlatform/Events/EventQueuePolicy.hpp`  
> **Priority contract:** `include/GPlatform/Events/EventPriority.hpp`  
> **Primary verification:** `tests/EventQueueTests.cpp`, `tests/EventConcurrencyTests.cpp`  
> **Language baseline:** C++20

---

## 1. Purpose and architectural position

`EventQueue.cpp` is the operational implementation of the bounded, in-process task queue declared by `EventQueue.hpp`. It owns the mechanics that turn the public queue contract into synchronized state transitions: validating queue construction, admitting callable work, applying backpressure and overflow policy, selecting pending work, closing the queue, and reporting queue-local measurements.

The queue is a hand-off boundary between producers and the component that owns consumer execution. It stores deferred `std::function<void()>` objects. It does not execute them.

The implementation must make these decisions precise and observable:

1. whether a producer's task was admitted;
2. whether capacity pressure rejects, displaces, or blocks the incoming task;
3. which pending task is transferred to a consumer next;
4. how age-based priority promotion affects selection;
5. what each close mode does to pending tasks and blocked threads;
6. when callable ownership changes from producer to queue to consumer;
7. what each metric counts and over what lifetime.

The source file must remain a focused implementation unit. Its quality is measured by correctness of its invariants, synchronization, exception safety, and lifecycle semantics, not by the amount of code it contains.

## 2. Ownership and responsibility boundaries

| Responsibility | Canonical owner |
|---|---|
| Public queue API and private queue state declaration | `EventQueue.hpp` |
| Capacity and overflow vocabulary | `EventQueuePolicy.hpp` |
| Priority vocabulary | `EventPriority.hpp` |
| Queue admission, overflow, selection, closure and queue-local snapshots | `EventQueue.cpp` |
| Latency histogram primitive | `EventMetrics.hpp` |
| Worker creation, worker loop, execution and joining | `detail::DispatchEngine` |
| Event publication, subscriber selection and orchestration | `detail::EventBusCore` |
| Callback invocation and callback exception classification | Owning dispatch/delivery path |
| Retry policy and retry timing | `EventRetryPolicy` / `EventRetryScheduler` |
| Failure classification and dead-letter handling | EventBus failure/recovery components |
| Durable publication and acknowledgement | Journal, Outbox, Checkpoint and durable-delivery components |
| Process-wide job scheduling | Level 1 JobSystem, not EventQueue |

The dependency direction is from EventQueue to its narrow public value contracts and standard-library synchronization facilities. EventQueue must not depend on EventBusCore, subscriber registries, persistence implementations, transport implementations, or higher-level engine systems.

The implementation must not create worker threads, start retry workers, invoke EventBus callbacks, call a metrics exporter, or acquire locks owned by unrelated systems.

No higher-level subsystem may fork or copy this implementation to obtain a slightly different queue policy. A different semantic contract requires a separately named abstraction with an explicit owner.

## 3. Non-goals and guarantees that must not be implied

The queue is not:

- a worker pool or thread scheduler;
- a callback executor;
- an event router or subscriber registry;
- a durable message broker;
- an event journal, outbox, checkpoint or dead-letter store;
- a retry mechanism;
- a distributed transport;
- an exactly-once or at-least-once delivery mechanism;
- a cancellation mechanism for work already retrieved by a consumer;
- a global ordering mechanism across multiple queues or processes.

An `Accepted` result means only that the queue has taken in-memory ownership of the callable. It does not mean that the callable has started, completed, succeeded, or been persisted. The queue may later displace eligible work under `DropOldest`, or discard eligible work during `Close(false)`.

A callable's captured references and raw pointers remain the producer's lifetime responsibility. Storing a callable does not extend the lifetime of objects captured by reference.

## 4. State model and invariants

The implementation must preserve the following invariants at every externally observable state boundary:

- `0 <= depth <= capacity`.
- Capacity is finite and strictly positive.
- Every accepted task is represented by exactly one pending entry until it is retrieved or discarded by an explicitly lossy policy.
- A pending entry is retrieved by at most one consumer.
- A task is never executed by EventQueue.
- A successful retrieval transfers callable ownership to exactly one consumer.
- The queue transitions from Open to Closed at most once.
- A closed queue never accepts new tasks.
- `Close(true)` preserves all pending tasks for retrieval.
- `Close(false)` preserves pending Critical tasks and removes pending non-Critical tasks, as defined by the EventQueue contract.
- All queue structure, lifecycle state and non-atomic queue counters are synchronized consistently.
- No user callable is invoked while the queue mutex is held.
- Destruction of displaced or discarded callables occurs outside the queue mutex.
- Condition-variable waits use predicates and tolerate spurious wakeups.
- Every blocking producer and consumer is released by the state transition that makes its wait predicate true.
- Metrics snapshots do not mutate the queue.

The implementation must maintain a clear linearization point for admission, retrieval and closure. A producer racing with closure must observe one complete outcome: either its admission commits before closure and returns `Accepted`, or closure wins and the producer returns `Closed`.

## 5. Construction and policy validation

The constructor receives an `EventQueuePolicy` by value and stores the effective policy for the queue lifetime.

The policy's canonical defaults are:

- capacity: `4096`;
- overflow: `QueueOverflow::RejectNewest`.

Construction must reject:

1. zero capacity;
2. any `QueueOverflow` value outside the declared enumerators.

Invalid configuration must fail explicitly with a documented exception before the queue is published to producer or consumer threads. It must never silently substitute a default or create an unbounded queue.

The policy must be immutable after construction from the perspective of concurrent operations. Runtime reconfiguration is outside this API. If reconfiguration is ever required, it needs a separate design defining how a capacity reduction, a policy change, and concurrent producers are linearized.

## 6. Admission API and result semantics

The public API is declared in `EventQueue.hpp`. This implementation must preserve its signatures and the established source/ABI compatibility policy.

### 6.1 Push convenience operations

- `Push(task)` submits the task with `EventPriority::Normal`.
- `Push(task, priority)` submits the supplied priority.
- Both return `true` if and only if the underlying admission result is `QueuePushStatus::Accepted`.
- Both must move the callable into the admission path rather than introduce an unnecessary copy.
- Neither operation executes the task.

When the configured policy is `BlockProducer`, the convenience overload's effectively unbounded wait can block until capacity is available or the queue closes. This behavior must be documented for callers. Latency-sensitive threads and callers holding locks required by consumers must use a bounded/non-blocking admission strategy instead.

### 6.2 PushFor operations

The detailed admission operation must return one of the public statuses:

| Status | Meaning |
|---|---|
| `Accepted` | The queue has committed ownership of the callable and consumed one capacity slot. |
| `Full` | The attempt was not admitted because capacity could not be obtained under a non-blocking overflow policy, or because the current API has no dedicated status for invalid input. |
| `TimedOut` | A finite blocking wait expired before admission committed. |
| `Closed` | The queue was closed before the admission could commit. |

The boolean `critical` overload is a convenience mapping only: `true` maps to `EventPriority::Critical`; `false` maps to `EventPriority::Normal`. The priority overload is the canonical expressive form.

Input rules:

- A null/empty callable must never be admitted.
- A negative timeout must never be admitted.
- A priority value outside the declared `EventPriority` domain must never be admitted.
- A zero timeout means no waiting for capacity.
- A finite timeout bounds only the capacity wait, not queue residence or callable execution.
- The optional `dropped` output is set to zero before any admission decision and reports only tasks displaced by this specific call.
- Invalid inputs must not modify queue contents.

The current status enum has no dedicated InvalidArgument value. The implementation must preserve the public API unless a separately reviewed compatibility change is approved. Callers that require a distinct invalid-input diagnostic must validate before calling. Invalid input must never be misreported as accepted.

### 6.3 Admission linearization and counters

The final capacity/closed-state decision and insertion must be serialized by the queue mutex. The implementation must not use a prior `Size()` or `Metrics()` result as a reservation.

- Increment `accepted` exactly once after successful insertion.
- Update `highWatermark` from the committed depth.
- Increment `rejected` exactly once for an admission rejected due to full capacity, timeout, or closure, following the documented metric semantics.
- Do not increment `accepted` for invalid input, failed insertion, timeout, or closure.
- Do not count a displaced old task as a rejected incoming task.
- Do not partially mutate the queue if allocation/insertion fails.

The exception-safety guarantee for insertion must be explicit. If allocation or callable movement fails, the queue must remain in a coherent state and counters must describe only completed transitions.

## 7. Overflow policies

The queue enforces the configured capacity for every policy. The policies differ only in how an incoming task obtains a slot.

### 7.1 RejectNewest

When the queue is full:

1. preserve every existing pending entry;
2. do not retain the incoming callable;
3. return `Full`;
4. increment rejection accounting once;
5. do not wait, retry, or silently replace existing work.

This is the default policy. It makes overload visible to the producer and avoids silently discarding previously accepted pending work.

### 7.2 DropOldest

When the queue is full, the implementation must select one eligible pending victim and admit the incoming callable as one serialized state transition.

The selection rule is:

1. Critical entries are ineligible for ordinary overflow displacement.
2. Among eligible entries, choose the lowest-importance original priority class.
3. Within that class, choose the oldest enqueue timestamp.
4. If timestamps are equal, use a deterministic stable tie-break, such as a monotonic enqueue sequence, rather than relying on unspecified container behavior.
5. If no eligible victim exists, reject the incoming callable with `Full`.

The priority enum uses a smaller numeric value for greater importance: Critical, High, Normal, Low, Background. The victim search must respect that ordering.

The mutation must preserve the capacity invariant and make the replacement atomic with respect to other producers and consumers. On successful replacement:

- increment cumulative `dropped` exactly once;
- increment the per-call `dropped` output exactly once;
- increment `accepted` for the incoming callable exactly once;
- update the high-water mark using the committed depth;
- do not increment `rejected` merely because an old task was displaced.

**Callable destruction rule:** move the victim entry or its callable into a local owner while holding the mutex, finish the queue mutation, release the mutex, and only then allow the displaced callable and its captures to be destroyed. Erasing a `std::function` directly under the queue mutex is not an acceptable target design because captured-object destructors are user-controlled code and may re-enter other components or participate in lock cycles.

A displaced task is lost from this in-memory queue. This policy is unsuitable for work that must not be silently discarded. Durable or business-critical delivery must use the appropriate EventBus persistence path.

### 7.3 BlockProducer

When the queue is full, the producer waits for one of three events:

- capacity becomes available;
- the queue closes;
- the finite timeout expires.

The condition-variable wait must use a predicate equivalent to:

```cpp
closed_ || tasks_.size() < policy_.capacity
```

The predicate must be re-evaluated under the mutex after every wakeup. Notifications are hints that state may have changed; they are not capacity tokens.

Required behavior:

- A producer waiting indefinitely wakes when capacity becomes available or closure occurs.
- A producer with a finite timeout returns `TimedOut` only if admission did not commit before the timeout.
- A producer awakened by closure returns `Closed`.
- Multiple producers racing for a single freed slot cannot over-admit.
- A producer must re-check capacity after reacquiring the mutex.
- Every close transition notifies all blocked producers.
- A consumer retrieval notifies waiting producers after the slot has actually been freed.
- The mutex is released by the condition-variable wait while the producer is suspended.

The implementation must not busy-wait, poll `Size()`, or sleep in a loop to wait for capacity.

The metric `blockedProducers` is a cumulative count of producer admission paths that entered the blocking wait. It is not a current-waiter gauge. If a live gauge is needed later, it must have a separate name and separate semantics.

## 8. Priority-aware retrieval and starvation resistance

The canonical priority values are:

| Priority | Numeric value | Importance |
|---|---:|---|
| Critical | 0 | Highest |
| High | 1 | High |
| Normal | 2 | Default |
| Low | 3 | Low |
| Background | 4 | Lowest |

Priority influences retrieval order only. It does not bypass capacity, authorization, validation, persistence, or any upstream admission quota.

### 8.1 Effective priority

The target policy uses age-based promotion to prevent indefinite starvation of old low-priority work.

- Capture enqueue time with `std::chrono::steady_clock` at the admission commit point.
- Evaluate all pending entries against one common `now` timestamp per retrieval decision.
- Promote an entry by one priority level for each complete 250 ms interval of queue residence.
- Cap promotion at Critical.
- Preserve the entry's original priority; aging is a temporary scheduling score, not a mutation of event metadata.
- Select the entry with the best effective priority.
- Break ties by FIFO enqueue order.
- Use a deterministic final tie-break when timestamp precision is insufficient.

The promotion interval is a contract constant. It must be centralized, documented, and covered by boundary tests. Changing it requires updating the specification and tests together.

Age-based promotion does not preempt a callable already retrieved by a consumer. It also does not establish ordering across different EventQueue instances.

### 8.2 Retrieval algorithm and complexity

The current public contract exposes a bounded queue with a priority-aware selection policy. A straightforward implementation scans pending entries to calculate effective priority and choose the best candidate.

That scan is (O(n)) in queue depth, with (n) bounded by configured capacity. The implementation must remain correct before attempting data-structure optimization. If profiling later justifies a heap, buckets, or another index, the optimized structure must preserve aging semantics, deterministic ties, close behavior, and bounded memory. It must be benchmarked against the current implementation and tested under mixed-priority load.

### 8.3 WaitPop ownership transfer

`WaitPop(out)` waits until either a pending entry exists or the queue is closed.

On success:

1. select one eligible entry using the priority/aging policy;
2. move its callable into the caller's output object;
3. remove the entry from the pending queue;
4. observe enqueue-to-retrieval latency;
5. release one capacity slot;
6. notify waiting producers;
7. return `true`.

The callable must not be invoked while the queue mutex is held. The consumer/dispatcher owns invocation and exception handling after the function returns.

On a closed-and-empty queue, `WaitPop` returns `false`. The output parameter should be left empty on a false return so callers cannot accidentally execute stale work. This behavior must be explicit and tested.

After successful retrieval, the queue no longer counts the entry in `Size()`, depth, or oldest-pending-age calculations. Work that is executing belongs to the dispatcher metrics, not queue depth.

## 9. Queue lifecycle and closure

The lifecycle is one-way:

```text
Open -> Closed
```

There is no reopen operation. A new lifecycle requires a new queue instance.

### 9.1 Close(true): graceful drain

The first close transition must:

- set the queue to Closed;
- reject all later admissions;
- preserve every pending entry, regardless of priority;
- wake all blocked producers;
- wake all blocked consumers;
- allow consumers to retrieve pending entries until the queue is empty;
- make closed-and-empty `WaitPop` return `false`.

The caller that owns workers is responsible for ensuring consumers remain alive long enough to drain the queue, then stopping and joining them before destroying the queue.

### 9.2 Close(false): non-draining close

The product contract protects queued Critical tasks and removes queued non-Critical tasks.

The first close transition must:

- set the queue to Closed;
- reject new admissions;
- retain pending Critical entries;
- remove pending non-Critical entries;
- return the number of removed entries;
- add the removed count to cumulative dropped accounting;
- wake all blocked producers and consumers.

The removed callable objects must be moved out of the protected queue state and destroyed only after releasing the mutex. A close operation must not execute user code under the lock.

Retained Critical tasks are still volatile in-memory tasks. Their retention is not durability and does not guarantee execution if the owner destroys the queue before draining them.

### 9.3 Idempotency and concurrent close

The first successful close transition determines the shutdown mode. Repeated calls:

- must not reopen the queue;
- must not reinterpret the original drain choice;
- must not remove additional tasks;
- return zero for tasks removed by an already completed transition.

Concurrent close calls must produce one coherent final state. A close racing with admission or retrieval must preserve the linearization and ownership rules defined above.

The `noexcept` close API must not allow an exception to escape. Its implementation must avoid potentially throwing work while holding the mutex and must respect the C++ destruction/noexcept rules for stored callables.

## 10. Synchronization and locking discipline

The queue mutex is the synchronization boundary for:

- the pending-entry container;
- the closed/open state;
- accepted, rejected, dropped and blocked-producer counters;
- high-watermark state;
- any sequence counter used for deterministic FIFO ties.

The condition variables have separate predicates:

- `ready_`: the queue is closed or at least one task is pending;
- `space_`: the queue is closed or at least one capacity slot is available.

Required discipline:

1. Use RAII locks; never manually leave a mutex locked across a return or exception.
2. Use predicate-based waits.
3. Keep critical sections limited to state inspection and mutation.
4. Do not call EventBusCore, dispatchers, logging, metrics exporters, or arbitrary observers under the queue mutex.
5. Do not invoke user callables under the mutex.
6. Do not destroy displaced/discarded callables under the mutex.
7. Do not acquire unrelated subsystem locks while holding the queue mutex.
8. Do not hold the queue mutex while waiting on another subsystem or worker.
9. Notify after the relevant state transition has committed.
10. Ensure all shared non-atomic state is accessed under the same mutex.

The queue object must outlive every thread executing one of its methods. The owner must stop producers, release or close blocked operations, and join consumers before object destruction.

## 11. Exception safety and resource ownership

The implementation must provide coherent behavior on every exceptional path.

- Invalid policy construction fails before publication.
- A failed insertion must not increment accepted or leave a partially visible entry.
- A successful insertion must transfer callable ownership exactly once.
- A successful retrieval must transfer callable ownership exactly once.
- A displaced or close-discarded callable must be destroyed outside the mutex.
- A metrics snapshot must not mutate queue state.
- No exception may escape `Close`.
- No callable exception may escape from EventQueue because EventQueue never invokes callables.
- Allocation failures must not corrupt capacity, counters, or lifecycle state.

The implementation must not attempt to catch and suppress arbitrary user callable exceptions because invocation belongs to the dispatcher. Destructors are expected to obey C++ destructor exception rules; the queue must not rely on throwing destructors as a control-flow mechanism.

## 12. Queue-local metrics

`Metrics()` returns a value snapshot. It is a diagnostic observation, not a reservation, lock handle, or check-then-act API.

| Field | Required meaning |
|---|---|
| `depth` | Number of pending entries currently retained by the queue. |
| `capacity` | Configured maximum pending entries. |
| `highWatermark` | Maximum committed pending depth observed since construction. |
| `criticalDepth` | Number of currently pending entries whose original priority is Critical. |
| `accepted` | Cumulative successful admissions. |
| `rejected` | Cumulative rejected admission attempts according to the documented status/metric policy. |
| `dropped` | Cumulative accepted pending entries displaced by overflow or removed by non-draining close. |
| `blockedProducers` | Cumulative count of producer paths that entered blocking admission; not a live waiter count. |
| `closed` | Whether the one-way close transition has occurred. |
| `enqueueToDispatch` | Histogram of monotonic time from successful enqueue commit to successful consumer retrieval. |
| `oldestEventAgeMicros` | Age of the oldest currently pending entry at snapshot time, in microseconds. |

The histogram is queue residence until retrieval. It is not callback execution time, end-to-end delivery latency, retry latency, or storage latency.

All duration measurements use `std::chrono::steady_clock`. Conversion to unsigned microseconds must safely handle non-positive values. The oldest age is zero when the queue is empty.

The snapshot must be internally coherent with respect to queue structure and queue-local counters. The histogram primitive may use its own atomics, but the implementation must document the resulting snapshot consistency boundary and must not imply a stronger transaction across independent atomic fields than the primitive provides.

Counters have object-lifetime cumulative semantics. They are not reset by `Close`. The implementation must not silently repurpose a counter or change its meaning. A future reset operation would require a separate API and synchronization contract.

## 13. Time and determinism

Use `std::chrono::steady_clock` for:

- enqueue timestamps;
- blocking timeout measurement;
- age promotion;
- queue residence measurements;
- oldest pending age.

Never use `system_clock` or wall-clock timestamps to decide queue order or timeout correctness.

Capture the enqueue timestamp when admission commits, not before a producer waits for capacity. A task that waited 5 seconds for admission must not enter the queue already 5 seconds old.

Use one consistent observation timestamp per selection pass and per metrics snapshot. Guard conversions and arithmetic against negative durations and integer overflow. The same queue state and observation time must produce the same selected entry.

## 14. Resource and security posture

Although the queue is in-process, it is a resource-exhaustion boundary.

- Capacity must remain finite.
- Zero capacity and malformed policy values must fail safely.
- Blocking must be selected explicitly by policy.
- Finite `PushFor` timeouts must be honored.
- Critical priority must not bypass capacity.
- The queue must not log callable contents, captured data, event payloads, credentials, or secrets.
- Metrics must not expose callable state or sensitive payload information.
- The queue must not create threads or external resources.
- A producer must not be able to force unbounded queue growth through invalid configuration.
- No queue admission result may be interpreted as an authorization or schema-validation decision.

## 15. EventBus integration contract

The integration direction is:

```text
EventBusCore / DispatchEngine
          |
          | submits a deferred task
          v
      EventQueue
          |
          | transfers one callable
          v
   DispatchEngine worker
          |
          | invokes outside queue lock
          v
  EventBus delivery path
```

The boundaries are strict:

- EventBusCore decides whether an event delivery becomes a queued task.
- EventQueue enforces in-memory capacity, overflow, priority selection and lifecycle.
- DispatchEngine owns worker creation, execution, worker shutdown and joining.
- Delivery/failure components own callback exception classification.
- RetryScheduler owns retry timing and resubmission.
- Journal/Outbox/Checkpoint/DeadLetter components own their respective persistence and recovery guarantees.
- EventMetrics owns broader EventBus-wide metrics.

The caller must translate `Accepted`, `Full`, `TimedOut`, and `Closed` into the appropriate EventBus-level result. `Accepted` must never be reported as Delivered or Persisted. Queue-local dropped work must be reflected in the owning system's cancellation/failure semantics where required; EventQueue must not invent event-level meanings.

The implementation must not call back into EventBusCore while holding the queue mutex.

## 16. Verification requirements

Tests must assert externally observable behavior and invariants, not private deque layout or mutex implementation details.

### 16.1 Construction and invalid input

- default construction uses the documented finite policy;
- zero capacity throws;
- invalid overflow values throw;
- null callable is rejected;
- negative timeout is rejected;
- all declared priorities are accepted;
- invalid priority representations are rejected;
- invalid inputs leave queue contents unchanged;
- the dropped output is zeroed even when admission fails.

### 16.2 Capacity and overflow

- depth never exceeds capacity;
- RejectNewest preserves existing entries;
- DropOldest chooses the lowest-importance eligible class;
- FIFO victim selection is deterministic within a priority class;
- Critical entries are never selected as ordinary DropOldest victims;
- DropOldest rejects when no eligible victim exists;
- replacement changes depth by zero;
- per-call and cumulative dropped counts are correct;
- BlockProducer wakes after retrieval frees capacity;
- finite BlockProducer returns TimedOut at its deadline;
- closure wakes all blocked producers with Closed;
- concurrent producers never over-admit a single slot.

### 16.3 Priority and aging

- all five priority levels follow the canonical ordering;
- equal effective priorities use FIFO;
- promotion occurs at exact interval boundaries;
- promotion is capped at Critical;
- original priority remains unchanged;
- a sustained stream of newer high-priority work does not indefinitely starve older low-priority work under the documented assumptions;
- deterministic tie-breaking does not depend on pointer addresses or unspecified iteration order.

### 16.4 Consumer behavior

- WaitPop blocks on open-and-empty state;
- Push wakes a waiting consumer;
- multiple consumers never receive the same callable;
- successful retrieval removes exactly one pending entry;
- false return occurs only for closed-and-empty state;
- output is empty on false return;
- the callable is not invoked by EventQueue;
- queue mutex is not held while consumer code invokes the callable.

### 16.5 Closure and lifecycle

- Close(true) rejects later admissions and drains all previously accepted pending tasks;
- Close(false) removes and counts non-Critical entries and retains Critical entries;
- the returned removal count is exact;
- repeated Close is idempotent;
- the first close mode wins;
- concurrent close calls do not duplicate removal accounting;
- close wakes every blocked producer and consumer;
- admission racing with close has one unambiguous result;
- retrieval racing with close neither duplicates nor loses a task beyond the selected close mode;
- queue destruction occurs only after producer/consumer operations have ended.

### 16.6 Metrics and timing

- depth, capacity and high-watermark are correct;
- criticalDepth reflects original Critical entries currently pending;
- accepted, rejected, dropped and blockedProducers follow their lifetime semantics;
- blockedProducers is not treated as a live waiter gauge;
- enqueue-to-dispatch increments only on successful retrieval;
- histogram duration is non-negative;
- oldest age is zero for an empty queue;
- oldest age is monotonic-clock based;
- metrics do not mutate queue state;
- snapshots do not provide a reservation guarantee.

### 16.7 Re-entrancy and destruction

Use captured test objects whose destructors attempt a controlled re-entry or acquire a test synchronization primitive. Verify that:

- DropOldest does not destroy the victim under the queue mutex;
- Close(false) does not destroy removed entries under the queue mutex;
- no callback or external observer runs under the queue mutex;
- shutdown does not deadlock because a captured object's destructor re-enters queue-adjacent code.

These tests are essential because lock safety includes destructor behavior, not only explicit function calls.

### 16.8 Concurrency and stress

- many producers and consumers operate without data races;
- total successful retrievals never exceed successful admissions minus documented drops;
- no task is retrieved twice;
- depth remains bounded under contention;
- close during producer/consumer contention terminates;
- repeated construct/use/close/drain/destroy cycles are safe;
- mixed-priority stress exercises aging;
- ThreadSanitizer is used where supported;
- stress tests have bounded timeouts and useful failure diagnostics.

The ordinary unit suite must remain deterministic and fast. Longer stress and sanitizer profiles remain separately selectable through the EventBus build configuration.

## 17. Performance and complexity expectations

The queue is bounded by configured capacity, so its memory use for pending entries is (O(capacity)). The selection and victim-search algorithms may be (O(n)), and deque erasure may also move elements. This is acceptable only while measured workloads meet the EventBus latency and throughput requirements.

The implementation must not prematurely introduce a complex lock-free structure or a second scheduling subsystem. Any optimization must:

1. be supported by reproducible benchmark evidence;
2. preserve all admission, priority, fairness and closure semantics;
3. retain deterministic behavior;
4. preserve the callable destruction-outside-lock rule;
5. keep memory bounded;
6. include concurrency and regression tests;
7. document its complexity and operational trade-offs.

Benchmarks belong under the EventBus benchmark targets, not inside the production implementation.

## 18. Build, packaging and compatibility

- `EventQueue.cpp` remains a source of the `GPlatformLevel1EventBus` static library.
- The public header remains in the EventBus installation surface.
- The implementation is compiled as C++20.
- The source uses the owning target's warning policy and supported compiler settings.
- The implementation introduces no additional production dependency without an explicit EventBus architecture review.
- Tests link the canonical EventBus target rather than compiling a private copy of the source.
- No generated files, build outputs, local paths, or machine-specific configuration belong in this source directory.
- Any public API, enum, metric field, or ABI change is reviewed against EventBus consumers and package exports.

The owning CMake files are:

- `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`
- `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`
- the repository root `CMakeLists.txt` for top-level inclusion and global build policy.

## 19. Operational guidance for callers

| Workload | Suitable queue choice | Required caller behavior |
|---|---|---|
| Commands or state changes that must not be silently discarded | RejectNewest or bounded BlockProducer | Handle Full/TimedOut/Closed explicitly. |
| Replaceable best-effort background work | DropOldest, only when loss is acceptable | Accept and monitor displacement semantics. |
| Producer can safely slow down | BlockProducer through finite PushFor | Use a finite deadline and avoid holding consumer-required locks. |
| UI, rendering or latency-sensitive producer | Non-blocking admission | Never wait indefinitely for queue capacity. |
| Durable event delivery | EventBus persistence/Outbox path | Do not treat in-memory queue acceptance as durability. |

Never use `Size()` followed by `Push()` as a reservation protocol. Never infer delivery success from `Push()`. Never execute a retrieved callable while holding an application lock that can form a cycle with producer or consumer locks.

## 20. Change-control requirements

A change to `EventQueue.cpp` must include:

1. the reason for the change and its owning-system justification;
2. a statement of source/ABI compatibility impact;
3. updated deterministic EventQueue unit tests;
4. concurrency/stress coverage when admission, selection, synchronization or closure changes;
5. metric-semantics review when counters or histograms change;
6. EventBusCore/DispatchEngine integration review;
7. CMake and package-installation review when build boundaries change;
8. evidence that distinguishes source inspection, compilation, unit tests, stress tests and sanitizer runs;
9. synchronized updates to this document and `EventQueue.hpp.md` when the normative contract changes.

A specification update is not proof of implementation or verification. A passing unit test is not proof of race freedom. A successful build is not proof of shutdown correctness. Reports must state exactly which evidence was obtained.

## 21. Related source of truth

| File | Relationship |
|---|---|
| `include/GPlatform/Events/EventQueue.hpp` | Public API, private state declaration and queue metrics value type |
| `include/GPlatform/Events/EventQueue.hpp.md` | Full public runtime contract and consumer-visible semantics |
| `include/GPlatform/Events/EventQueuePolicy.hpp` | Capacity and overflow policy vocabulary |
| `include/GPlatform/Events/EventQueuePolicy.hpp.md` | Normative policy contract |
| `include/GPlatform/Events/EventPriority.hpp` | Priority vocabulary and numeric ordering |
| `include/GPlatform/Events/EventMetrics.hpp` | Latency histogram primitive |
| `include/GPlatform/Events/detail/DispatchEngine.hpp` | Worker ownership and queue consumer integration |
| `include/GPlatform/Events/detail/EventBusCore.hpp` | EventBus orchestration and queue use |
| `src/EventDeliveryExecutor.cpp` | Delivery/retry boundary; not queue execution |
| `src/EventRetryScheduler.cpp` | Retry scheduling boundary; not queue policy |
| `tests/EventQueueTests.cpp` | Deterministic queue contract tests |
| `tests/EventConcurrencyTests.cpp` | Concurrent EventBus/queue execution coverage |
| `tests/CMakeLists.txt` | Test target and CTest registration |
| `CMakeLists.txt` | Production library ownership, dependencies and installation |
| `README.md` | EventBus system-level architecture and responsibility boundaries |
| `SECURITY.md` | EventBus security boundary; queue remains an in-process resource boundary |
| `DISTRIBUTED_TRANSPORT.md` | Distributed transport boundary; EventQueue is not a network transport |

## 22. Maintenance rule

This document must be updated in the same reviewed change whenever the implementation's intended contract changes: admission outcomes, overflow selection, priority aging, close semantics, synchronization, callable ownership, metric meanings, or performance guarantees.

It must not become a line-by-line transcription of the C++ source. Its purpose is to explain the required behavior, ownership boundaries, invariants, failure modes, verification evidence and prohibited responsibilities.

**The governing principle:** `EventQueue.cpp` must remain a bounded, deterministic, thread-safe in-memory hand-off primitive. It owns admission and retrieval mechanics, while execution, durability, routing, retries and event-level delivery semantics remain with their canonical EventBus owners.
