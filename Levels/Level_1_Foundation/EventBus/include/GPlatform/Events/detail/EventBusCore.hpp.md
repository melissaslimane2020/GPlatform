# EventBusCore — Internal Event Bus Runtime Contract

> **Document type:** Header-level architecture and engineering contract  
> **Canonical header:** \`include/GPlatform/Events/detail/EventBusCore.hpp\`  
> **Canonical public facade:** \`include/GPlatform/Events/EventBus.hpp\`  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Namespace:** \`GPlatform::Events::Detail\`  
> **Language baseline:** C++20  
> **Status:** Normative design target for the internal core

## 1. Purpose and authority

\`EventBusCore\` is the internal runtime engine behind the stable \`GPlatform::Events::EventBus\` facade. Its responsibility is to coordinate the lifetime and execution of one event-bus instance and to enforce the contracts that connect publication, validation, routing, subscriptions, delivery, asynchronous work, durable delivery, distributed transport, diagnostics, and shutdown.

This document specifies what the component is required to guarantee. It is not a line-by-line commentary, a snapshot of every implementation detail, or a declaration that every desired guarantee has already been proven by tests. The implementation, public types, system-level documentation, CMake target, and tests remain the evidence sources for actual behavior.

The core is an implementation boundary, not a second public API. Application and subsystem code must consume the public facade and the public event contracts. Code outside the EventBus implementation must not include or depend directly on this detail header.

### 1.1 Primary design objective

The core must provide a coherent event runtime in which:

- an event has a validated identity and context before it enters a delivery path;
- routing, schema, classification, authentication, and authorization rules are consistently enforced;
- subscriber selection and delivery admission have explicit and deterministic semantics;
- synchronous and asynchronous publication have distinct, documented completion meanings;
- queues, callbacks, retries, workers, and persistent stores have bounded resource and lifetime rules;
- shutdown closes admission, resolves or cancels outstanding work according to the selected policy, and reports timeout or reentrancy honestly;
- failures remain observable and are never converted into success-shaped results;
- the public facade remains stable while internal ownership can evolve behind it.

### 1.2 Normative language

The words **MUST**, **MUST NOT**, **SHOULD**, **SHOULD NOT**, and **MAY** express requirements:

- **MUST / MUST NOT:** required for correctness, safety, or compatibility.
- **SHOULD / SHOULD NOT:** expected default; deviations require a documented reason and tests.
- **MAY:** an optional capability that must still obey the core invariants when enabled.

## 2. Architectural placement and ownership

### 2.1 Ownership

The EventBus system belongs to Level 1 Foundation. \`EventBusCore\` owns the coordination of a single bus instance. It does not own the business meaning or authoritative storage of arbitrary event payloads, project assets, scenes, game sessions, UI state, or higher-level domain workflows.

The core owns or coordinates:

1. the bus-instance state and configuration;
2. subscription registration and the live subscriber set;
3. dispatch admission and per-consumer concurrency budgets;
4. the asynchronous dispatch queue and worker lifecycle;
5. durable retry-worker registration and shutdown;
6. route-policy access for local and distributed delivery;
7. schema registry, middleware pipeline, event history, and metrics integration;
8. shutdown serialization, drain accounting, and worker completion.

The owning helper components encapsulate narrower state groups. The core coordinates them; it must not create duplicate authoritative registries, queues, retry-worker maps, or lifecycle state machines.

### 2.2 Public facade boundary

The supported application entry point is:

- \`GPlatform/Events/EventBus.hpp\` — the stable \`GPlatform::Events::EventBus\` facade.
- \`GPlatform/Events/Events.hpp\` — the supported aggregate include when the consumer needs the broader public event surface.

The facade may inherit or delegate to the internal core as an implementation technique. That technique does not make \`EventBusCore\` a supported public base class. The \`detail\` namespace is an explicit signal that consumers must not rely on its class layout, private helper types, state representation, or internal helper headers.

The core MUST NOT require consumers to construct \`State\`, \`SubscriptionRegistry\`, \`DispatchEngine\`, \`DurableDelivery\`, \`DistributedGateway\`, or \`LifecycleCoordinator\` directly.

### 2.3 Ownership map

| Concern | Canonical owner | Core's responsibility |
|---|---|---|
| Public bus API | \`EventBus\` facade | Implement the facade's runtime behavior |
| Event context and identity | Public event value types | Validate and propagate them without redefining them |
| Subscription handles | \`EventSubscription\` | Create and maintain valid handle-to-slot control |
| Subscription slots and consumer quotas | \`SubscriptionRegistry\` | Coordinate snapshots, admission, and delivery |
| Queue and dispatch workers | \`DispatchEngine\` plus \`EventQueue\` | Submit work, account for it, and stop it safely |
| Retry workers | \`DurableDelivery\` and retry-worker type | Register, wake, and stop workers under explicit lifetime rules |
| Route policy | \`DistributedGateway\` / \`EventRouter\` | Request policy decisions and enforce them consistently |
| Lifecycle transition | \`LifecycleCoordinator\` | Serialize shutdown and publish terminal state |
| Schemas | \`EventSchemaRegistry\` | Enforce schema identity, version, and validation |
| Middleware | \`EventMiddlewarePipeline\` | Invoke the correct phase and preserve terminal outcomes |
| History and metrics | \`EventHistory\` / \`EventMetrics\` | Record outcomes and expose coherent snapshots |
| Persistence formats | Outbox, checkpoint, journal and store types | Orchestrate their contracts without replacing their storage ownership |
| Distributed protocol and transport | Distributed protocol, node and transport types | Coordinate serialization, sending, ACK validation, retry and recovery |

## 3. Core invariants

Every implementation and refactoring of this component MUST preserve the following invariants.

### 3.1 One authoritative state per bus

A bus instance has one shared runtime state. Copies of the core or facade MUST NOT create ambiguous aliases to independent or partially shared state. The public bus is non-copyable unless a future API explicitly defines a different ownership model.

Internal tasks may retain shared ownership of the state they need so that accepted work cannot access a destroyed state object. Shared state ownership does not authorize callbacks to outlive the objects they reference; callback and sender captures must have their own explicit lifetime contract.

### 3.2 Admission closes before teardown

Once the bus enters \`Stopping\`:

- new publication and new background work MUST be rejected;
- no new subscription delivery may be admitted after the relevant cancellation boundary;
- already admitted callbacks MUST retain valid state until completion;
- drain mode MUST permit only the work explicitly accepted before shutdown;
- non-drain mode MUST cancel queued work that has not begun, while accurately accounting for every cancelled task;
- terminal \`Stopped\` state MUST NOT be published while owned workers or admitted callbacks can still access destroyed state.

### 3.3 No callback under an internal registry lock

Arbitrary user callbacks, filters, completion handlers, middleware, audit sinks, authorization providers, serializers, transport operations, and retry callbacks MUST NOT be invoked while holding a broad registry/state mutex.

Narrow per-subscription admission synchronization MAY be used to reserve a callback slot. The reservation lock MUST be released before invoking user code. Any exception to this rule requires a written lock-order proof and reentrancy tests.

### 3.4 Accounting is balanced

Every accepted asynchronous task increments pending accounting exactly once and decrements it exactly once, including:

- successful execution;
- callback or middleware failure;
- queue rejection after provisional accounting;
- drop-oldest eviction;
- cancellation during shutdown;
- exceptions escaping a task boundary.

Every admitted callback increments in-flight accounting exactly once and releases it through scope-bound cleanup. Counters MUST NOT underflow, leak, or report idle while work remains active.

### 3.5 No false delivery guarantee

The core MUST distinguish:

- accepted into an in-memory queue;
- processed locally by one or more callbacks;
- serialized and persisted in an outbox;
- accepted by a transport;
- acknowledged by a remote consumer;
- committed by an application-owned transactional consumer.

These states are not interchangeable. A successful send is not proof of remote processing. A local callback plus a separate checkpoint write is not automatically exactly-once processing. The returned result MUST express the strongest state actually established.

## 4. Runtime state model

The bus lifecycle is a monotonic state machine:

~~~text
Created
   |
   | successful construction and worker startup
   v
Running
   |
   | first accepted shutdown request
   v
Stopping
   |
   | all required work stopped, joined, and deactivated
   v
Stopped
~~~

### 4.1 State meanings

| State | Required meaning |
|---|---|
| \`Created\` | Configuration and owned state exist; publication is not yet available |
| \`Running\` | The bus accepts operations permitted by configuration |
| \`Stopping\` | New admission is closed; the selected drain/cancel policy is being completed |
| \`Stopped\` | All bus-owned worker activity is complete and subscriptions are deactivated |

Construction MUST validate configuration before starting workers. Invalid configuration MUST fail construction with a clear error and MUST NOT leave partially running threads or externally visible registrations.

If worker creation fails partway through construction, already created workers MUST be signalled and joined before the construction failure escapes. The object must not leak a joinable thread or publish a usable running state after partial initialization.

### 4.2 Idempotency and serialization

Shutdown requests MUST be serialized. Only one caller may own the transition and final join sequence at a time. Repeated shutdown calls MUST be safe and MUST observe the same terminal state or an explicit in-progress/timeout result.

The implementation MUST avoid holding a lifecycle mutex while waiting for arbitrary callback completion if doing so could prevent the callback from making progress or invoking permitted bus operations.

### 4.3 Reentrant shutdown

A callback that invokes shutdown on the same bus creates a special case: synchronously waiting for the current callback to finish would wait on itself.

The core MUST detect this condition and return an explicit reentrant outcome, or perform a clearly documented deferred stop request. It MUST NOT deadlock, self-join, detach a worker that still references state, or claim the bus is fully stopped before completion.

## 5. Construction and configuration contract

The constructor accepts an \`EventBusConfig\` value and creates a self-contained bus runtime.

Before any worker starts, it MUST validate at least:

- queue capacity is non-zero;
- worker count is non-zero;
- enqueue timeout is valid and non-negative;
- history capacity is non-zero;
- queue overflow policy is recognized;
- authentication requirements have a usable access controller;
- persistent route-policy requirements have a usable bootstrap operation;
- any configured resource limits and policy combinations are internally consistent.

Configuration is a value snapshot for the lifetime of the bus unless a specific setting is explicitly designed for safe runtime mutation. Consumers MUST NOT assume that mutating the original configuration object after construction changes the running bus.

If route-policy persistence is mandatory, bootstrap MUST complete and report a healthy persistence state before the bus becomes available. Failure MUST prevent successful construction.

Defaults MUST be safe and bounded. Unbounded worker creation, unbounded pending delivery, unbounded history, or silent fallback to weaker security policy are prohibited.

## 6. Subscription registration and ownership

### 6.1 Registration

Typed subscription registration binds:

- an event type;
- a callback accepting the event and optionally its context;
- an optional filter;
- subscription options;
- an explicit consumer identity and scope when shared quota semantics are required.

The core MUST reject invalid options before publishing a slot. It MUST ensure that a callback object is retained for as long as a slot can execute it. A slot MUST NOT retain a reference to a temporary callable supplied by the caller.

A subscription handle is move-only RAII ownership. Destroying or resetting the handle deactivates the corresponding registration. Moving a handle transfers that control; it must not duplicate cancellation authority.

### 6.2 Slot identity and snapshots

Each registered slot has a stable lifetime identity independent of its event type. A slot selected for a publication MUST remain the same slot through the publication's execution, even if the registry is concurrently modified.

For asynchronous publication, the selected subscriber set MUST be captured at the acceptance boundary. A subscriber registered after that boundary MUST NOT receive an already accepted event. A subscriber removed before its callback is admitted MUST be skipped. A replacement subscription MUST NOT inherit an earlier slot's pending delivery.

The snapshot retains safe ownership of the selected slot objects, not permission to invoke inactive slots.

### 6.3 Ordering

When priority ordering is enabled, callbacks MUST be invoked in the documented priority order. Equal-priority registrations MUST preserve deterministic registration order for a given snapshot unless the public contract explicitly states otherwise.

Ordering does not imply parallel callback execution order across independent workers or separate publications. The documentation and result semantics must not promise a global total order that the runtime does not enforce.

### 6.4 One-shot, pause, resume and reset

- A one-shot subscription MUST atomically close further admission when its one allowed callback is admitted.
- Pause MUST prevent new callback admission without invalidating the handle.
- Resume MUST restore admission only if the slot is still active and the bus is in a state that permits delivery.
- Reset MUST close admission promptly and be idempotent.
- Reset MUST NOT invalidate a callback that was already admitted.
- Reset-and-wait MUST deactivate first, then wait for the slot's in-flight callbacks to finish.
- Waiting from the same callback being awaited MUST be detected and must return a non-success outcome rather than deadlock.

### 6.5 Callback lifetime

The callback's captured dependencies MUST outlive all invocations. The core owns the callback wrapper, not arbitrary objects captured by the callback. Consumers are responsible for capturing shared ownership or otherwise proving that referenced objects remain alive until the subscription has been reset and drained.

## 7. Consumer concurrency and backpressure

The runtime MUST support explicit per-subscription and, where configured, shared per-consumer admission limits.

A consumer scope may include consumer identity and isolation dimensions such as tenant, workspace, and project. Scope keys MUST be unambiguous and collision-safe. Two distinct scopes MUST NOT accidentally share a quota.

### 7.1 Admission accounting

The runtime distinguishes:

- callbacks currently in flight;
- synchronous callers waiting for admission;
- asynchronous reservations already accepted for the consumer;
- asynchronous callbacks currently executing;
- pending-delivery quota and rejection counts.

A queued reservation MUST be released on every exit path, including queue cancellation and exception. A worker MUST NOT wait forever for a reservation whose owning task has been dropped or cancelled.

### 7.2 Fairness

If the public options promise FIFO admission, ticket allocation and release MUST preserve FIFO order for the relevant slot and consumer scope. A timeout, reset, pause, or shutdown MUST remove a waiter without leaving a gap that blocks later waiters.

The implementation SHOULD avoid starvation between independent consumer scopes. A saturated consumer MUST NOT consume every worker indefinitely when independent events can still make progress.

### 7.3 Boundedness

The queue, per-consumer pending work, retry scheduling, history, and diagnostic buffers MUST have explicit bounds or retention policies. Rejection, dropping, or backpressure MUST be observable through results and metrics.

Blocking admission MUST use a deadline or a documented infinite-wait option. A blocked producer MUST be awakened when the slot is reset, the bus stops, or capacity becomes available.

## 8. Publication and dispatch pipeline

The core supports several distinct publication paths. Each path MUST share the relevant validation, routing, authorization, and observability rules; no path may bypass a security or schema invariant merely because it is synchronous, asynchronous, durable, or distributed.

### 8.1 Local synchronous publication

A synchronous publication MUST:

1. establish publication metadata and event identity;
2. validate event context and required source metadata;
3. resolve the registered schema and stable event type;
4. enforce schema version, payload/context limits, and classification;
5. evaluate route policy;
6. authenticate and authorize the producer when configured;
7. validate the payload when schema validation is enabled;
8. snapshot the eligible subscription set;
9. apply middleware in the correct phase;
10. admit and invoke eligible callbacks;
11. aggregate delivery and failure outcomes;
12. record history, metrics, and permitted audit evidence.

The call completes only after the synchronous dispatch path has produced its result. The result must report partial delivery accurately if some consumers succeeded while others were rejected or failed.

### 8.2 Local asynchronous publication

Asynchronous publication has two completion boundaries:

- **Acceptance result:** whether the event entered the bounded queue.
- **Completion result:** what happened when the worker later dispatched it.

The immediate return MUST NOT claim callback delivery. It reports queue acceptance or the exact rejection reason. If a completion callback is supplied, it receives the terminal dispatch result after processing and MUST be isolated from exceptions so that a throwing completion callback cannot terminate the worker.

At acceptance, the implementation MUST atomically coordinate:

- bus-running check;
- event/context validation required before queueing;
- selected subscriber snapshot;
- per-consumer reservation;
- queue capacity/overflow policy;
- pending-task accounting.

If queue insertion fails, every provisional reservation and counter MUST be rolled back. If the queue drops older work, the dropped tasks' pending counts and consumer reservations MUST be released exactly once.

### 8.3 Middleware

Middleware phases MUST be explicit. A phase intended to run before persistence must not be silently moved after persistence; a phase intended to run before delivery must not be skipped by an alternate path.

Middleware execution MUST preserve the distinction between rejection, failure, storage success, queue acceptance, local delivery, and transport acceptance. Middleware exceptions MUST become structured failures and MUST NOT escape a worker boundary or produce a false success.

Middleware callbacks are user code and follow the same lock and lifetime restrictions as subscriber callbacks.

## 9. Durable publication and replay

### 9.1 Durable acceptance

A durable publication MUST establish a stable event type and identity, validate context and schema policy, serialize the payload, enforce size limits, and persist the complete outbox record before reporting that the event is stored.

The durable record SHOULD preserve all fields required to reconstruct delivery semantics, including event ID, sequence, schema version, event type, tenant/workspace/project scope, channel, partition key, idempotency key, correlation/causation identity, timestamps, priority, classification, trace context, retention metadata, and payload bytes.

A successful append is evidence of persistence according to the outbox's own durability contract. It is not proof of consumer delivery.

### 9.2 Local durable delivery

After durable storage, the core may attempt local delivery. The outbox record MUST remain pending when there is no compatible subscriber, authorization denies delivery, the callback fails, or acknowledgement cannot be committed.

Acknowledgement MUST occur only after the required delivery condition is satisfied. If acknowledgement fails after callback success, the result MUST explain the ambiguity and the possibility of redelivery. Consumers must therefore be idempotent or use an application-owned atomic transaction.

### 9.3 Replay

Replay MUST:

- enumerate pending records through the outbox contract;
- enforce expiration and retention rules;
- validate type and schema compatibility;
- decode with a bounded, explicit serializer;
- reconstruct the original context without inventing missing identity;
- preserve ordering requirements for each stream or partition;
- avoid acknowledging records that were not successfully processed;
- report examined, matched, delivered, failed, and remaining counts accurately.

A decode failure or incompatible schema MUST remain visible and recoverable according to the owning persistence policy.

### 9.4 Checkpointed and transactional consumers

A checkpointed subscription requires a stable consumer identity and valid stream scope. It MUST reject missing or zero sequence values when sequence-based progress is required. Duplicate or older sequence values may be skipped only under the documented checkpoint comparison rule.

A checkpoint written after an external side effect is not atomic with that side effect. The core MUST NOT describe this arrangement as exactly-once. Exactly-once effects require an application-owned transaction that commits the side effect and the consumer's durable cursor atomically. The transactional adapter is responsible for that atomicity; the core reports failure when the adapter does not commit.

## 10. Distributed delivery and acknowledgement

Distributed transport is a separate boundary from local callback dispatch.

Before sending, the core MUST validate:

- node readiness;
- explicit stable event ID and monotonic sequence where required;
- stable event type and registered schema;
- event classification and payload/context bounds;
- route policy for distributed publication;
- producer authentication and authorization;
- serialization and protocol frame bounds.

### 10.1 Transport result

A transport-accepted frame means only that the transport accepted the send operation. It MUST NOT be reported as remote processing completion.

### 10.2 Durable distributed delivery

For durable distributed delivery, the core MUST persist the outbox item before the first send attempt. It MUST persist attempt/ACK deadlines and retry scheduling state before relying on them. Retry workers must be owned by the bus lifecycle and must not outlive their sender dependencies.

### 10.3 ACK validation

An ACK MUST be validated against the expected peer, consumer, event ID, sequence, partition, destination, topic, and frame metadata. An unrelated or stale ACK MUST NOT acknowledge a pending record.

The outbox record may be acknowledged only after the ACK is authenticated/validated and the outbox commit succeeds. Failure to persist the acknowledgement MUST remain a storage failure, not a successful delivery.

### 10.4 Retry and quarantine

Retry policy MUST be bounded, validated, and explicit about attempt count, delay, jitter, and expiry. Exhausted or permanently invalid records may be quarantined through the dead-letter owner. Quarantine must preserve enough provenance to investigate and recover the event without exposing data beyond its classification policy.

## 11. Security, privacy and data classification

Security enforcement is part of the dispatch contract, not an optional side effect of a particular API overload.

The core MUST consistently enforce:

- producer authentication when required;
- producer authorization for publish operations;
- consumer authorization for delivery;
- schema ownership and consumer allow-lists;
- route restrictions and field-level policy where applicable;
- registered-schema requirements for sensitive data;
- payload and metadata size limits;
- classification-aware audit redaction;
- retention and deletion policy.

Confidential or restricted data MUST NOT bypass schema and access-controller requirements through local, asynchronous, durable, replay, or distributed entry points.

### 11.1 Audit

Audit records MUST identify the operation and outcome while respecting data classification. Sensitive source, subject, reason, tenant, workspace, or channel fields MUST be redacted according to the governing classification policy.

Audit sinks are external callbacks. Their failures MUST be handled according to an explicit policy and MUST NOT corrupt dispatch accounting or terminate worker threads.

### 11.2 Error messages and diagnostics

Error messages MUST be actionable but MUST NOT include credentials, authentication proofs, payload contents, or secret-bearing transport data. Diagnostics SHOULD use stable event IDs, schema names, operation types, and bounded error descriptions.

## 12. Error and result semantics

All failure paths MUST be represented by the public result/status contract. The core must not collapse different failure causes into one generic success/failure bit where that would hide operationally important distinctions.

The result model SHOULD distinguish at least:

- invalid or rejected event context;
- schema validation failure or incompatibility;
- authentication and authorization denial;
- stopped bus;
- queue full, timeout, or closed queue;
- consumer overload or admission timeout;
- no eligible subscribers;
- listener/filter failure;
- middleware rejection/failure;
- persistence/storage failure;
- transport failure;
- durable-but-pending state;
- remote processing acknowledgement;
- shutdown timeout, invalid timeout, and reentrant shutdown.

A partial fan-out result MUST include the delivered count and a clear explanation that other matching consumer scopes did not receive the event. The core MUST NOT report all-consumer success when any required consumer failed or was rejected.

Unknown exceptions MUST be contained at callback/worker boundaries and converted into a stable failure result. The implementation SHOULD preserve useful exception text when safe, and MUST provide a deterministic fallback for non-standard exceptions.

## 13. Concurrency and lock discipline

### 13.1 Shared-state protection

Every mutable field MUST have one documented synchronization strategy: mutex, atomic, immutable-after-publication, thread confinement, or ownership transfer. Mixed synchronization without a clear happens-before relationship is prohibited.

Atomic memory ordering MUST be no weaker than the state transition requires. An atomic active flag alone does not protect callback captures, slot lifetime, in-flight counters, or associated condition-variable predicates.

### 13.2 Lock ordering

The implementation MUST document and preserve a lock order for registry, slot/consumer budget, queue, retry-worker registry, lifecycle, and drain coordination. It MUST avoid acquiring a higher-level lock while holding a lower-level callback lock if another path can acquire them in reverse order.

No condition-variable wait may use a predicate whose state can only be changed by a thread blocked on the same lock.

### 13.3 Reentrancy

Nested publication from a callback may be supported, but the behavior must be deliberate and tested. Reentrancy tracking MUST be scoped and exception-safe. Callback-originated operations must not cause self-wait, self-join, or lock recursion beyond the explicitly supported policy.

### 13.4 Thread creation and joining

Every worker has one clear owner and one join path. A worker MUST be signalled before join. No join may occur while holding a lock required by that worker to exit. A worker MUST NOT be detached while it can access bus state, callbacks, stores, or sender dependencies.

If a deferred join mechanism is required for reentrant destruction, it must retain the thread object and all state needed until the join completes. Its lifetime and process-shutdown behavior must be explicit.

## 14. Shutdown and drain contract

The shutdown API supports a bounded wait and an explicit drain choice.

### 14.1 Drain mode

With drain enabled:

1. transition to \`Stopping\`;
2. close new queue admission while preserving accepted queued work;
3. request retry-worker stop and wait for their bounded termination;
4. allow accepted dispatch tasks and admitted callbacks to finish;
5. wait until pending tasks, active dispatches, and worker exits satisfy the drain predicate;
6. join workers;
7. deactivate all remaining subscriptions;
8. publish \`Stopped\`.

### 14.2 Cancel mode

With drain disabled:

1. transition to \`Stopping\`;
2. close the queue and cancel work not yet started;
3. release all associated pending counts and reservations exactly once;
4. allow already running callbacks to finish safely;
5. stop retry workers and join dispatch workers;
6. deactivate subscriptions;
7. publish \`Stopped\`.

Cancel mode MUST NOT terminate a callback unsafely or destroy memory still in use by an admitted callback.

### 14.3 Timeout

A timeout MUST use a monotonic clock and one absolute deadline shared across all shutdown stages. Each stage receives only the remaining budget. The timeout MUST NOT be restarted independently for each worker.

If the deadline expires, return \`TimedOut\`, preserve \`Stopping\`, and retain enough state for a later shutdown call to finish. A timeout is not proof of failure to stop permanently; it is proof that completion was not achieved within the requested budget.

Negative timeouts MUST be rejected as invalid. Infinite timeout behavior MUST be explicit.

## 15. Observability

The core exposes or contributes to:

- bus lifecycle state;
- queue depth, capacity and oldest-event age;
- configured worker count and worker exit state;
- pending tasks and active dispatches;
- active subscription count;
- per-consumer in-flight and pending delivery counts;
- published, queued, delivered, rejected, failed, cancelled and overloaded outcomes;
- callback, enqueue, storage, retry and acknowledgement latency;
- retry-worker, storage and transport health;
- bounded event history;
- audit records subject to classification policy.

Metrics and snapshots MUST be safe to query concurrently with publication and shutdown. A snapshot may be momentarily approximate, but its fields must be internally meaningful and must not read data races.

Observability code MUST NOT block real-time or latency-sensitive callbacks on unbounded I/O. Exporters and sinks are consumers of snapshots, not owners of core state.

## 16. Resource and performance requirements

The core is a foundational runtime component and must remain predictable under load.

- Queue and pending-delivery storage MUST be bounded.
- Worker count MUST be explicit and validated.
- Per-consumer quotas MUST prevent one consumer from exhausting all dispatch capacity.
- Event history MUST use a bounded retention policy.
- Payload copies and type-erasure allocations SHOULD be minimized without weakening lifetime safety.
- Expensive serialization, persistence, transport, and retry delays MUST not run under registry locks.
- Slow callbacks MUST be measurable.
- Backpressure and overload MUST be visible to publishers and operators.
- A benchmark result MUST identify workload, configuration, build mode, hardware, and measurement method; no performance claim may be inferred from implementation shape alone.

The core MUST prefer correctness and bounded resource behavior over an unmeasured micro-optimization.

## 17. Dependencies and build contract

The EventBus owner is built as the Level 1 EventBus library target. The current system CMake contract establishes:

- target: \`GPlatformLevel1EventBus\`;
- public aliases: \`GPlatform::Level1::EventBus\`, \`GPlatformEvents\`, and \`GPlatform::Events\`;
- language feature: C++20;
- production dependencies: \`Threads::Threads\` and \`OpenSSL::Crypto\`;
- Windows socket dependency: \`ws2_32\` on Windows;
- public include root: the EventBus system's \`include\` directory;
- installed public EventBus headers under the package include directory.

The detail header is an implementation dependency of the public facade and is installed with the EventBus include tree for compilation of the facade. Its installation does not make it a supported external API.

The core MUST NOT introduce a dependency from Level 1 to a higher architecture level. Higher-level systems consume EventBus through the owner-exported target and public facade. The core must not depend on editor, project, scene, renderer, game-runtime, or UI implementations.

Test, fuzzing, benchmark, and sanitizer dependencies MUST remain opt-in and MUST NOT become accidental production requirements.

## 18. Testing and verification contract

Tests belong to the EventBus owner unless they explicitly verify an integration boundary owned by another system. The test suite must exercise public behavior through \`GPlatform/Events/EventBus.hpp\` or the supported aggregate include. Tests that inspect implementation details may supplement, but must not replace, public contract tests.

### 18.1 Construction and configuration

- valid configuration starts the expected worker set;
- invalid queue, timeout, history, worker, authentication, and route bootstrap combinations fail safely;
- partial worker-start failure cleans up all started workers;
- construction failure does not leave joinable threads.

### 18.2 Subscription lifecycle

- move construction and move assignment transfer cancellation ownership;
- destructor and repeated reset deactivate exactly once;
- reset prevents future admission but does not invalidate an admitted callback;
- reset-and-wait observes in-flight completion;
- self-wait is detected;
- pause/resume and one-shot semantics are correct;
- stale slots are pruned only after they are inactive and idle;
- callback captures remain alive until all admitted invocations complete.

### 18.3 Publication and routing

- synchronous and asynchronous results have distinct acceptance/completion meanings;
- schema validation, event type identity, context limits, classification, and routing are enforced on every path;
- authorization denial never reaches a callback;
- middleware ordering and exception handling are stable;
- fan-out reports partial delivery correctly;
- callback and filter exceptions do not escape worker boundaries.

### 18.4 Concurrency and backpressure

- concurrent publishers and subscription churn;
- enqueue rejection, timeout, drop-oldest and queue close;
- per-slot and shared-consumer quota enforcement;
- FIFO admission and waiter cancellation;
- asynchronous subscriber snapshots;
- no delivery to late subscribers for already accepted work;
- no delivery to cancelled snapshot slots;
- independent consumers continue making progress under another consumer's saturation;
- no lost wakeups, deadlocks, counter underflow, or premature idle reports.

### 18.5 Durable and distributed behavior

- outbox append, duplicate identity, persistence failure and acknowledgement failure;
- replay, schema incompatibility, expiry and retention;
- checkpoint duplicate suppression and sequence validation;
- transactional adapter failure and commit semantics;
- distributed envelope/frame bounds and malformed input;
- ACK peer/consumer/event/sequence/partition mismatch;
- retry deadline persistence, retry exhaustion and quarantine;
- sender dependency lifetime through worker shutdown.

### 18.6 Shutdown

- drain completes accepted work;
- cancel releases queued reservations and counts;
- active callbacks keep state alive;
- timeout returns within the requested deadline;
- a later shutdown call can complete after timeout;
- reentrant shutdown never self-joins or deadlocks;
- all workers are joined before \`Stopped\` is published.

### 18.7 Tooling profiles

Use the owning CMake options where supported:

- \`GPLATFORM_EVENTS_BUILD_TESTS\`;
- \`GPLATFORM_EVENTS_BUILD_STRESS_TESTS\`;
- \`GPLATFORM_EVENTS_BUILD_FUZZERS\`;
- \`GPLATFORM_EVENTS_BUILD_BENCHMARKS\`;
- \`GPLATFORM_EVENTS_SANITIZER\` with the supported \`NONE\`, \`ADDRESS\`, \`THREAD\`, or \`UNDEFINED\` profiles.

Fuzzing requires a supported Clang/libFuzzer toolchain. Thread sanitizer is not available on every platform/compiler. Tests must be reported as **run** only after actual execution, with command, toolchain, exit status, and relevant limitations recorded.

### 18.8 Existing test anchors

The current EventBus test tree includes focused suites such as:

| Test file | Contract area |
|---|---|
| \`tests/EventCoreTests.cpp\` | Publish/subscribe, async completion, consumer admission, queue snapshots |
| \`tests/EventConcurrencyTests.cpp\` | Concurrent publishers and subscription churn |
| \`tests/EventSubscriptionLifecycleTests.cpp\` | RAII, reset/wait, pause/resume, quotas and shutdown timeout |
| \`tests/EventBusFacadeCompatibilityTests.cpp\` | Public facade construction, non-copyability and lifecycle |
| \`tests/EventDurabilityTests.cpp\` | Durable delivery behavior |
| \`tests/EventRoutingContractTests.cpp\` | Routing contract |
| \`tests/DistributedReliabilityTests.cpp\` | Distributed retry and reliability |
| \`tests/DistributedSecurityProviderTests.cpp\` | Distributed security boundary |

The presence of a test source file is not evidence that it has been built or executed. New tests must be registered by the owning test CMake configuration and must verify observable outcomes, not merely internal counters.

## 19. Related implementation and documentation

The core must remain aligned with these owner-defined components and documents:

- \`EventBus.hpp\` — public facade.
- \`EventBusTypes.hpp\` — public lifecycle, snapshot and durable receipt types.
- \`EventBusConfig.hpp\` — configuration and validation policy.
- \`EventSubscription.hpp\` and \`EventSubscriptionOptions.hpp\` — RAII handle and subscription policy.
- \`EventContext.hpp\` — event identity, metadata, classification and validation.
- \`EventSchemaRegistry.hpp\` / \`EventSchema.hpp\` — schema identity and validation.
- \`EventMiddlewarePipeline.hpp\` — middleware phases.
- \`EventQueue.hpp\` / \`EventQueuePolicy.hpp\` — bounded asynchronous queue.
- \`EventOutbox.hpp\`, \`EventCheckpointStore.hpp\`, \`EventDeadLetterStore.hpp\` — durable storage boundaries.
- \`Distributed/DistributedEventNode.hpp\`, distributed envelope/ACK and retry-worker types — transport boundary.
- \`detail/SubscriptionRegistry.hpp\` — slot and consumer-budget ownership.
- \`detail/DispatchEngine.hpp\` — queue and worker ownership.
- \`detail/DurableDelivery.hpp\` — retry-worker ownership.
- \`detail/DistributedGateway.hpp\` — route-policy gateway.
- \`detail/LifecycleCoordinator.hpp\` — lifecycle transition ownership.
- \`detail/README.md\` — internal ownership map.
- \`EventBus/README.md\` — system-level architecture and usage.
- \`EventBus/CMakeLists.txt\` — target, dependency, installation and test options.
- \`Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md\` — architecture ownership.
- \`Levels/TEST_OWNERSHIP.md\` — test placement and classification.

These references define neighboring contracts. They do not authorize this core to absorb the responsibilities owned by those components.

## 20. Change protocol

Any change to \`EventBusCore\` MUST be reviewed against the following sequence:

1. Identify the exact public behavior or internal invariant being changed.
2. Identify the single owning helper component for any new state.
3. Check public facade compatibility and all relevant consumers.
4. Check synchronous, asynchronous, durable, replay, and distributed paths for policy parity.
5. Prove callback lifetime, state lifetime, lock order, accounting, and shutdown behavior.
6. Add deterministic regression tests at the EventBus owner.
7. Update this contract and the EventBus system documentation when semantics change.
8. Verify the owner CMake target, installation surface, and test registration.
9. Run the narrowest relevant tests, then broader concurrency/sanitizer profiles available.
10. Review the final diff and report what was actually tested versus not run.

Do not add a second registry, dispatch engine, queue, retry manager, or lifecycle coordinator to solve a local problem. Extend the existing owner or introduce a narrowly owned helper with a documented reason.

## 21. Acceptance checklist

A change to this core is acceptable only when all applicable statements are true:

- [ ] The public \`EventBus\` facade remains the supported entry point.
- [ ] No higher-level dependency or duplicate domain owner is introduced.
- [ ] Configuration is validated before workers start.
- [ ] Every asynchronous task and callback has explicit lifetime and accounting.
- [ ] Subscriber snapshots and cancellation semantics are deterministic.
- [ ] Per-consumer admission is bounded and recoverable on every exit path.
- [ ] Callbacks and external hooks execute outside broad internal locks.
- [ ] Sync, async, durable and distributed paths enforce the required security/schema/routing rules.
- [ ] Results distinguish queue acceptance, local delivery, persistence, transport acceptance and remote acknowledgement.
- [ ] Retry and sender dependencies are owned through shutdown.
- [ ] Shutdown is monotonic, deadline-aware, reentrant-safe and join-complete before \`Stopped\`.
- [ ] Metrics, history and audit remain safe, bounded and classification-aware.
- [ ] Owner-level tests cover the changed behavior and relevant race/failure cases.
- [ ] Build/install/test configuration remains aligned with the owning EventBus target.
- [ ] Documentation describes the intended contract without claiming unverified implementation behavior.

---

**Governing principle:** \`EventBusCore\` is the coordinator of one bounded, policy-enforcing, observable event runtime. It must preserve clear ownership, truthful delivery guarantees, safe callback lifetimes, balanced concurrency accounting, and deterministic shutdown while remaining hidden behind the stable public EventBus facade.
