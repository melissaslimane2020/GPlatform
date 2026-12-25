# DispatchEngine — Internal Dispatch Runtime Contract

> **Document scope:** This document defines the intended engineering contract for
> `include/GPlatform/Events/detail/DispatchEngine.hpp`. It describes the
> responsibilities, invariants, lifecycle, concurrency model, and verification
> requirements that this internal component must uphold. It is not a promise that
> every listed guarantee is already implemented merely because this document exists.

## 1. Identity and architectural position

| Property | Contract |
|---|---|
| Component | `GPlatform::Events::Detail::DispatchEngine` |
| Owning system | Level 1 Foundation / EventBus |
| Header | `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/detail/DispatchEngine.hpp` |
| Direct queue dependency | `GPlatform/Events/EventQueue.hpp` |
| Primary owner | `EventBusCore::State` |
| Runtime role | Owns the local asynchronous dispatch queue, worker threads, and dispatch-drain accounting |
| Visibility | Private implementation detail; not a supported public EventBus API |
| Language baseline | C++20 |
| Threading primitives | Standard C++ atomics, mutexes, condition variables, and threads |

The public integration boundary remains `GPlatform::Events::EventBus`. Consumers
must not include, construct, or depend on `detail::DispatchEngine` directly.
The engine exists to give the EventBus core one cohesive owner for asynchronous
work execution and its associated lifetime accounting.

The dependency direction is:

```text
EventBus public facade
        |
        v
EventBusCore
        |
        v
EventBusCore::State
        |
        v
DispatchEngine ------> EventQueue
        |
        +-------------> worker threads
        +-------------> pending / active / exited accounting
        +-------------> drain notification
```

The engine is a local execution mechanism. It is not the owner of subscription
registries, event schemas, routing policy, middleware, durable outboxes,
distributed transports, retry policy, or public EventBus lifecycle semantics.
Those responsibilities remain with their existing owning components.

## 2. Mission

DispatchEngine must provide a bounded, coordinated execution substrate for
asynchronous EventBus tasks. Its job is deliberately narrower than event
delivery itself:

1. Own exactly one configured `EventQueue` instance.
2. Own the worker thread objects that consume that queue.
3. expose the queue and worker configuration to the containing EventBus state
   through internal implementation access.
4. Maintain the accounting required to distinguish queued work, executing
   dispatch work, and worker termination.
5. Coordinate drain waiters through a condition variable without owning the
   higher-level shutdown policy.
6. Execute accepted tasks outside queue and engine synchronization locks.
7. Contain task and observer failures so an exception cannot escape a worker
   thread's top-level entry point.
8. Preserve the lifetime of shared runtime state for as long as a worker can
   access it.

DispatchEngine must not publish events, choose subscribers, invoke middleware
itself, perform serialization, persist events, retry failed deliveries, or
decide whether shutdown drains or cancels queued work. It executes tasks that
the EventBus core has already prepared and admitted.

## 3. Ownership and lifetime

### 3.1 Single ownership

The containing `EventBusCore::State` owns one DispatchEngine. The engine owns:

- its `EventQueue`;
- the vector of worker thread handles associated with that queue;
- the configured worker-count value;
- the atomic counters used by the EventBus drain protocol;
- the mutex and condition variable used to coordinate drain waiters.

No second queue, worker pool, or parallel dispatch counter set may be introduced
inside EventBusCore or another helper. If a responsibility is extracted later,
ownership must move explicitly rather than being duplicated.

### 3.2 State lifetime

A worker must never retain a raw pointer or reference to an EventBus state object
whose lifetime can end before the worker exits. The worker entry point should
capture the shared state owner (or an equivalently strong lifetime token) by
value. The worker may use references into that state only while that owner is
alive.

The engine must not detach workers to make destruction appear non-blocking.
Every started worker remains represented by an owned, joinable thread handle
until it has been joined or transferred to an explicitly designed join owner.
A join transfer must preserve ownership and must not permit the state accessed
by the worker to be destroyed prematurely.

### 3.3 Construction and partial startup

Construction of the engine establishes its queue and accounting state. Starting
workers is a separate lifecycle operation performed by the EventBus core after
configuration validation and any required pre-start bootstrap work have
succeeded.

Worker startup must be exception-safe:

- A worker is counted as started only after its thread has been created
  successfully.
- If creating a later worker fails, every worker already created must receive a
  stop condition and be joined before the startup failure escapes.
- The queue must be closed in a way that wakes workers waiting for work.
- No partially started worker may outlive the failed EventBus construction.
- The configured worker count must not be confused with the number of threads
  successfully started or the number that have exited.

A zero-worker configuration must be rejected by the owning configuration
contract, or be given an explicitly documented synchronous-only meaning. The
engine must never silently accept asynchronous work into a queue that has no
possible consumer.

## 4. Queue boundary

DispatchEngine delegates admission and storage of pending tasks to
`GPlatform::Events::EventQueue`. The queue is the authority for capacity,
overflow policy, producer waiting, priority selection, and queue closure.

The engine must preserve the queue's observable contract:

- The queue is bounded by its configured capacity.
- Push outcomes remain distinguishable: accepted, full, timed out, or closed.
- Queue overflow policy is applied by EventQueue, not reimplemented by workers.
- Task priority and queue ordering remain EventQueue responsibilities.
- Closing the queue wakes blocked producers and waiting consumers.
- A draining close permits already accepted queued work to be consumed.
- A non-draining close cancels only the tasks that the queue's close contract
  designates as cancellable; the number removed must be reported to the caller
  so EventBus pending accounting can be reconciled.
- A task is removed from the queue before it is executed. User code must never
  run while the queue mutex is held.

The queue capacity bounds queued tasks, not the total number of tasks that may
exist in the system. Executing tasks are represented separately by active
dispatch accounting. Per-consumer admission limits are enforced by EventBus
delivery logic and must not be replaced by a global worker-count limit.

## 5. Worker execution contract

Each worker repeatedly waits for one task from EventQueue and executes it until
the queue reports that no further task can be obtained.

The worker loop must obey these rules:

1. Wait using the queue's blocking pop operation. Do not poll or spin while the
   queue is empty.
2. Execute the returned task after the queue has released its internal lock.
3. Treat an empty/closed queue result as the worker's normal termination path.
4. Catch exceptions thrown by task execution at the worker boundary.
5. Report a task failure through the supplied failure observer, without
   allowing an observer exception to escape the thread entry point.
6. Continue processing later tasks after an individual task fails, unless the
   queue has been closed or an explicit fatal-stop policy is introduced.
7. Run worker-exit accounting exactly once, regardless of normal exit,
   task exception, or an observer failure.
8. Never decrement or increment EventBus task accounting merely because a task
   threw. The task wrapper and its RAII guards own task-level accounting.

The worker loop must not make assumptions about the concrete task's type or
capture layout. The queue stores type-erased `std::function<void()>` work;
the EventBus core is responsible for constructing a closure that owns all data
needed for safe execution.

### 5.1 Failure observer

The failure observer is an internal diagnostic hook for exceptions escaping a
task closure. It is not a retry mechanism and must not be interpreted as a
delivery result.

The observer contract must be explicit:

- It receives no reference to a task object whose lifetime has ended.
- It must not be invoked while holding the queue mutex or an engine accounting
  mutex.
- It must be safe to call concurrently from multiple workers.
- It must not throw across the worker boundary. The worker must defensively
  contain any unexpected exception from it.
- Failure reporting must not terminate the remaining worker pool.

Event delivery failures that are represented as `EventResult` values remain the
responsibility of the task closure and EventBus delivery pipeline. The worker
failure observer handles only exceptions that escape that closure.

### 5.2 Exit observer and accounting ownership

The worker-exit observer exists to notify the owning EventBus state that a
specific worker has terminated. There must be one authoritative owner for the
worker-exited increment. The engine and the observer must never both increment
the same logical exit counter.

The exit notification must be performed exactly once per successfully started
worker. It must happen on every exit path and must be followed by a drain
notification so a shutdown waiter cannot sleep indefinitely after the final
worker exits.

If the exit observer is supplied by the EventBus core, the engine owns invoking
it exactly once, while the EventBus core owns the meaning and update of its
higher-level worker-exited count. If the engine owns the count instead, the
observer must be notification-only. The implementation must choose one model
and keep it consistent.

## 6. Accounting invariants

The engine participates in the EventBus drain protocol. These counters describe
different dimensions and must not be conflated.

| State | Meaning | Owner of normal updates |
|---|---|---|
| `pendingTasks` | Accepted asynchronous tasks not yet fully completed or explicitly cancelled | EventBus task-admission wrapper and its RAII completion guard |
| `activeDispatches` | Dispatch operations currently executing, including their guarded dispatch lifetime | EventBus dispatch guard |
| `workersExited` | Successfully started worker threads that have reached their terminal exit path | One authoritative worker-exit accounting owner |
| `configuredWorkers` | Worker count requested by validated configuration | EventBus configuration / engine initialization |

Required invariants:

- A successful queue admission contributes exactly one pending task.
- A rejected queue admission contributes no lasting pending task.
- If queue overflow drops previously accepted tasks, the exact dropped count is
  subtracted from pending accounting exactly once.
- A cancelled queued task is accounted for exactly once and cannot later be
  executed.
- A task that is popped remains pending until its task-level completion guard
  runs, even if dispatch returns an error or throws.
- Active dispatch accounting is independent of pending queue depth.
- A task completion guard and a dispatch guard must be exception-safe.
- A worker exit is counted once, not once in the engine and again in its
  callback.
- Counter underflow, wraparound, and mismatched admission/completion paths are
  correctness defects, not benign telemetry inaccuracies.

Use atomic operations with memory ordering appropriate to the synchronization
protocol. Atomic counters do not replace the condition-variable mutex protocol:
wait predicates must be checked under the associated mutex, and state changes
that can satisfy a waiter must be followed by notification.

## 7. Drain coordination

The engine provides the synchronization primitives used by EventBusCore to
wait for quiescence. The EventBus core defines the complete drain predicate.

A successful drain requires all of the following to be true at the same time:

- no accepted asynchronous task remains pending;
- no dispatch operation remains active;
- every successfully started worker has exited after queue closure;
- all required retry-worker shutdown work owned by other components has
  completed, when the EventBus lifecycle contract includes those workers.

The last condition is not a DispatchEngine responsibility. It is included here
to clarify that queue-worker quiescence alone does not prove that the entire
EventBus is stopped.

Drain waiting must use a predicate-based condition-variable wait to tolerate
spurious wakeups. Every transition that can make the predicate true must notify
the drain condition variable after updating the relevant state. Notifications
must not be relied on as stored events; the predicate is the source of truth.

A notification helper should not invoke user callbacks. It should perform only
the minimum synchronization needed to coordinate waiters.

## 8. Shutdown interaction

DispatchEngine supplies mechanisms; EventBusCore owns shutdown policy and
public shutdown status.

The owning lifecycle coordinator decides whether shutdown is draining or
cancelling, establishes the deadline, serializes concurrent shutdown calls,
and determines whether shutdown completed, timed out, or was reentrant.

The engine must support these two queue-close modes:

### 8.1 Drain mode

1. Prevent new asynchronous admission at the EventBus lifecycle boundary.
2. Close the queue in drain mode.
3. Allow workers to consume all work already accepted by the queue.
4. Wait for pending tasks and active dispatches to reach zero.
5. Wait for every started worker to exit.
6. Join every worker before releasing the state they use.

A drain timeout must not destroy worker-owned state or detach a still-running
worker. The EventBus may remain in a stopping state and allow a later shutdown
attempt to complete the join after the blocking task finishes.

### 8.2 Cancel mode

1. Prevent new asynchronous admission.
2. Close the queue in non-draining mode.
3. Reconcile the exact number of tasks removed by the queue with pending
   accounting and cancellation metrics.
4. Preserve any queue entries that the EventQueue policy explicitly protects.
5. Allow already executing tasks to finish; queue cancellation is not callback
   preemption.
6. Wait for active dispatches and workers to terminate, subject to the public
   shutdown deadline.
7. Join workers before releasing shared state.

C++ cannot safely force-stop an arbitrary callback. A timeout is therefore an
observation that shutdown has not completed, not permission to free resources
that a callback may still access.

### 8.3 Reentrant shutdown

A callback executing on a worker must not synchronously wait for that same
worker to join itself. Reentrant shutdown detection and its public result belong
to EventBusCore/LifecycleCoordinator. DispatchEngine must not hide this case by
detaching the current thread or by reporting a false successful shutdown.

## 9. Synchronization and deadlock rules

- Queue synchronization belongs exclusively to EventQueue.
- Drain synchronization belongs to the engine's drain mutex and condition
  variable, following the predicate protocol.
- Worker vector mutation and joining must be serialized by the EventBus
  shutdown owner; workers must not mutate their own owning vector.
- Do not hold the drain mutex while joining a worker.
- Do not hold queue or drain locks while executing a task, invoking failure
  observers, or invoking exit observers.
- Establish and document lock ordering before introducing any additional lock.
- Never call arbitrary user code while holding an internal engine lock.
- Avoid waiting for a worker while holding a lock that the worker needs in
  order to finish.
- Do not use an atomic flag as a substitute for a complete close/wakeup/join
  protocol.

The worker count and the worker vector are lifecycle data. Reads and writes
must not race with startup, shutdown, or snapshot operations. If a snapshot
needs the worker count concurrently, publish an immutable configured value or
read it under the lifecycle owner's synchronization.

## 10. Error and exception boundaries

DispatchEngine must preserve a strict boundary between expected operational
outcomes and programming/runtime exceptions.

- Queue-full, timeout, and closed outcomes are represented by the queue's
  explicit status values.
- A task's normal delivery outcome is represented by EventResult in the
  EventBus task closure.
- An exception escaping a task closure is contained at the worker boundary and
  sent to the failure observer.
- Failure-observer and exit-observer exceptions are contained.
- Thread creation failure is propagated to construction/startup after partial
  startup has been safely rolled back.
- Thread join errors must not be silently converted into a successful stopped
  state. The owning lifecycle layer must define a safe, observable policy.
- No catch-all handler may silently discard an error that affects task
  completion, shutdown, or resource lifetime.

The engine must not retry a failed task automatically. Retrying belongs to the
specific EventBus delivery/retry owner, where idempotency, retry budgets,
backoff, durable state, and dead-letter behavior can be enforced.

## 11. Observability

DispatchEngine provides the raw execution state needed by EventBus diagnostics.
It must not become a second metrics registry.

The EventBus metrics/snapshot layer should be able to report, without racing:

- configured worker count;
- currently running or exited worker count, if exposed by the public snapshot;
- queue depth and capacity;
- queue high-water mark and critical depth;
- accepted, rejected, and dropped queue work;
- pending task count;
- active dispatch count;
- enqueue-to-dispatch latency and oldest queued-task age;
- queue closure state.

Metrics are observational. They must not control correctness decisions unless
the owning contract explicitly defines a backpressure or admission rule.
Sensitive event payloads, credentials, and restricted metadata must never be
copied into worker diagnostics.

## 12. API and encapsulation requirements

The header is internal and should remain small. Its API should expose only the
operations and state required by EventBusCore:

- construction from a validated queue configuration and worker-count value;
- a worker-loop entry point that receives explicit failure/exit observers or
  equivalent non-owning hooks with documented lifetime;
- access to the owned queue and engine accounting required by the containing
  state;
- no public consumer-facing EventBus methods.

Prefer explicit, named operations over exposing additional mutable state.
Where the existing EventBusCore implementation relies on internal state
aliases, preserve a single source of truth: aliases must refer to engine-owned
members and must never become independently initialized copies.

The header must include every standard or project header required by its own
declarations. It must not rely on incidental transitive includes. Avoid adding
platform-specific dependencies to this portable worker primitive.

## 13. Required verification

The engine's contract must be verified through the EventBus-owned test suite.
Tests should exercise the integrated EventBus path as well as focused queue and
worker behavior. A test that only constructs DispatchEngine is insufficient to
prove EventBus shutdown correctness.

### 13.1 Construction and startup

- Valid queue configuration creates the expected queue capacity.
- Invalid queue configuration is rejected before worker startup.
- Zero-worker configuration follows the explicit configuration policy.
- Failure while creating a later worker closes the queue, wakes and joins all
  workers already started, and propagates the startup failure.
- No worker survives failed EventBus construction.

### 13.2 Task execution and failure containment

- A queued task executes exactly once.
- Multiple workers can consume independent tasks concurrently.
- A task exception is reported and does not terminate the worker.
- A failure-observer exception does not terminate the worker.
- A later valid task still executes after a failing task.
- A task closure retains its captured state until execution completes.
- No task executes while the queue mutex is held.

### 13.3 Accounting and drain

- Accepted, rejected, dropped, and cancelled tasks reconcile exactly.
- Pending count returns to zero after successful completion.
- Active dispatch count returns to zero after normal and exceptional exits.
- Each started worker contributes exactly one exit notification.
- The final worker exit wakes a waiting drain operation.
- Spurious notifications do not allow premature drain completion.
- Repeated drain/shutdown calls do not double-count exits or cancellations.

### 13.4 Shutdown and concurrency

- Drain mode executes all previously accepted work.
- Cancel mode cancels only work permitted by EventQueue close semantics.
- A currently executing callback is not falsely reported as cancelled.
- A blocked callback causes a bounded shutdown to time out without releasing
  state still in use.
- A later shutdown attempt can complete after the callback is released.
- Concurrent producers racing with shutdown receive valid terminal outcomes.
- Concurrent shutdown callers are serialized by the lifecycle owner.
- Reentrant shutdown from a worker callback does not self-join.
- ThreadSanitizer or an equivalent race detector is used where supported.

### 13.5 Regression integration

The relevant existing EventBus suite includes:

- `EventQueueTests` — capacity, overflow, close, priority, and queue wakeups.
- `EventDeliveryExecutorTests` — separate durable/retry executor behavior; it
  must not be conflated with DispatchEngine.
- `EventCoreTests` — asynchronous delivery, completion, per-consumer admission,
  and shutdown integration.
- `EventConcurrencyTests` — concurrent publishers, subscription churn, and
  asynchronous completion accounting.
- `EventSubscriptionLifecycleTests` — cancellation and subscription lifetime
  interactions.

The EventBus CMake target is defined in
`Levels/Level_1_Foundation/EventBus/CMakeLists.txt`; test registration is
owned by `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`.
New tests must remain with the EventBus system and be registered through that
CMake structure. Do not create a second test owner for the same behavior.

## 14. Build and packaging contract

DispatchEngine is an implementation-detail header included by
`detail/EventBusCore.hpp`. It is part of the EventBus source include tree and
must be available to the EventBus target during compilation.

The EventBus install rule currently installs the `include/GPlatform/Events`
directory tree. The detail header must not be advertised as a stable public API
or documented as a supported direct consumer include. If package installation
continues to include internal headers for implementation completeness, their
internal status must remain explicit.

The implementation must compile under the repository's C++20 baseline and the
EventBus warning/sanitizer configurations supported by its CMake module. It
must not add an unnecessary external dependency.

## 15. Change discipline

Any change to DispatchEngine must be reviewed together with:

- `detail/EventBusCore.hpp` — state ownership, worker startup, task wrappers,
  drain predicate, and shutdown;
- `EventQueue.hpp` and `src/EventQueue.cpp` — admission, pop, close, and
  cancellation semantics;
- `EventBusConfig.hpp` — worker count and queue configuration validation;
- `EventBusLifecycle.hpp` / `detail/LifecycleCoordinator.hpp` — lifecycle
  ownership and shutdown serialization;
- EventBus tests and test CMake registration;
- EventBus CMake install/export behavior.

Do not expand DispatchEngine into a general-purpose thread pool, durable retry
executor, distributed sender, or public scheduling framework. Such a change
would cross ownership boundaries and require a separate architecture decision.

## 16. Acceptance checklist

A DispatchEngine implementation satisfies this contract only when all applicable
items below are true:

- [ ] One engine owns one EventQueue and one worker set for the EventBus state.
- [ ] Worker startup is exception-safe and partial startup is fully rolled back.
- [ ] Every worker has a strong lifetime reference to the state it accesses.
- [ ] No task or observer runs while an internal queue/engine lock is held.
- [ ] Task, failure-observer, and exit-observer exceptions cannot escape the
      worker entry point.
- [ ] Each accepted task is completed or cancelled exactly once.
- [ ] Pending and active counters cannot underflow or be double-updated.
- [ ] Every successfully started worker is accounted as exited exactly once.
- [ ] Drain uses a predicate and cannot miss the final state transition.
- [ ] Drain and cancel shutdown preserve EventQueue's documented semantics.
- [ ] A timeout never detaches a worker or releases state still in use.
- [ ] Reentrant shutdown cannot self-join.
- [ ] Diagnostics expose execution state without leaking event payloads.
- [ ] Focused, integration, concurrency, and supported sanitizer tests cover the
      lifecycle and failure paths.
- [ ] The public EventBus facade and existing API compatibility remain intact.

## 17. Related source of truth

- `include/GPlatform/Events/detail/EventBusCore.hpp`
- `include/GPlatform/Events/detail/LifecycleCoordinator.hpp`
- `include/GPlatform/Events/detail/README.md`
- `include/GPlatform/Events/EventQueue.hpp`
- `src/EventQueue.cpp`
- `include/GPlatform/Events/EventBusConfig.hpp`
- `tests/EventQueueTests.cpp`
- `tests/EventCoreTests.cpp`
- `tests/EventConcurrencyTests.cpp`
- `tests/EventSubscriptionLifecycleTests.cpp`
- `CMakeLists.txt`

---

**Ownership rule:** DispatchEngine owns the mechanics of local queued execution.
EventBusCore owns event semantics and public lifecycle policy. EventQueue owns
queue admission and ordering. LifecycleCoordinator owns shutdown serialization.
Keeping those boundaries singular is essential to making dispatch bounded,
observable, and safe under concurrency.
