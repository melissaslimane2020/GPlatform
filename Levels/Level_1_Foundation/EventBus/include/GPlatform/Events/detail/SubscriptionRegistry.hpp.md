# SubscriptionRegistry — Internal Subscription Ownership and Concurrency Contract

## 1. Document purpose

This document defines the architectural, behavioral, lifetime, synchronization, and verification contract for `SubscriptionRegistry.hpp`.

The registry is an implementation-detail component of the Level 1 EventBus. It is responsible for owning the in-memory subscription index and the shared admission budgets associated with consumer identities. It is not a public subscription API, a dispatcher, a worker pool, an event queue, a durable store, or a lifecycle coordinator.

The contract described here is normative: it specifies the behavior that this component and its collaborators must preserve as the implementation evolves. The public API remains the EventBus facade and `EventSubscription`; internal representation may change without exposing registry types to application code.

## 2. Architectural identity and ownership

**Canonical source:** `include/GPlatform/Events/detail/SubscriptionRegistry.hpp`

**Namespace:** `GPlatform::Events::Detail`

**Owning subsystem:** Level 1 Foundation / EventBus

**Primary collaborator:** `detail/EventBusCore.hpp`

**Related internal components:**

- `detail/DispatchEngine.hpp` owns the dispatch queue, worker threads, task accounting, and drain coordination. The registry must not acquire ownership of those resources.
- `detail/EventBusCore.hpp` coordinates publication, subscription creation, admission, callback invocation, and shutdown. It uses registry state but remains responsible for dispatch policy.
- `EventSubscription.hpp` exposes the move-only RAII handle used by callers to deactivate, pause, resume, or wait for a subscription.
- `EventSubscriptionOptions.hpp` defines consumer identity, scope, concurrency limits, pending-delivery limits, admission timeout, retry policy, and callback latency threshold.
- `EventContext.hpp` supplies the tenant, workspace, project, channel, source, and event metadata against which subscriptions are matched.
- `EventMetrics` and the EventBus consumer-metrics API expose operational measurements. The registry owns counters in its budget records, not the metrics presentation layer.

The registry is the single in-memory owner of:

1. The event-type-to-subscription-slot index.
2. The shared consumer-budget lookup table.
3. The synchronization state required to safely mutate those structures.
4. The lifetime of slot and budget records through shared ownership.

It must not become a second owner of EventBus lifecycle, queue scheduling, event routing, schema authorization, persistence, retry execution, or callback execution.

## 3. Core responsibilities

### 3.1 Subscription index

The registry maintains a mapping from an event's runtime type identity to an ordered collection of subscription slots.

A slot represents one registered callback for one event type. It carries the callback and filter adapters, the immutable subscription options selected at registration, its active and paused state, its in-flight and admission-wait state, and a reference to the consumer budget governing its shared quota.

The index must preserve the registration order of slots unless a separately documented EventBus ordering policy explicitly determines callback order. The registry itself must not silently reorder subscriptions based on priority; priority ordering belongs to dispatch policy.

A lookup for an event type must produce a stable snapshot of shared slot references. Dispatch must not iterate a vector while another thread mutates that vector. The registry lock protects snapshot creation and index mutation; the returned shared references keep the selected slot objects alive after the lock is released.

### 3.2 Consumer budgets

A consumer budget represents a concurrency and pending-work quota shared by subscriptions that belong to the same logical consumer scope.

For a named consumer, identity is scoped by the complete tuple:

- `consumerId`
- `tenantId`
- `workspaceId`
- `projectId`

All fields are significant. Two subscriptions must not share a budget merely because their consumer IDs match while their tenant, workspace, or project scopes differ.

The key encoding must be unambiguous. Delimiter-only concatenation is insufficient because user-controlled values can contain delimiters. A length-prefixed encoding or an equivalent structured key is required.

An empty `consumerId` means that the subscription has no declared cross-subscription consumer identity. It must receive an independent budget rather than accidentally sharing a global anonymous budget.

Subscriptions resolving to the same named consumer scope must agree on the quota-defining options:

- `maxInFlight`
- `maxAsyncInFlight`
- `maxPendingDeliveries`

A conflicting registration must fail explicitly. Silently changing a live shared budget when another subscription is registered would make admission behavior dependent on registration order.

### 3.3 Inactive-slot reclamation

The registry must reclaim slots that can no longer participate in delivery. A slot is reclaimable only when it is inactive and no callback or admission waiter can still depend on its registry membership.

Reclamation must be safe in the presence of dispatch snapshots. A snapshot may retain a shared pointer after the slot has been removed from the index; the slot must remain valid, observe its inactive state, and reject new admission.

Expired weak consumer-budget entries may be removed during registry maintenance. A budget must remain alive for as long as any slot, reservation, dispatch, or waiter still refers to it.

### 3.4 Global deactivation

The registry provides the operation used by EventBus shutdown to deactivate every registered slot.

The operation must:

1. Capture the slots under the registry lock.
2. Remove the indexed registrations from the registry.
3. Release the registry lock before visiting individual slots.
4. Deactivate and unpause each slot under its synchronization gate.
5. Notify relevant waiters so blocked admission and idle waits can re-evaluate their predicates.

It must not wait for arbitrary user callbacks while holding the registry lock. Callback completion and EventBus drain accounting remain the responsibility of the dispatch/lifecycle path.

## 4. State model

### 4.1 Slot state

A slot has the following conceptual state:

- **Active:** new delivery admission is permitted, subject to pause state and quotas.
- **Paused:** the registration remains present, but new callbacks must not be admitted.
- **Inactive:** the registration is closed to new admission. Existing admitted callbacks may finish.
- **Draining:** inactive work is still completing or admission waiters are unwinding.
- **Reclaimable:** inactive, with no in-flight callback and no remaining waiter that can use the slot.

The active flag may be atomic to support inexpensive observation outside the gate. State transitions that must be coordinated with in-flight counters or wait queues must nevertheless be serialized by the slot's synchronization gate.

Deactivation is terminal for a slot. Resume must never reactivate an inactive registration. A new subscription requires a new slot.

### 4.2 Consumer-budget state

A consumer budget tracks, at minimum:

- Total in-flight callbacks across all slots in the consumer scope.
- Asynchronous callbacks currently executing.
- Asynchronous deliveries reserved or queued for that consumer.
- FIFO admission tickets waiting for capacity.
- Configured quota limits.
- Monotonic operational counters for delivered, failed, rejected, and slow callbacks.

The counters are scoped to the shared consumer budget, not to one event type. This is what prevents a consumer from bypassing its configured quota by subscribing to several event types.

The registry must not treat a queued asynchronous reservation as a running callback. Pending and in-flight quantities are distinct and must remain distinguishable in metrics and admission decisions.

## 5. Synchronization contract

### 5.1 Registry mutex

The registry mutex protects:

- The event-type index and its vectors.
- Insertion and removal of slots.
- Lookup and update of the weak consumer-budget map.
- Creation of stable slot snapshots.

It does not protect callback execution, queue operations, routing decisions, schema lookup, or durable I/O.

No user callback, filter, audit sink, or other externally supplied callable may run while the registry mutex is held.

### 5.2 Slot and budget gate

A slot and its shared consumer budget must use one coherent synchronization domain for state that participates in the same admission decision. When a slot shares a consumer budget, operations that inspect or mutate slot and budget counters/queues must hold the shared gate.

The gate protects:

- Slot pause/deactivation transitions when coordinated with admission.
- Slot in-flight count and slot waiting-ticket queue.
- Consumer in-flight, asynchronous in-flight, and queued-reservation counts.
- Consumer waiting-ticket queue.
- Condition-variable predicates associated with those fields.

The implementation may use a recursive mutex where required by the established internal call structure, but recursion must not be used to conceal an unclear lock order or to permit callbacks to execute under the gate.

The gate must be released before invoking the callback or filter. An in-flight guard or equivalent scope-bound accounting object must release the in-flight reservation and notify waiters on every exit path, including exceptions.

### 5.3 Lock ordering

The lock hierarchy must be explicit and stable:

1. The registry mutex may be acquired to inspect or mutate registry topology.
2. A slot/budget gate may be acquired to inspect or mutate admission state.
3. The registry mutex must not be reacquired while holding a slot/budget gate.

Operations that need to visit slots after changing registry topology must use a snapshot and release the registry mutex before acquiring per-slot gates. This is especially important for global deactivation and maintenance.

Dispatch must take a slot snapshot under the registry mutex, release it, and only then perform admission. Subscription-handle operations must use the slot gate without reaching back into the registry.

No condition-variable wait may retain the registry mutex. Every wait must use a predicate protected by the same gate as the state being observed.

### 5.4 Memory ordering

Atomic active-state reads and writes must use an explicit memory-ordering contract. Deactivation must publish the inactive state with release semantics; readers that use the atomic flag as a fast-path observation must load with acquire semantics.

The atomic flag does not replace the gate for compound invariants involving counters, pause state, or ticket queues. Those invariants require the gate even when the active flag is atomic.

## 6. Admission and fairness

### 6.1 Admission invariants

A callback may begin only after both its slot quota and its shared consumer quota have capacity.

The admission decision must account for:

- Slot activity and pause state.
- Slot `maxInFlight`.
- Consumer `maxInFlight`.
- Consumer `maxAsyncInFlight` for asynchronous execution.
- Pending asynchronous reservations.
- Existing slot and consumer waiters.
- The relevant delivery mode and shutdown/drain policy.

A successful admission increments every applicable in-flight counter exactly once. A failed or cancelled admission must not leave a counter incremented or a ticket stranded.

### 6.2 FIFO tickets

When synchronous admission must wait, the slot and consumer queues must use monotonically assigned tickets or an equivalent FIFO mechanism.

A waiter may enter only when it is at the head of every applicable queue and all capacity and state predicates are satisfied. Waking from a condition variable is not itself permission to enter; the complete predicate must always be checked again while holding the gate.

Timeout, deactivation, pause, and shutdown must remove the waiter's tickets from every queue in which they were inserted. Removal must be safe even when the waiter is not at the front. Waiters must notify peers after queue changes that may make a later ticket eligible.

Fairness is scoped to the queues participating in the same consumer/slot admission decision. The registry must not claim global ordering across unrelated consumer scopes.

### 6.3 Asynchronous reservation

Asynchronous publication may reserve pending-delivery capacity before the dispatch worker executes the callback. A reservation is not a callback admission and must not increment callback in-flight counters.

Reservation acquisition must be bounded by `maxPendingDeliveries`. If a consumer scope is saturated, the EventBus must report overload according to the public result contract and must not silently grow an unbounded per-consumer backlog.

A reservation lease must release every acquired reservation exactly once, whether the queued task runs, is rejected by the queue, is cancelled during shutdown, or exits through an exception. Partial fan-out must release reservations for consumers that do not retain the queued delivery.

The registry owns the budget state; EventBusCore owns the reservation workflow and queue interaction.

### 6.4 One-shot subscriptions

A one-shot subscription must become inactive atomically with its successful admission, before user callback invocation. Concurrent publications must not admit the same one-shot slot more than once.

The slot remains alive until its admitted callback has completed and all relevant waiters have unwound. One-shot deactivation is not permission to destroy the slot while delivery accounting is outstanding.

## 7. Subscription-handle lifecycle

The public `EventSubscription` is a move-only RAII handle. The registry must support the lifecycle semantics expected by that handle without exposing `Slot` or `ConsumerBudget` publicly.

- **Reset:** closes admission promptly and is idempotent. It does not wait for a callback that was already admitted.
- **ResetAndWait:** closes admission, then waits for the slot's in-flight callbacks and admission waiters to become idle, subject to the requested timeout.
- **Pause:** prevents new admission while preserving the registration and its identity.
- **Resume:** permits new admission only if the slot is still active.
- **WaitForIdle:** observes the slot's own in-flight and waiting state. It must not be confused with waiting for every subscription sharing the consumer budget.
- **Move construction/assignment:** transfers the sole RAII responsibility. The moved-from handle must become inert; replacing a handle must deactivate the previously owned registration.

A wait invoked from the same callback whose completion it is waiting for must fail safely rather than deadlock. Timeout and reentrant-wait outcomes must be deterministic and documented by the public handle API.

## 8. Lifetime and shutdown guarantees

The registry, slots, and consumer budgets must remain valid while any dispatch snapshot, callback accounting guard, reservation lease, or subscription handle can still refer to them.

The registry must not rely on raw pointers whose lifetime is shorter than a dispatch operation. Weak references are appropriate for lookup tables that must not extend budget lifetime indefinitely; shared references are required for active work.

Shutdown has two separate concerns:

1. Closing admission and deactivating registrations.
2. Waiting for already admitted work and EventBus worker tasks to finish or be cancelled according to the selected shutdown mode.

The registry is responsible for the first concern and for waking its waiters. It is not responsible for joining workers, draining the event queue, stopping retry workers, or declaring the EventBus stopped.

A dispatch snapshot captured before deactivation must remain memory-safe. Once deactivation is visible, that snapshot must not admit a new callback. A callback admitted before deactivation may finish, and its accounting guard must release all counters and notify idle/drain waiters.

## 9. Exception safety and failure behavior

Registry operations must preserve structural invariants if allocation, container growth, or synchronization operations fail.

- A failed subscription registration must not leave a partially indexed slot or a budget entry that falsely represents an active registration.
- A quota mismatch must fail before the new slot becomes visible.
- Failed admission must remove all tickets and release any reservation already acquired.
- Callback exceptions must not escape through registry bookkeeping or bypass in-flight release.
- Cleanup and deactivation paths must be idempotent.
- Notifications must follow state changes that can satisfy a wait predicate.
- Diagnostic counters must not be used as synchronization primitives.

The registry must not swallow failures in a way that reports successful admission or successful cleanup when the corresponding invariant was not achieved. Public error translation belongs to EventBusCore and the public EventBus result/exception contract.

## 10. Observability and privacy

The registry's counters provide bounded, low-overhead operational observations for each named consumer scope:

- Delivered callbacks.
- Failed callback attempts/outcomes, according to the EventBus metric definition.
- Admission rejections.
- Slow callbacks.
- Current in-flight and pending work.

Counter semantics must be stable and must distinguish attempts from terminal callback outcomes. A callback retry must not accidentally inflate a terminal-delivery count.

Consumer identity keys contain tenant, workspace, and project scope. They must not be emitted wholesale in logs or metrics labels without the applicable privacy and cardinality controls. Registry diagnostics should prefer bounded identifiers or the existing EventBus observability interfaces.

The registry must not persist consumer budgets. They are runtime admission state and are reconstructed from active subscriptions after process startup.

## 11. Complexity and resource bounds

The registry must keep subscription lookup proportional to the number of slots registered for the requested event type, not the total number of event types.

The consumer-budget lookup must use a hash-based or equivalent bounded-time index. Reclamation should be opportunistic or explicitly maintained, but it must not scan unrelated application data or perform I/O.

All waiting queues and asynchronous reservations must be bounded by the configured limits. The registry must not introduce unbounded background threads, timers, disk journals, or hidden retry loops.

The registry must remain an internal, dependency-light C++20 component. It should use standard-library synchronization and ownership primitives and must not acquire a dependency on rendering, editor, project UI, network transport, or platform-specific services.

## 12. API and encapsulation requirements

The header is private implementation detail despite residing under the installed EventBus include tree's `detail` directory.

- Keep registry types inside `GPlatform::Events::Detail`.
- Do not add registry types to the public umbrella headers or public EventBus facade.
- Do not export registry layout as a stable ABI.
- Keep the component focused on registry ownership and synchronization state.
- Keep event dispatch algorithms in EventBusCore/dispatch policy and worker execution in DispatchEngine.
- Avoid adding unrelated persistence, routing, schema, security, or retry responsibilities.
- Include only the standard and EventBus headers required by the declarations.
- Preserve C++20 compatibility and the project's warning-clean compilation policy.

Changes to the slot or budget layout must be reviewed against EventBusCore, EventSubscription, asynchronous reservation handling, shutdown, and all tests that exercise subscription lifecycle and consumer quotas.

## 13. Required verification

The registry contract is verified through the EventBus test suite. The existing relevant test executables are wired through `EventBus/tests/CMakeLists.txt`:

- `EventSubscriptionLifecycleTests`
- `EventCoreTests`
- `EventConcurrencyTests`

The module is built as C++20 through `GPlatformLevel1EventBus` and its `GPlatform::Events` alias. EventBus tests are opt-in through `GPLATFORM_EVENTS_BUILD_TESTS`; concurrency stress coverage can also be selected through `GPLATFORM_EVENTS_BUILD_STRESS_TESTS`. Sanitizer profiles are controlled by `GPLATFORM_EVENTS_SANITIZER` where supported.

### 13.1 Registration and identity

Verify that:

- Multiple event types with the same consumer identity share one budget.
- Different tenant, workspace, or project scopes never share a budget.
- Anonymous subscriptions receive independent budgets.
- Conflicting quota definitions are rejected without partially registering a slot.
- Repeated subscribe/reset cycles reclaim inactive registrations and expired weak budget entries.

### 13.2 Admission and fairness

Verify that:

- Slot and consumer in-flight limits are both enforced.
- FIFO tickets prevent later waiters from bypassing earlier eligible waiters.
- Timeout removes tickets from all queues and allows subsequent waiters to progress.
- Pause and reset wake blocked admission attempts.
- A one-shot slot admits at most one callback under concurrent publication.
- Pending asynchronous reservations are bounded and released exactly once.
- Saturation of one consumer does not prevent independent consumer scopes from receiving delivery.

### 13.3 Lifecycle and races

Verify that:

- Reset prevents new admission while an already admitted callback is allowed to finish.
- ResetAndWait returns only after the slot's own work is idle, or reports timeout.
- Self-wait is rejected without deadlock.
- Move construction and assignment preserve single-handle ownership.
- Global deactivation races safely with publication, subscription churn, and asynchronous dispatch snapshots.
- No inactive slot is reclaimed while an in-flight callback or admission waiter still depends on it.
- Shutdown wakes all registry waiters and leaves all counters and queues in a consistent terminal state.

### 13.4 Failure and instrumentation

Verify that:

- Exceptions from callbacks and filters cannot leak in-flight counters.
- Partial asynchronous fan-out releases reservations for rejected consumers.
- Delivered, failed, rejected, and slow-callback metrics have stable semantics.
- ThreadSanitizer is used for supported concurrency profiles; AddressSanitizer and UndefinedBehaviorSanitizer are used for their respective memory/undefined-behavior profiles.
- Repeated stress runs do not hang, leak admission tickets, or leave a consumer budget permanently occupied.

Tests must assert externally observable behavior and invariants. They should not couple unnecessarily to private container layout or implementation-specific field names.

## 14. Build and test workflow

From a configured repository build directory, build the EventBus and its selected tests using the project's normal CMake workflow. For example, a configuration that enables the EventBus unit suite may use:

```sh
cmake -S . -B build -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --target EventSubscriptionLifecycleTests EventCoreTests EventConcurrencyTests
ctest --test-dir build --output-on-failure -R 'GPlatform\\.Events\\.(EventSubscriptionLifecycleTests|EventCoreTests|EventConcurrency)$'
```

The exact generator, compiler, build directory, and dependency configuration are environment-specific. Do not infer that a test passed merely because its target is declared in CMake. Record the actual configure, build, and test results for the environment used.

For concurrency-sensitive changes, also configure a supported ThreadSanitizer profile and run the relevant test targets on a supported platform. Do not combine sanitizer profiles unless the CMake configuration explicitly supports that combination.

## 15. Change discipline

Any change to this component must:

1. Preserve the public EventBus and EventSubscription behavior unless an intentional API change is separately reviewed.
2. State which ownership or synchronization invariant is being changed.
3. Review the lock order and every condition-variable predicate affected by the change.
4. Review all exit paths for ticket, reservation, and in-flight cleanup.
5. Add regression tests for the new behavior and its relevant races.
6. Keep the registry independent of queue execution, durable storage, and application-layer concerns.
7. Update this contract when the intended ownership or behavioral guarantees change.

Do not treat a passing happy-path subscription test as sufficient evidence for a concurrency change. The acceptance bar includes lifecycle races, bounded admission, shutdown interaction, and exception-safe accounting.

## 16. Acceptance checklist

- [ ] Registry owns only subscription-index and consumer-budget state.
- [ ] Event-type lookup returns lifetime-safe snapshots.
- [ ] Consumer identity includes consumer, tenant, workspace, and project scope.
- [ ] Anonymous subscriptions do not accidentally share a budget.
- [ ] Quota configuration is consistent for a shared consumer scope.
- [ ] Registry and slot/budget lock responsibilities are explicit.
- [ ] No user callable runs under registry or admission locks.
- [ ] Admission tickets are FIFO, bounded, and removed on every exit path.
- [ ] Async reservations are distinct from in-flight callbacks and released exactly once.
- [ ] Reset, pause, resume, wait, and one-shot behavior are race-safe.
- [ ] Deactivation wakes waiters and is safe with existing dispatch snapshots.
- [ ] Reclamation cannot invalidate in-flight work or waiters.
- [ ] Metrics have bounded, documented semantics and respect privacy boundaries.
- [ ] Relevant lifecycle, core, concurrency, and sanitizer tests pass in the actual build environment.
- [ ] No registry implementation detail leaks into the public API or ABI.

## 17. Source-of-truth references

- `SubscriptionRegistry.hpp` — registry data structures and direct registry operations.
- `EventBusCore.hpp` — subscription creation, consumer-budget identity, admission, in-flight accounting, dispatch integration, and shutdown coordination.
- `DispatchEngine.hpp` and `DispatchEngine.hpp.md` — queue workers and drain ownership.
- `EventSubscription.hpp` — public RAII subscription lifecycle.
- `EventSubscriptionOptions.hpp` — consumer identity and admission policy.
- `EventContext.hpp` — event and scope metadata.
- `detail/README.md` — internal EventBus component ownership map.
- `tests/EventSubscriptionLifecycleTests.cpp`, `tests/EventCoreTests.cpp`, and `tests/EventConcurrencyTests.cpp` — lifecycle, quota, and concurrency regression coverage.
- `CMakeLists.txt` and `tests/CMakeLists.txt` — C++20 target, optional test profiles, and test registration.

This document describes the required contract for the registry. The implementation, public EventBus contract, CMake wiring, and executable tests remain the authorities for what is actually implemented and verified at a particular revision.
