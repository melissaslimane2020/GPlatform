# LifecycleOrchestrator.hpp — Lifecycle Orchestration Contract

> **Document type:** normative architecture and API contract  
> **Owning subsystem:** Level 1 — Foundation / DependencyGraph / Subsystems  
> **Public header:** `GPlatform/Subsystems/LifecycleOrchestrator.hpp`  
> **Namespace:** `GPlatform::Subsystems`  
> **Status:** target-state specification. This document describes what the orchestrator is required to guarantee; it is not evidence that every guarantee is already implemented.

## 1. Purpose

`LifecycleOrchestrator` is the single authority that coordinates the runtime lifecycle of a registered set of subsystems. It converts a validated, revision-consistent dependency plan into ordered lifecycle operations, maintains an authoritative state for each subsystem, contains failures, performs compensating cleanup, supports controlled recovery, and publishes observable lifecycle outcomes.

It is not a second dependency resolver, a subsystem factory, a service locator, a scheduler, or a place to implement subsystem-specific work. It coordinates lifecycle callbacks supplied by registered descriptors and delegates specialized policy to the registry, resolver, transaction/rollback facilities, diagnostics, metrics, and observer contracts.

The orchestrator must make the following properties explicit:

- dependency-safe ordering for initialization, start, stop, and shutdown;
- deterministic behavior for a fixed registry revision and platform/capability input;
- no partially published successful lifecycle transition;
- well-defined ownership of the registry while a lifecycle session is active;
- exception containment and preservation of primary plus cleanup failures;
- safe observer notification without calling user code while internal locks are held;
- idempotent or explicitly rejected repeated operations;
- bounded, explainable recovery rather than silently resetting state;
- observable results that distinguish success, failure, rollback, and incomplete cleanup.

## 2. Architectural position and ownership

The subsystem belongs to **Level 1 Foundation**. Higher levels may register adapters for their systems, but must not bypass this orchestration boundary to independently mutate lifecycle state.

### 2.1 Owns

The orchestrator owns:

1. the lifecycle session associated with one registry;
2. the immutable dependency plan accepted for that session;
3. the authoritative runtime state map keyed by stable `SubsystemId`;
4. serialization of lifecycle commands for that session;
5. the transaction boundary for each multi-subsystem phase;
6. aggregation of primary and compensating failures;
7. dispatch of lifecycle state and failure notifications;
8. per-operation lifecycle measurements and correlated diagnostics.

### 2.2 Does not own

It must not own or duplicate:

- dependency discovery, validation, cycle detection, or topological sorting (owned by `DependencyResolver`, `DependencyValidator`, and plan-building facilities);
- descriptor registration or descriptor storage (owned by `SubsystemRegistry`);
- subsystem implementation resources, threads, devices, handles, or service state;
- global application scheduling or arbitrary job execution;
- persistent application configuration;
- domain-specific recovery policy;
- user-interface state or presentation.

### 2.3 Dependency direction

The intended dependency direction is:

```text
Subsystem adapters / application composition
                 |
                 v
       LifecycleOrchestrator
          |      |       |
          v      v       v
   Dependency  Registry  Diagnostics / Metrics
    Resolver      |
          |       |
          v       v
     DependencyPlan + LifecycleCallbacks
                 |
                 v
       concrete subsystem implementations
```

The orchestrator may depend on lower-level subsystem contracts. Lower-level Foundation systems must not depend on this orchestrator. Domain adapters should translate their own lifecycle semantics into `LifecycleCallbacks`; they must not make the orchestrator aware of renderer, player, cooker, scene, memory, or platform implementation details.

## 3. Required public contract

The public header should remain a small declaration surface. Heavy algorithms and platform-specific implementation belong in source files. Public types should be stable, explicit, and independently includable.

The conceptual API is:

| Operation | Contract |
|---|---|
| construction | Bind to one non-owning `SubsystemRegistry`; document that the registry must outlive the orchestrator and every active operation. |
| `Initialize(platform, capabilities)` | Acquire the registry lifecycle lease, capture a stable registry revision, resolve and validate a plan, then initialize in dependency order. |
| `Start()` | Start only after successful initialization; use the accepted plan and dependency order. |
| `Stop()` | Stop running subsystems in reverse dependency order, attempting all eligible cleanup even after an individual failure. |
| `Shutdown()` | Release initialized subsystem resources in reverse dependency order and release the registry lease exactly once. |
| `Recover(id)` | Execute an explicit, policy-checked recovery transition for a failed/quarantined subsystem; do not merely rewrite its state. |
| `State(id)` | Return a synchronized state observation with a documented default/unknown-state distinction. |
| `Snapshot()` | Return a consistent value snapshot, not references into mutable internal storage. |
| `Diagnostics()` / `Metrics()` | Expose read-only, thread-safe snapshots or stable read interfaces; callers must not observe data races. |
| `Subscribe(callbacks)` | Return an RAII subscription token; destroying/resetting it prevents future callback selection according to a documented in-flight rule. |

The current source-level API may evolve, but compatibility changes must be deliberate. In particular, raw references to mutable diagnostics or metrics are not an acceptable long-term concurrency contract unless those objects independently guarantee safe concurrent reads and writes.

### 3.1 Return values

Every command that can fail must return a structured result. A failure should preserve:

- the operation and lifecycle phase;
- the affected `SubsystemId`;
- the original subsystem error code and message;
- the registry revision and plan/session identity;
- whether the operation had already changed state;
- whether rollback/cleanup was attempted;
- every rollback/cleanup failure, in deterministic order;
- whether the resulting state is safe, degraded, failed, or quarantined.

A cleanup failure must never overwrite the original startup or runtime failure. The primary error remains primary; secondary failures are attached as recovery/cleanup failures.

## 4. Lifecycle state model

The state machine is a contract, not a display label. Every state mutation must pass through one validated transition function. No caller or adapter may directly edit the orchestrator's state map.

| State | Meaning |
|---|---|
| `Registered` | Descriptor exists; no successful initialization is currently held by this orchestrator. |
| `Initialized` | Initialization completed and resources are held; subsystem is not running. |
| `Running` | Start completed successfully. |
| `Stopping` | Stop or shutdown cleanup is in progress. |
| `Stopped` | Shutdown/release completed; a new initialization cycle may be permitted by policy. |
| `Failed` | A lifecycle operation or required compensation failed; ordinary progression is prohibited. |
| `Quarantined` | Explicit isolation state requiring a recovery decision before reuse. |

Required invariants:

1. A subsystem cannot become `Running` before its initialization succeeds.
2. A dependent subsystem cannot initialize/start before every required dependency reaches the phase-specific ready state.
3. Shutdown/stop order is the reverse of the accepted dependency order.
4. A failed callback never produces a success state.
5. A failed cleanup leaves an explicit failed/degraded state and retains diagnostic evidence.
6. State changes are monotonic within one phase except for documented rollback/recovery transitions.
7. Unknown IDs are not silently conflated with a registered subsystem in `Registered` state.
8. The state map and plan refer to the same accepted registry revision.

The transition table in `LifecycleState.hpp` is the canonical transition vocabulary. Any change to it must be accompanied by transition tests and an update to this document.

## 5. Lifecycle phases and algorithms

### 5.1 Initialize

Initialization is a transaction over the registry snapshot:

1. Acquire the orchestrator command gate. Reject concurrent or reentrant lifecycle commands with a structured busy/invalid-state result.
2. Acquire a registry lifecycle lease so registration, removal, or clearing cannot invalidate the active plan.
3. Capture descriptors and registry revision atomically.
4. Resolve dependencies using platform and capability constraints; validate missing dependencies, incompatible versions, invalid constraints, and cycles.
5. Bind the resulting plan to the captured registry revision. If the registry revision cannot be held stable, abort and retry only under an explicit bounded retry policy.
6. Initialize each eligible subsystem in deterministic startup order.
7. Record a subsystem as initialized only after its callback succeeds.
8. On failure, compensate completed initialization in reverse completion order. Continue attempting all eligible rollback callbacks.
9. Preserve the primary error and append all rollback errors. Mark each affected subsystem according to the actual cleanup outcome.
10. Publish the final state snapshot and dispatch notifications after internal locks are released.

A missing descriptor after a supposedly frozen plan is an invariant violation, not a condition to silently skip. The operation must fail safely and report the inconsistency.

### 5.2 Start

- Require a valid initialized session and a plan bound to the current registry lease.
- Start in dependency order; a dependent cannot start if a prerequisite failed or is not initialized/running as required by the dependency contract.
- Record successful starts in a transaction journal.
- If a start fails, stop only the subsystems successfully started by this start attempt, in reverse completion order. Do not shut down their initialized resources unless the explicit rollback policy requires it.
- Keep the system in a restartable initialized state only when compensation actually succeeded. Otherwise mark the affected subsystem failed and report the cleanup failures.
- Repeated `Start()` while already running must return a stable, documented invalid-state/already-running result; it must not call callbacks again.

### 5.3 Stop

- Require a running session.
- Visit the accepted shutdown order, which must be the reverse of dependency order.
- Attempt stop for every subsystem that may be running, even if an earlier stop fails.
- Prefer result-bearing stop callbacks. Legacy void callbacks may be supported for compatibility, but cannot report internal cleanup failure and should be deprecated.
- After each callback, transition to `Initialized` only when stop succeeded; otherwise transition to `Failed`.
- Return the first failure as primary and preserve all subsequent failures.
- A failed stop must not prevent attempts to stop independent subsystems.

### 5.4 Shutdown

Shutdown releases subsystem resources and the registry lease. It must be safe to invoke during normal teardown and from a destructor fallback, but destructor cleanup is best-effort only and must never throw.

If the session is running, shutdown must perform stop semantics before resource shutdown. It must then invoke shutdown callbacks in reverse dependency order, including for subsystems whose stop failed when the descriptor's contract says shutdown remains safe. The policy for each state must be explicit; do not infer callback eligibility from a boolean global flag alone.

The registry lease must be released exactly once, including all error paths. Repeated shutdown after complete release should be harmless and deterministic. The destructor must not hide cleanup errors from explicit callers: applications should call `Shutdown()` and inspect its result before destruction.

### 5.5 Recover

Recovery is not equivalent to changing `Failed` to `Registered`. It must:

1. reject recovery while the subsystem or any affected dependent is running;
2. identify the failed subsystem and its dependency/dependent closure;
3. consult a defined recovery policy (retry initialization, rebuild/recreate, dependency restart, or quarantine);
4. ensure required resources from the previous attempt were released or explicitly retained;
5. execute recovery callbacks/steps with bounded retries and cancellation where supported;
6. update states only after each recovery step succeeds;
7. preserve the failure history and recovery attempt history;
8. require revalidation/replanning if registry revision or relevant descriptor configuration changed;
9. report partial recovery and quarantine unsafe subsystems rather than claiming success.

If the public API supports only a single-subsystem recovery request, it must still calculate and enforce dependent impact internally.

## 6. Dependency-plan invariants

The accepted `DependencyPlan` is immutable for the duration of a lifecycle session. It must include:

- startup order and reverse shutdown order;
- dependency stages for independent work;
- prerequisite/dependent relationships;
- ordering explanations suitable for diagnostics;
- registry revision and, preferably, a stable plan fingerprint;
- platform and capability inputs used during resolution.

The orchestrator must not independently reorder the plan. If parallel execution is introduced in the future, it may execute only members of the same validated stage whose callbacks are declared concurrency-safe. Parallelism must be opt-in and must preserve deterministic state publication and error aggregation. Serial execution is the safe default.

## 7. Callback contract and reentrancy

Subsystem lifecycle callbacks are external/user-supplied code from the orchestrator's perspective.

- Never invoke subsystem callbacks while holding the registry mutex, observer mutex, or a lock needed by `State`, `Snapshot`, subscription management, or diagnostics readers.
- Serialize lifecycle commands with a command/session gate, but do not hold a non-reentrant state mutex across callback execution.
- Capture the descriptor/callback value and operation context under lock, release locks, invoke callback, then reacquire the state lock to commit the result after verifying the session/operation token is still current.
- Catch both standard and non-standard exceptions at the callback boundary and translate them to structured callback failures.
- Define whether callbacks may call read-only orchestrator APIs. They should not synchronously invoke mutating lifecycle commands on the same orchestrator; detect and reject such reentrancy instead of deadlocking.
- Callback execution must have a documented cancellation and timeout policy. A timeout must not pretend that a callback was safely interrupted if it is still executing.
- Callback code must not retain references to temporary plan, descriptor, or snapshot storage.

Result-bearing `stop_result` and `shutdown_result` callbacks are the preferred cleanup interface. Legacy void callbacks should remain compatibility-only and must not mask the absence of error reporting.

## 8. Concurrency and registry lifetime

The registry is a non-owning dependency. It must outlive the orchestrator. The lifecycle lease prevents registry mutation while the accepted plan is active; the lease is not a substitute for safe object lifetime.

Required concurrency rules:

1. Only one mutating lifecycle command may execute per orchestrator at a time.
2. Concurrent calls must either wait under a documented policy or fail fast; the policy must be consistent.
3. Read-only state/snapshot/diagnostic access must be race-free while callbacks execute.
4. User callbacks and observers are never called while internal locks are held.
5. Lock ordering must be documented and tested; avoid nested registry/orchestrator/observer locks wherever possible.
6. Subscription reset must be safe concurrently with dispatch. Define whether a callback already copied for dispatch may still run after reset; the recommended contract is that reset prevents future selection but does not cancel an already in-flight invocation.
7. Destruction must not race with active public operations. Either enforce external lifetime synchronization or use a shared internal session state with explicit shutdown/join semantics.
8. Registry revision, plan, states, and operation token must be checked as one coherent session boundary.

Do not claim thread safety merely because individual members use mutexes. The full lock/callback/lifetime protocol is the thread-safety contract.

## 9. Observers and event delivery

Observers are for monitoring, not control flow. A state notification contains subsystem ID, previous state, next state, operation/session identity, and a monotonically increasing event sequence. Failure notifications contain the structured primary failure and relevant cleanup context.

- Copy eligible observer functions while holding only the observer-state mutex.
- Release that mutex before invoking callbacks.
- Dispatch after the lifecycle state commit and after internal locks are released.
- Catch observer exceptions individually; one observer must not prevent delivery to others.
- Record observer failures as diagnostics without recursively emitting an unbounded failure-notification loop.
- Preserve event ordering for one orchestrator session.
- Define subscription lifetime and in-flight reset semantics.
- Do not expose mutable observer containers publicly.

For stronger guarantees, dispatch should use a bounded notification queue with an explicit overflow policy. If notifications are synchronous, document that lifecycle calls may include observer execution time and guard against observer reentrancy. Observers must never be required for lifecycle correctness.

## 10. Diagnostics, metrics, and observability

Diagnostics must capture phase, subsystem, operation ID, plan/registry revision, error code, message, timestamp, and cleanup/recovery relationship. Avoid logging secrets or arbitrary callback payloads.

Metrics should distinguish at least:

- initialize, start, stop, shutdown, and recovery duration;
- success/failure counts per subsystem and phase;
- rollback and cleanup failures;
- callback exceptions;
- time spent waiting for lifecycle command ownership;
- observer dispatch failures and queue pressure, if queued;
- recovery attempts and outcomes.

Metrics updates must be thread-safe and must not make the lifecycle transition fail. Snapshot APIs should return immutable copies or synchronized views. Do not return an unsynchronized reference to mutable metrics/diagnostics state.

## 11. Failure handling and transactional guarantees

The orchestrator cannot make arbitrary external side effects truly atomic. Its guarantee is **ordered execution plus compensating actions**, not database-style rollback.

Every phase must identify:

- the set of callbacks attempted;
- the set completed successfully;
- the reverse-order compensation set;
- the callbacks that failed;
- the final state of every touched subsystem;
- the remaining resources/side effects that require operator or higher-level recovery.

Continue cleanup after individual failures when safe. Preserve all errors. Never silently discard a cleanup failure, skip an unexpected missing subsystem, or mark a subsystem stopped when its cleanup callback failed.

## 12. Cancellation, timeout, and process termination

A future cancellation API should distinguish cancellation requested from cancellation completed. Cancellation is cooperative unless the callback implementation provides a stronger guarantee. Timeouts must be measured with a monotonic clock. If a callback outlives its timeout, the orchestrator must retain an explicit in-progress/indeterminate outcome and must not run conflicting cleanup concurrently against the same subsystem.

Process termination cannot be recovered by an in-memory orchestrator. If restart recovery is required, a separate durable lifecycle journal must record session identity, plan fingerprint, phase progress, and compensation/recovery status. Such persistence must be an explicit component with versioning and crash-consistency tests; it must not be implied by the in-memory state map.

## 13. Security and trust boundaries

Treat descriptors, dependency declarations, and callbacks supplied by integrations as trusted executable configuration only after registration validation and policy checks. Validate IDs, duplicate registrations, dependency versions, platform constraints, and capability names. Bound diagnostic string sizes and observer queue growth. Do not expose sensitive configuration in snapshots or diagnostics. A failed or quarantined subsystem must not be restarted automatically unless an explicit policy permits it.

## 14. Integration contract

Adapters for Runtime, Player, Renderer, Scene, Cooker, MemoryResources, and Platform systems should translate domain lifecycle operations into the generic callback contract. The orchestrator must not include their headers or call their concrete APIs.

Each adapter is responsible for:

- constructing a valid descriptor and stable ID;
- declaring required dependencies and version constraints;
- mapping initialize/start/stop/shutdown to real subsystem operations;
- returning meaningful errors rather than unconditional success;
- implementing idempotent cleanup where feasible;
- documenting thread affinity and callback duration constraints;
- testing its own adapter contract and end-to-end orchestration behavior.

No adapter should register a dependency that is absent from the same registry snapshot unless the dependency is explicitly optional and the validator understands that policy.

## 15. Testing requirements

Tests must exercise behavior, not merely the presence of classes or files.

### Unit tests

- every legal and illegal state transition;
- unknown subsystem IDs and duplicate command behavior;
- deterministic ordering and plan revision binding;
- callback success, returned error, standard exception, and unknown exception;
- primary error preservation when rollback also fails;
- result-bearing and legacy cleanup callback precedence;
- observer subscription move/reset/destruction semantics;
- observer exceptions and notification ordering;
- immutable, race-free snapshots and metrics.

### Integration tests

- full initialize → start → stop → shutdown cycle;
- dependency chains, diamonds, independent stages, and optional dependencies;
- failure at every callback position with correct reverse compensation;
- missing descriptor or registry revision mismatch;
- adapter registration and actual subsystem callback execution;
- shutdown after partial initialization and after partial start;
- recovery of one subsystem with dependent-impact validation.

### Concurrency tests

- simultaneous Initialize/Start/Stop/Shutdown/Recover calls;
- concurrent State/Snapshot/Diagnostics/Metrics reads during slow callbacks;
- observer subscribe/reset during notification dispatch;
- attempted reentrant lifecycle calls from callbacks and observers;
- registry mutation while a lifecycle lease is held;
- destruction/lifetime contract under active operations (or explicit rejection).

### Failure-recovery tests

- initialize failure followed by successful rollback;
- rollback stop/shutdown failures;
- stop failure while independent subsystems still receive stop attempts;
- shutdown failure without losing subsequent cleanup attempts;
- failed recovery, partial recovery, quarantine, and retry limits;
- callback timeout/cancellation indeterminate outcomes if supported;
- process restart behavior if and only if a durable journal is implemented.

### Stress and performance tests

- large dependency graphs and long dependency chains;
- repeated lifecycle sessions without leaked leases or stale states;
- observer fan-out and bounded queue behavior;
- callback duration distribution and command contention;
- memory growth across repeated initialize/shutdown cycles.

### Security tests

- malformed/oversized IDs and descriptor metadata;
- duplicate or adversarial dependency declarations;
- diagnostic redaction and bounded messages;
- observer queue exhaustion and callback exception isolation;
- prevention of unauthorized automatic recovery from quarantine.

Tests must assert actual callback order, final states, exact failure aggregation, lease release, and absence of deadlocks/data races. A test file existing is not proof that the test is built or passing.

## 16. Build, packaging, and header hygiene

- The header must compile as a standalone public include.
- Public declarations must include the standard/library headers required by their own declarations rather than relying on transitive includes.
- Keep implementation-only dependencies out of the public header.
- Ensure the owning Subsystems target exports the include directory and installs the header and this documentation in the intended package layout.
- Verify downstream installed-package consumption, not only in-tree compilation.
- Keep source ownership and CMake target membership aligned with the Level 1 DependencyGraph module.
- Avoid duplicate public declarations or alternate implementations elsewhere in the repository.

## 17. Acceptance criteria

The orchestrator is ready for production integration only when all of the following are demonstrated:

- one registry lease and one immutable plan revision govern each lifecycle session;
- startup and shutdown order are dependency-correct and deterministic;
- every failure path preserves primary and secondary errors;
- compensation continues safely after an individual cleanup failure;
- state transitions reflect actual callback outcomes;
- user code is never invoked under internal locks;
- concurrent reads and command contention have defined, tested behavior;
- observer delivery is isolated, ordered, and lifecycle-independent;
- recovery performs real policy-controlled work rather than changing a state enum;
- diagnostics and metrics are race-free and useful for post-failure analysis;
- unit, integration, concurrency, stress, failure-recovery, security, and installed-consumer tests are wired into the appropriate test targets and their results are reported honestly.

## 18. Current implementation review boundary

The current public declaration exposes `Initialize`, `Start`, `Stop`, `Shutdown`, `Recover`, state/snapshot access, diagnostics/metrics access, and observer subscription. The implementation contains useful foundations such as dependency-plan resolution, a registry lifecycle lease, callback exception translation, reverse-order cleanup, and observer dispatch after releasing the main lifecycle mutex.

Those foundations do not by themselves prove every target-state guarantee above. In particular, implementation review must explicitly verify callback execution/lock boundaries, reentrancy, state/plan consistency, recovery semantics, thread-safe diagnostics/metrics reads, destructor/lifetime behavior, and all cleanup-failure combinations. This document intentionally specifies the required behavior rather than treating current gaps as desired behavior.

## 19. Change control

Changes to lifecycle states, callback semantics, dependency ordering, registry lease behavior, error aggregation, observer delivery, or recovery policy are architectural changes. Update this document, the relevant public-header documentation, and the corresponding tests in the same change. Do not silently weaken an invariant to accommodate an adapter that does not implement its lifecycle contract.
