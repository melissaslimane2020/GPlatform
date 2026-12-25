# LifecycleCoordinator.hpp — Design and Contract

> **Document type:** Normative design specification for the internal EventBus lifecycle coordinator  
> **Owning level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Canonical implementation header:** `include/GPlatform/Events/detail/LifecycleCoordinator.hpp`  
> **Namespace:** `GPlatform::Events::Detail`  
> **Language baseline:** C++20  
> **Status:** Target-state contract. This document describes the behavior and guarantees the component is required to provide; it is not a claim that every guarantee is already implemented by the current header.

---

## 1. Purpose

`LifecycleCoordinator` is the private lifecycle-state authority used by `EventBusCore`. It coordinates the EventBus-wide transition from construction to operation, from operation to shutdown, and from shutdown to a terminal stopped state.

Its responsibility is deliberately narrow:

1. Represent the authoritative lifecycle state.
2. Make lifecycle transitions atomic, monotonic, and idempotent.
3. Provide a single serialization point for competing shutdown callers.
4. Expose safe, cheap lifecycle observations to EventBus operations.
5. Preserve the shutdown deadline and reentrancy contract expected by the EventBus facade.
6. Coordinate lifecycle intent with the components that own queues, workers, subscriptions, retry workers, and in-flight dispatches, without taking ownership of those resources.

The coordinator is not the EventBus itself, a worker manager, a queue, a subscription registry, or a general-purpose synchronization framework. It is the small control plane that tells those owners when the bus is changing state and ensures that only valid lifecycle transitions are accepted.

## 2. Architectural placement and ownership

The canonical file belongs beside the other private EventBus implementation components:

```text
Levels/
└── Level_1_Foundation/
    └── EventBus/
        └── include/
            └── GPlatform/
                └── Events/
                    └── detail/
                        ├── DispatchEngine.hpp
                        ├── EventBusCore.hpp
                        ├── LifecycleCoordinator.hpp
                        ├── SubscriptionRegistry.hpp
                        └── README.md
```

The public entry point remains `<GPlatform/Events/EventBus.hpp>`. Consumers must not include `detail/LifecycleCoordinator.hpp` directly and must not depend on its layout, synchronization primitives, or internal method names.

### 2.1 Ownership boundaries

| Component | Owns | LifecycleCoordinator must not do |
|---|---|---|
| `LifecycleCoordinator` | EventBus state transitions and shutdown serialization | Own or join worker threads; close the queue; drain callbacks; mutate subscription slots; stop retry workers |
| `EventBusCore::State` | Composition and lifetime of the internal components | Introduce a second authoritative lifecycle state |
| `DispatchEngine` | Queue, worker handles, pending/active dispatch counters, drain condition | Decide whether the EventBus is Running or Stopping |
| `SubscriptionRegistry` | Subscription slots, active flags, consumer budgets and their locks | Maintain an independent EventBus lifecycle |
| `DurableDelivery` | Distributed outbox retry-worker collection and its synchronization | Decide the global EventBus terminal state |
| `EventQueue` | Queue admission, closure, cancellation and waiting semantics | Infer lifecycle state from queue closure alone |
| `EventBusCore` | Public-operation admission and shutdown orchestration | Bypass the coordinator when transitioning global lifecycle state |

The coordinator may expose a mutex used by `EventBusCore` to serialize shutdown attempts. It must not hold that mutex while invoking user callbacks, performing network or disk I/O, or waiting indefinitely for resources owned by other components.

### 2.2 Dependency direction

The coordinator depends only on the EventBus lifecycle vocabulary and standard-library synchronization facilities. It must not depend on concrete queue, transport, storage, schema, routing, subscription, or application types.

The implementation should remain a small header-only internal utility unless a real implementation requirement justifies a separate translation unit. It must not introduce a new linked dependency.

## 3. Authoritative lifecycle model

The lifecycle state is represented by the existing public vocabulary:

`GPlatform::Events::EventBusState`

The valid states are:

| State | Meaning | New public work |
|---|---|---|
| `Created` | The object has been allocated but has not completed successful startup | Not admitted |
| `Running` | Startup completed and the bus accepts operations according to their individual policies | Admitted subject to validation, authorization and capacity |
| `Stopping` | Shutdown has been committed; no new work may be admitted | Rejected, except explicitly documented shutdown/control operations |
| `Stopped` | Shutdown reached its terminal condition and owned execution resources have been safely finalized | Rejected permanently |

The only legal transitions are:

```text
Created ──successful start──> Running
   │                            │
   └────shutdown requested──────┘
                │
                v
             Stopping
                │
                │ all required shutdown conditions satisfied
                v
              Stopped
```

There is no transition from `Stopping` back to `Running`, and no transition out of `Stopped`. A failed startup must not publish `Running`; it must roll back partially created resources and finish in a state consistent with the construction contract.

### 3.1 Monotonicity

Lifecycle state is monotonic. A thread that observes `Stopping` or `Stopped` must never later observe the same EventBus instance as `Running`.

A restart is a new EventBus instance or an explicitly separate higher-level composition operation. It is not a reset of this coordinator. Reusing a stopped coordinator would make stale worker, callback, and subscription references ambiguous and is forbidden.

### 3.2 One source of truth

The state enum must be the authoritative lifecycle fact. A second atomic boolean such as `stopping` may exist temporarily for compatibility or hot-path optimization, but it must not create a second independently mutable truth.

Preferred design:

- Keep the atomic lifecycle state authoritative.
- Expose `IsStopping()` / `AcceptsWork()` as derived observations from that state.
- Remove duplicated state aliases when the surrounding EventBusCore can be migrated safely.

If a compatibility boolean must remain, its publication order and memory-order contract must be explicit, all writes must occur inside coordinator transitions, and no caller may use it to infer a state more precise than the boolean actually represents. In particular, a reader must not observe a contradictory combination and make an admission decision from the wrong field.

## 4. Required interface contract

The exact spelling may evolve internally, but the component must provide the following semantic operations:

| Operation | Required semantics |
|---|---|
| `State()` | Return one atomic snapshot of the authoritative state; `noexcept` |
| `Start()` or `MarkRunning()` | Perform only the `Created → Running` transition; return false if the transition is no longer legal |
| `BeginStopping()` | Atomically claim the first legal transition from `Created` or `Running` to `Stopping`; exactly one competing caller wins |
| `MarkStopped()` | Publish `Stopped` only after the owner has established that shutdown completion conditions are satisfied |
| `AcceptsWork()` | Return true only while state is `Running`; `noexcept` |
| `IsStopping()` | Return true for `Stopping` and `Stopped`; `noexcept` |
| shutdown-serialization access | Provide the private synchronization primitive used to serialize shutdown orchestration, without exposing it through the public EventBus API |

The current implementation has `BeginStopping()`, an atomic `EventBusState`, an atomic boolean, and a `std::timed_mutex`. This specification preserves the intended narrow role while requiring a coherent transition model.

### 4.1 Transition result

A transition method must distinguish the caller that successfully initiated a transition from callers that arrived after the transition had already been claimed. It must not report success merely because the object is already in the requested state.

For `BeginStopping()`:

- The first caller that changes `Created` or `Running` to `Stopping` returns true.
- Concurrent callers return false after observing that another caller already claimed shutdown.
- Calls in `Stopped` return false.
- Repeated calls do not re-run one-time shutdown initiation.
- The operation is `noexcept` and does not allocate or invoke callbacks.

A caller receiving false must still be able to participate in or wait for shutdown completion through the serialized shutdown API. “Did not initiate shutdown” is not equivalent to “shutdown has completed.”

### 4.2 Start transition

Startup is a one-time transition. The coordinator must reject attempts to start from `Running`, `Stopping`, or `Stopped`.

The owning constructor/startup routine must publish `Running` only after configuration validation and all required startup prerequisites have succeeded. If worker creation partially fails, the owner must stop and join every successfully created worker before allowing construction to fail. The coordinator must not make a partially initialized EventBus appear operational.

## 5. Atomicity and memory ordering

Lifecycle transitions are synchronization boundaries, not merely status assignments.

### 5.1 Compare-and-exchange

State transitions should use compare-and-exchange loops or equivalent atomic operations that validate the expected predecessor state. A blind store is not sufficient for transitions that may race with shutdown.

The transition must be linearizable: all threads must be able to identify one instant at which the state changed from the old value to the new value.

### 5.2 Publication and observation

Use release semantics when publishing a completed transition and acquire semantics when another thread relies on that transition to make a dependent decision.

At minimum:

- A successful `Created → Running` transition publishes all startup initialization sequenced before it.
- A successful `Running/Created → Stopping` transition publishes the shutdown decision.
- A reader that observes `Stopping` or `Stopped` with acquire semantics observes the preceding lifecycle publication.
- The terminal `Stopped` publication occurs only after the owner has completed the resource-finalization work that the state promises.

Relaxed ordering may be used only for metrics or observations that do not guard correctness. It must not be used for lifecycle admission or shutdown coordination.

### 5.3 No split-brain state

Do not implement shutdown as an atomic boolean exchange followed by an unrelated lifecycle-state store if readers can observe both fields and make decisions from either one. That creates a window in which the two values disagree.

The preferred correction is to make the state enum the sole admission authority and derive stopping predicates from it. If compatibility requires two atomics, introduce a documented transition protocol and tests for every observable combination before relying on the mirror.

## 6. Shutdown serialization

The shutdown-serialization mutex prevents multiple callers from independently closing, draining, stopping, joining, or finalizing the same EventBus resources at the same time.

The mutex is a coordination mechanism for the shutdown procedure, not a lock protecting every EventBus field.

### 6.1 Lock rules

1. Acquire the shutdown-serialization lock before executing the non-reentrant shutdown sequence.
2. Use a timed acquisition when the caller supplied a finite timeout.
3. Never hold the lock while invoking an event listener, completion callback, middleware callback, transport sender, or application callback.
4. Never acquire the subscription-registry or per-consumer locks and then wait for the shutdown lock in an order that can form a lock cycle.
5. Do not hold unrelated component locks while joining worker threads.
6. Release the lock on every return path through RAII.
7. A timeout while acquiring the lock must return the appropriate timeout result without pretending that this caller completed shutdown.
8. A later shutdown caller must be able to resume or observe the in-progress shutdown safely.

The implementation should use a named lock type or small private helper if doing so makes the lock-order contract clearer. It must not expose the mutex as public API.

### 6.2 Why serialization is separate from state

The atomic state answers “what phase is the EventBus in?” The shutdown mutex answers “which caller is currently orchestrating the multi-step shutdown procedure?”

Those are different questions. The state transition must be quick and lock-free where practical; shutdown orchestration may wait for workers, callbacks, and retry loops under a bounded deadline.

## 7. Shutdown protocol and component hand-off

The coordinator does not itself perform the shutdown. It establishes the state boundary that allows `EventBusCore` to execute a deterministic shutdown protocol across the owning components.

The owner-level protocol should follow this order, with exact steps aligned to the existing EventBusCore implementation:

1. **Claim shutdown.** Transition to `Stopping` exactly once. All public admission paths must now reject new work.
2. **Close subscription admission.** Ask `SubscriptionRegistry` to deactivate subscriptions so no new callback is admitted. Already admitted callbacks remain owned by their execution path.
3. **Close queue admission.** Ask `DispatchEngine` / `EventQueue` to close according to the requested drain-or-cancel policy.
4. **Account for cancelled work.** Reconcile pending-task counts and cancellation metrics exactly once for work removed from the queue.
5. **Stop durable retry workers.** Signal retry workers and wait using the same absolute deadline. Do not destroy sender dependencies before their worker threads have exited.
6. **Drain active work when requested.** Wait for admitted dispatches, pending tasks and callback reservations to reach their defined terminal conditions.
7. **Join dispatch workers.** Join only after the queue has been closed and workers have been allowed to exit. Do not detach workers that still reference EventBus state.
8. **Finalize.** Verify the shutdown completion predicates and publish `Stopped`.
9. **Return a truthful result.** Report `Stopped`, `TimedOut`, `ReentrantCall`, or `InvalidTimeout` using the existing `EventShutdownStatus` vocabulary.

The precise policy for `drain = true` versus `drain = false` belongs to EventBusCore and the queue/dispatch owners. The coordinator must not duplicate that policy. The key invariant is that no resource may be destroyed while a worker or callback can still access it.

### 7.1 Terminal-state predicate

The owner must define the exact conditions required before publishing `Stopped`. At minimum, no EventBus-owned worker may still execute against the state, no queued task may remain unaccounted for, and every retry worker owned by the bus must have been stopped or otherwise safely transferred under an explicit ownership contract.

If a shutdown attempt times out, the state remains `Stopping`. The EventBus is not operational again. The timeout is not permission to detach a live thread or release state it may still access.

### 7.2 Repeated shutdown after timeout

A timeout is an incomplete shutdown, not a rollback. A later call must be able to continue waiting and finalization without:

- closing or cancelling the same queue entries twice;
- decrementing pending counters twice;
- counting the same cancellation more than once;
- starting a second retry-worker stop sequence that races with the first;
- joining the same thread concurrently;
- publishing `Stopped` before all required work has exited.

The owner components must make their stop/close operations idempotent or provide explicit one-time completion tokens.

## 8. Timeouts and deadlines

All finite shutdown waits must be governed by one absolute deadline computed by the caller or at the start of the serialized shutdown attempt.

Do not restart the full relative timeout for each phase. Otherwise, a nominal timeout can expand with the number of phases.

Requirements:

- Reject negative timeout values as `InvalidTimeout`.
- Define whether zero means “poll without waiting”; it must not mean “wait forever.”
- Use `std::chrono::steady_clock` for elapsed-time deadlines.
- Pass the same deadline to queue draining, retry-worker stopping, worker-exit waits, and lock acquisition where those operations support deadlines.
- Recompute remaining time from the absolute deadline before each blocking phase.
- Return `TimedOut` when the deadline expires before completion.
- Do not publish `Stopped` merely because the caller's timeout elapsed.
- Treat an explicit infinite-wait API separately from a finite timeout API.

The coordinator may own the shutdown mutex but must not invent a second timeout policy. The public `ShutdownForStatus` contract and `EventShutdownStatus` remain owned by EventBusCore/public EventBus types.

## 9. Reentrancy and destruction from callbacks

EventBus callbacks may call EventBus APIs. A callback may also indirectly trigger destruction or shutdown. The shutdown design must detect cases in which a thread would wait for work that can only finish after that same thread returns.

The coordinator's mutex alone cannot solve callback reentrancy.

Required behavior:

- EventBusCore must detect shutdown invoked from inside an EventBus dispatch/callback context.
- A reentrant shutdown must return `ReentrantCall` where the API promises a status, rather than self-joining or waiting for its own active dispatch.
- Destruction from a callback must follow a separately designed deferred-join/ownership path if the implementation supports it.
- A deferred-join path must retain shared state until every submitted thread has exited and been joined by a safe owner.
- Never detach a worker merely to avoid a self-join if that worker still references state whose lifetime is ending.
- The coordinator must not maintain a second callback-depth counter; reentrancy detection belongs to the dispatch/execution owner.

Document and test the exact behavior of destructor-triggered shutdown separately from explicit `ShutdownForStatus`.

## 10. Admission contract for EventBus operations

Every public operation that can create new work must consult the authoritative lifecycle state at a clearly defined admission point.

Examples include:

- `Subscribe` and subscription registration;
- synchronous `Publish`;
- `PublishAsync`;
- durable publication and outbox insertion;
- starting distributed outbox retry workers;
- replay or recovery operations that schedule new delivery work.

An operation that loses the race with `BeginStopping()` must fail with the documented stopped/stopping result and must not leave a partially registered subscription, queued task, reservation, or durable side effect.

The linearization rule must be explicit: if an operation successfully reserves/adopts work before the shutdown transition, it is admitted work that shutdown must drain or cancel according to policy; if it attempts admission after the transition, it must be rejected.

Do not rely on an early, unsynchronized check alone if the operation can race with shutdown before it commits its reservation. The owning operation must couple its admission check with the resource reservation/registration protocol so the race has a defined winner.

## 11. Exception safety and failure handling

Lifecycle transition methods should be `noexcept`, allocation-free, and free of user callbacks.

Shutdown orchestration may encounter exceptions from user-provided senders, callbacks, or other integration points. Those exceptions must be caught at the owning boundary and converted into the established diagnostics/result behavior. The coordinator must not swallow errors from unrelated components or pretend that a failed phase completed.

Strong requirements:

- A failure during startup must not leave a visible Running bus.
- A failure during shutdown must not roll the state back to Running.
- Failure to stop one retry worker must not cause premature destruction of its sender lifetime.
- Failure to drain before the deadline leaves the state Stopping.
- Every successful transition has one clear owner and one observable result.
- No exception may escape a destructor.
- The coordinator's own transition methods must not throw.

## 12. Diagnostics and observability

The coordinator should remain intentionally small. It may expose a state snapshot to EventBusCore, which can include that state in `EventBusSnapshot`.

It should not own metrics, log sinks, audit records, or diagnostic event payloads. Those belong to EventMetrics, the EventBus diagnostics path, and the component performing the operation.

Useful lifecycle diagnostics at the owner level include:

- previous and next state;
- whether the caller initiated shutdown or joined an existing shutdown;
- drain-versus-cancel policy;
- shutdown deadline and elapsed duration;
- pending and active work at each phase;
- retry workers requested/stopped;
- workers exited/joined;
- timeout phase;
- terminal result.

Diagnostics must avoid unbounded logging, secrets, callback payloads, and user-controlled strings. A diagnostic failure must never prevent the lifecycle transition itself.

## 13. Thread-safety and lifetime guarantees

The coordinator must be safe for concurrent calls to all observation and transition methods.

The containing `EventBusCore::State` must outlive every thread that can access the coordinator. In the current architecture, workers capture shared ownership of State; any deferred join mechanism must preserve that ownership until the thread has completed.

The coordinator itself must not use raw pointers to EventBusCore or State, and must not start background threads.

The shutdown mutex must not be destroyed while any shutdown caller may still be waiting on or holding it. This is a containing-object lifetime invariant, not something the coordinator can repair after destruction begins.

## 14. Performance requirements

Lifecycle operations are infrequent compared with event dispatch. Nevertheless:

- State observation should be a single atomic load.
- State transitions should use a bounded number of atomic operations.
- No heap allocation is permitted in transition methods.
- No global/static lock is permitted.
- No per-event lock acquisition should be added to the hot dispatch path solely for lifecycle observation.
- The shutdown mutex is not acquired by ordinary Publish or Subscribe operations.
- Diagnostic formatting and logging occur outside the transition primitive.

The coordinator must not become a contention point for unrelated event publications.

## 15. Integration contract with EventBusCore

`EventBusCore::State` composes a `LifecycleCoordinator` and currently exposes references to its lifecycle state, stopping flag, and shutdown mutex for existing algorithms.

The target architecture should progressively reduce these aliases:

1. Keep the coordinator as the sole lifecycle-state owner.
2. Replace direct writes to lifecycle/stopping fields with named coordinator transitions.
3. Replace ambiguous direct reads with `AcceptsWork()`, `IsStopping()`, or `State()`.
4. Keep shutdown serialization private to the EventBusCore shutdown path.
5. Do not let DispatchEngine, DurableDelivery, SubscriptionRegistry, or EventQueue mutate the global lifecycle.
6. Ensure constructor failure, explicit shutdown, repeated timeout, destructor shutdown, and reentrant destruction all use one documented transition protocol.

The stable public facade remains a thin `EventBus` derived from `Detail::EventBusCore`. No lifecycle coordinator type or synchronization primitive should leak into the public facade.

## 16. Required test matrix

Tests should be added to the existing EventBus test organization and registered through its current CMake test configuration. Tests must use bounded waits and deterministic barriers/promises rather than arbitrary sleeps wherever possible.

### 16.1 State-transition tests

- Initial state is `Created`.
- Start succeeds exactly once from `Created`.
- Start fails from `Running`, `Stopping`, and `Stopped`.
- BeginStopping succeeds from `Created` and `Running`.
- BeginStopping fails from `Stopping` and `Stopped`.
- MarkStopped is observed only after owner completion.
- No transition can return the state to Running.
- Concurrent BeginStopping calls have exactly one winner.

### 16.2 Memory-order and observation tests

- A thread observing Running sees startup-published state.
- A thread observing Stopping rejects new admission.
- No reader observes a contradictory state/stopping combination if a mirror is retained.
- State snapshots are valid enum values under heavy concurrent observation.
- Repeated transition calls remain race-free under ThreadSanitizer.

### 16.3 Shutdown serialization tests

- Two concurrent shutdown callers do not execute the shutdown sequence concurrently.
- A caller timing out while waiting for the mutex returns TimedOut.
- A later caller can complete a shutdown already in progress.
- The lock is released on every exception and timeout path.
- No callback is invoked while the shutdown mutex is held.
- Lock ordering does not deadlock against subscription, queue, or retry-worker locks.

### 16.4 Drain/cancel and timeout tests

- Drain waits for an admitted callback.
- Cancel accounts for queued tasks exactly once.
- A held callback causes a finite shutdown to return TimedOut within its deadline.
- State remains Stopping after timeout.
- Releasing the callback allows a later shutdown attempt to reach Stopped.
- One absolute deadline bounds all phases.
- Zero and negative timeout behavior matches the documented contract.
- No worker is detached or state released while it can still execute.

### 16.5 Reentrancy and destructor tests

- Explicit shutdown from a callback returns ReentrantCall where specified.
- A callback cannot join its own worker.
- Destruction from a callback uses the safe deferred-join path, if supported.
- Deferred joining preserves State and sender lifetimes.
- Destructor paths do not throw.
- Repeated destructor/shutdown entry does not double-close or double-join resources.

### 16.6 Admission-race tests

- Publish racing with BeginStopping has one well-defined outcome.
- PublishAsync racing with queue closure cannot leak pending-task reservations.
- Subscribe racing with shutdown cannot leave an active slot after the shutdown boundary.
- Durable publication racing with shutdown cannot commit an unowned retry task.
- Retry-worker startup racing with shutdown cannot create a worker after the stop boundary.
- Every accepted task is delivered, cancelled, or otherwise accounted for exactly once.

### 16.7 Stress and sanitizer tests

- Repeat concurrent shutdown and publication races across many iterations.
- Exercise multiple simultaneous shutdown callers.
- Run the focused concurrency suite under ThreadSanitizer on a supported toolchain.
- Run AddressSanitizer/UndefinedBehaviorSanitizer profiles where supported.
- Keep tests deterministic and bounded so a regression fails rather than hanging CI indefinitely.

The existing `EventSubscriptionLifecycleTests.cpp` already exercises finite shutdown timeout followed by successful completion, and `EventConcurrencyTests.cpp` exercises producer/subscription churn and completion accounting. Preserve those regressions and extend coverage for the coordinator's direct transition and serialization contract rather than duplicating them with weaker tests.

## 17. Build, packaging, and include hygiene

- The header is an internal header under the EventBus owner include root.
- It must compile as part of the C++20 EventBus target.
- It must not add a new package dependency or require a platform SDK.
- Include only the headers needed by the declarations in this file.
- Prefer including the canonical type declaration that defines `EventBusState`; do not redeclare lifecycle enums locally.
- Do not include the public `EventBus.hpp` from this detail header.
- Keep implementation definitions inline only when the header remains the appropriate owner.
- Verify that installed package behavior does not accidentally make this private detail header a supported public contract.

## 18. Security and reliability considerations

Lifecycle state is a correctness and availability boundary. Incorrect transitions can admit work during teardown, destroy objects while callbacks still reference them, or strand workers indefinitely.

The coordinator must therefore:

- fail closed once Stopping is published;
- never interpret a timeout as successful termination;
- never permit a stale thread to revive the bus;
- avoid lock cycles with user-controlled callbacks;
- prevent multiple shutdown owners from concurrently finalizing shared resources;
- keep all resource destruction with the component that owns the resource;
- preserve the lifetime of sender dependencies until retry workers have exited;
- avoid logging sensitive event data as part of lifecycle diagnostics.

## 19. Non-goals

The following are explicitly outside this component:

- event routing, filtering, prioritization, or schema validation;
- subscription registration, pause, resume, or reset;
- queue admission, overflow, cancellation, or draining implementation;
- worker creation, scheduling, execution, or joining implementation;
- retry policy, durable outbox, distributed transport, and acknowledgement;
- metrics storage, audit persistence, or diagnostic formatting;
- callback-depth tracking and dispatch reentrancy accounting;
- application-level restart or engine-wide lifecycle;
- a public lifecycle API for consumers.

These responsibilities remain with their current owning components.

## 20. Acceptance criteria

The implementation is considered aligned with this specification only when all of the following are true:

1. There is exactly one authoritative lifecycle state per EventBus instance.
2. Legal state transitions are monotonic and linearizable.
3. Exactly one caller claims the initial transition to Stopping.
4. Every public work-admission path observes the same lifecycle boundary.
5. Shutdown orchestration is serialized without holding the serialization lock across user callbacks or external I/O.
6. A finite timeout leaves the bus Stopping and permits a later safe completion attempt.
7. Stopped is published only after all owner-defined completion predicates are satisfied.
8. Reentrant shutdown and destruction cannot self-join or free state still used by a worker.
9. Queue cancellations, pending counters, worker joins, and retry-worker stops are accounted for exactly once.
10. The coordinator remains independent of queue, worker, subscription, persistence, and transport implementations.
11. Tests cover transitions, contention, admission races, timeouts, reentrancy, lifetime, and sanitizer-backed concurrency.
12. The public EventBus facade and its documented API remain stable unless a separately reviewed API change is required.

## 21. Relationship to neighboring documentation

This document is the design contract for `LifecycleCoordinator.hpp`. It complements, but does not replace:

- `detail/README.md` — ownership split among EventBus internal components;
- `detail/EventBusCore.hpp.md` — composition and orchestration performed by EventBusCore;
- `detail/DispatchEngine.hpp.md` — queue, worker, and drain ownership;
- `EventBusLifecycle.hpp.md` — the separate public lifecycle vocabulary/API, where applicable;
- `EventBusTypes.hpp.md` — public state and shutdown result types;
- the EventBus system README and CMake documentation — system-level build and integration contracts.

The internal `LifecycleCoordinator` and public `EventBusLifecycle` must not become competing authorities for the same EventBus instance. If both remain in the repository, their distinct roles and ownership must be explicit; the EventBusCore coordinator is the authoritative lifecycle mechanism for EventBusCore, while any standalone public lifecycle utility must not silently shadow or control that state.

---

**Final design principle:** LifecycleCoordinator owns the truth about *which lifecycle phase the EventBus is in* and *who serializes shutdown*. The components that own queues, subscriptions, workers, retries, and callbacks remain responsible for safely stopping their own resources. The coordinator makes their shutdown sequence coherent; it does not replace them.
