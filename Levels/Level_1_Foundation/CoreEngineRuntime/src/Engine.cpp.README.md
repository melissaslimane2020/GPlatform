# Engine.cpp — Runtime Lifecycle Implementation Contract

> **Owner:** GPlatform / Level 1 — Foundation / CoreEngineRuntime  
> **Implementation:** `src/Engine.cpp`  
> **Public contract:** `include/GPlatform/CoreEngineRuntime/Engine.hpp`  
> **Namespace:** `GPlatform::CoreEngineRuntime`  
> **Language baseline:** C++20  
> **Document class:** Normative target specification for the implementation  
> **Status:** Defines the behavior this translation unit is required to provide. It is not a claim that every requirement below is already implemented or verified.

---

## 1. Mission and architectural boundary

`Engine.cpp` is the implementation of the Level 1 application/platform lifecycle host. It must coordinate the lifetime of Foundation services through the existing `FoundationComposition` boundary, publish a truthful runtime state, and expose runtime-level health, snapshots, diagnostics, and metrics.

It is deliberately **not** the game engine, game loop, frame scheduler, simulation host, world/scene manager, renderer, audio engine, editor host, or product composition root.

The implementation must preserve these ownership rules:

- **CoreEngineRuntime owns:** the application/platform lifecycle state machine; admission of service registrations; serialization of lifecycle commands; delegation to FoundationComposition; runtime-level snapshot assembly; and the runtime lifecycle health probe.
- **FoundationComposition owns:** service registration, service-instance retention, dependency planning, service lifecycle callback adaptation, orchestration, rollback, reverse-order cleanup, service snapshots, observer integration, and composition diagnostics/metrics.
- **FoundationHealth owns:** health-check registration/evaluation, timeouts, cancellation, per-check reports, and aggregate health policy.
- **Subsystems/Foundation contracts own:** service identifiers, descriptors, dependency declarations, result/error types, and service-level lifecycle semantics.
- **Level 6 owns:** game/simulation execution, frame scheduling, worlds, rendering, gameplay, and play-session behavior.
- **Higher levels consume the Level 1 boundary.** They must not cause this translation unit to acquire higher-level dependencies.

There must be one authoritative implementation of each responsibility. Engine must not create a second service registry, dependency resolver, service orchestrator, health engine, or scheduler.

## 2. Required externally observable behavior

A consumer must be able to rely on the following outcomes:

1. A newly constructed Engine is in `Created`.
2. Service registration is accepted only while the Engine is still accepting configuration.
3. The first initialization attempt closes registration permanently, whether it succeeds or fails.
4. Initialization resolves the declared service dependency graph and initializes services through FoundationComposition.
5. Start is legal only after successful initialization or after a successful pause.
6. Stop pauses a running runtime; it is not terminal shutdown.
7. Shutdown is terminal, safely repeatable after successful completion, and delegates actual service cleanup to FoundationComposition.
8. Every lifecycle failure is observable through the returned `Result`, the Engine state, and health evaluation.
9. The destructor performs best-effort cleanup and never propagates an exception.
10. Snapshots, health, diagnostics, and metrics reflect the delegated subsystem state; Engine must not fabricate success or silently replace missing information with success-shaped defaults.

The implementation should remain small: validate the host-level transition, coordinate the operation, delegate the service work, and publish the result. Domain policy belongs to the owning subsystem.

## 3. Runtime state machine

The public states are:

| State | Meaning | Permitted next operation |
|---|---|---|
| `Created` | Constructed; services may be registered | Register, Initialize, Shutdown |
| `Initializing` | Dependency resolution and service initialization are in progress | No competing lifecycle command |
| `Initialized` | All required initialization work completed | Start, Shutdown |
| `Running` | Registered services have been started | Stop, Shutdown |
| `Paused` | Running services have been stopped for a resumable pause | Start, Shutdown |
| `ShuttingDown` | Terminal cleanup is in progress | No competing lifecycle command |
| `Stopped` | Terminal cleanup completed successfully | Repeated Shutdown only |
| `Failed` | A lifecycle operation failed; normal operation is prohibited | Shutdown/recovery cleanup only |

Canonical successful flow:

```text
Created -> Initializing -> Initialized -> Running <-> Paused
                                      \                 /
                                       -> ShuttingDown -> Stopped
```

Any failed initialization, start, stop, or shutdown operation must publish `Failed`. A failed Engine must not be silently reset to `Created`, `Initialized`, or `Running`. A new Engine instance is required for a new application lifetime unless a separately designed and tested recovery contract is introduced.

### 3.1 Transition invariants

- State changes must be explicit and centralized; no method may bypass transition validation.
- `Initializing` and `ShuttingDown` must be visible while the corresponding operation is in progress.
- A state transition must be published with the memory ordering required by the public atomic `State()` accessor.
- A method must not return success unless the delegated operation completed successfully.
- A failed operation must preserve its original structured error, including error code, message, and context.
- Invalid calls must return `InvalidState` without invoking service callbacks or changing the lifecycle state.
- The state published after an operation must agree with the operation result and the actual delegated composition outcome.
- State must not claim that all services are running if only a partial start occurred; the orchestrator's rollback/failure contract must determine the final host state.

### 3.2 Registration closure

Both `Register` and the public templated `RegisterService` must enforce the same admission rule. Registration is allowed only before initialization has been attempted.

The implementation must prevent a race in which a registration slips through while initialization begins. The admission check and the transition that closes registration must be coordinated as one atomic lifecycle decision. A check performed outside the relevant synchronization boundary is insufficient.

Registration failure must preserve the descriptor/service ID context and must not mutate the accepted service set.

## 4. Operation contracts

### 4.1 Construction

Construction must establish a valid, empty lifecycle host:

- Initialize the state to `Created`.
- Construct the single owned FoundationComposition and FoundationHealth registry.
- Register exactly one stable, critical runtime lifecycle probe with ID `foundation.runtime.lifecycle` and component name `FoundationRuntime`.
- The probe must read the current Engine state safely and must not capture references whose lifetime ends before the Engine.
- Duplicate probe registration or another registration failure must be handled deliberately. The implementation must not silently assume registration succeeded if the health contract requires the probe to exist.
- Construction must not start threads, initialize platform services, access devices, or perform product-specific work.

### 4.2 Register

`Register(SubsystemDescriptor)` must:

1. Acquire the lifecycle admission/synchronization mechanism.
2. Reject calls unless the state is `Created` and initialization has not been attempted.
3. Delegate the descriptor exactly once to FoundationComposition.
4. Return the delegate's result unchanged, including structured failure details.
5. Never invoke initialization/start/stop/shutdown callbacks.

The templated `RegisterService<T>` entry point in the public header must have identical admission and concurrency semantics. It must not be possible for the two registration APIs to disagree about whether registration is still open.

### 4.3 Initialize

`Initialize(platform, capabilities)` is a one-shot operation:

1. Validate that the current state is `Created`.
2. Atomically close registration and publish `Initializing`.
3. Delegate dependency resolution and initialization to FoundationComposition exactly once.
4. Return the dependency plan on success and publish `Initialized`.
5. On failure, preserve the complete error and publish `Failed`.
6. Do not attempt an undocumented second initialization or locally re-run service callbacks.

The dependency plan must be the plan produced by the owning composition/orchestration implementation. Engine must not sort, rewrite, or independently infer dependency order.

Platform and capability inputs must be passed through without lossy normalization. Their interpretation belongs to the subsystem dependency planner.

### 4.4 Start

`Start()` is valid only from `Initialized` or `Paused`.

- Delegate startup to FoundationComposition.
- Preserve its dependency-aware startup ordering.
- Publish `Running` only after successful completion.
- Publish `Failed` on failure and preserve the returned error.
- Reject calls from `Created`, `Initializing`, `Running`, `ShuttingDown`, `Stopped`, or `Failed` without invoking service callbacks.

The Engine must not implement its own service start loop.

### 4.5 Stop (pause)

`Stop()` means **pause**, not destroy:

- It is valid only from `Running`.
- Delegate to FoundationComposition, which owns reverse dependency order and service stop semantics.
- Publish `Paused` only after successful completion.
- Publish `Failed` if any delegated stop operation fails.
- Do not release service instances or erase the dependency plan.
- A successfully paused Engine may be started again.

Engine must not claim that pause is successful if the orchestrator reports a partial failure.

### 4.6 Shutdown

`Shutdown()` is terminal cleanup:

- A successfully `Stopped` Engine returns success on repeated calls without invoking cleanup again.
- Otherwise, validate and coordinate the transition to `ShuttingDown`.
- Delegate cleanup exactly once to FoundationComposition.
- FoundationComposition/orchestration owns reverse-order shutdown, partial-initialization cleanup, error aggregation, and service-instance release.
- Publish `Stopped` only if delegated cleanup succeeds; otherwise publish `Failed`.
- Preserve cleanup errors. Do not convert them into success or discard them.
- Define and test behavior when shutdown is requested from every reachable state, including `Created`, `Initialized`, `Running`, `Paused`, and `Failed`.
- Concurrent shutdown callers must not cause duplicate service shutdown callbacks. They must observe a well-defined in-progress/completed result or a structured invalid-state result.

The Engine layer must not attempt to compensate for a missing orchestrator cleanup guarantee by calling service callbacks itself. Fix that behavior in the owning composition/orchestration layer.

### 4.7 Destructor

The destructor is a final safety net, not the primary cleanup API.

- It must be `noexcept` in behavior as well as declaration.
- It should invoke the terminal cleanup path only when needed.
- It must catch all exceptions at the destructor boundary.
- It must not log secrets or expose sensitive service data.
- It cannot report cleanup failure to the caller; therefore applications that need cleanup diagnostics must call `Shutdown()` explicitly and inspect the result.
- It must not race with an operation using an already-destroyed Engine object. Object lifetime synchronization remains the caller's responsibility.

## 5. Concurrency and reentrancy contract

The public Engine API must define thread-safety, not merely use a mutex.

Required guarantees:

- Lifecycle operations are serialized; two lifecycle transitions cannot execute concurrently against the same composition.
- Registration and initialization admission are race-free.
- `State()` remains a non-blocking atomic observation.
- Read-only snapshot/health/diagnostics operations have documented consistency and lifetime rules.
- No internal lock is held while arbitrary service callbacks, observer callbacks, or user-supplied code execute unless the callback contract explicitly guarantees safe non-reentrancy and the deadlock consequences are documented.
- If lifecycle serialization requires reserving an operation, use an explicit in-progress state/operation gate so callback execution does not require holding a mutex that a reentrant call must reacquire.
- Synchronous reentrant lifecycle calls from a service callback must fail deterministically or be explicitly prohibited with a detectable diagnostic; they must never deadlock silently.
- Lock ordering between Engine, FoundationComposition, Subsystems, and FoundationHealth must be documented and acyclic.
- Shutdown must not destroy service state while a permitted snapshot or callback still uses it.

The implementation must not rely on timing sleeps to establish correctness. Synchronization must use mutexes, condition variables, atomics, or other explicit primitives.

## 6. Snapshot, health, diagnostics, and metrics

### 6.1 CaptureSnapshot

`CaptureSnapshot()` must return a value snapshot containing:

- the runtime state observed for that capture;
- the service snapshots supplied by FoundationComposition;
- the health report supplied by FoundationHealth.

The function must not mutate lifecycle state or invoke lifecycle callbacks. It must document whether the combined snapshot is point-in-time consistent or a best-effort composition of individually consistent observations. If callers require a coherent cross-component instant, introduce an explicit revision/coordination contract rather than implying atomicity that does not exist.

Snapshot collection must be safe while lifecycle operations are active. It must not expose dangling references to mutable internal containers.

### 6.2 EvaluateHealth and lifecycle probe

The runtime lifecycle probe must be a real probe of the Engine's lifecycle state, not a proxy for the health of every platform or subsystem.

Expected mapping:

| Runtime state | Lifecycle probe |
|---|---|
| `Initialized`, `Running` | `Healthy` |
| `Paused`, `ShuttingDown` | `Degraded` |
| `Created`, `Initializing`, `Stopped` | `Unknown` |
| `Failed` or invalid enum value | `Unhealthy` |

The aggregate report must be produced by FoundationHealth's policy. In particular, a critical Unknown probe may make the aggregate report Unhealthy under the registry's aggregation rules. Engine must not rewrite the aggregate result.

`EvaluateHealth()` must not hold lifecycle synchronization while executing health callbacks. Probe timeouts and cancellation are FoundationHealth responsibilities.

### 6.3 Diagnostics and metrics

`Diagnostics()` and `Metrics()` must expose the authoritative FoundationComposition diagnostics and metrics. They must not maintain duplicate counters or return locally fabricated empty objects.

The API's reference lifetime must be explicit. If the delegated objects can be mutated concurrently, the owning subsystem must provide a safe snapshot or synchronization contract; returning a reference does not itself make concurrent reads safe.

## 7. Error and exception policy

- Expected operational failures use `Subsystems::Result` and structured `Subsystems::Error`.
- Engine preserves the original error code, message, and context returned by FoundationComposition.
- Invalid transitions return a stable `InvalidState` error with useful operation/host context.
- Unexpected exceptions from delegated code must not escape destructor paths.
- For ordinary lifecycle methods, exception behavior must match the repository-wide Result/exception policy. If exceptions are translated, translation must preserve actionable diagnostic context and must not hide programming errors as routine service failures.
- No catch-all may turn an unsuccessful operation into a successful result.
- Error messages must not contain credentials, secret values, or sensitive configuration payloads.

## 8. Dependency and layering requirements

The implementation may include only the public contracts it needs. It must:

- depend on FoundationComposition and FoundationHealth through their owning targets;
- use Subsystems result/state contracts without duplicating them;
- avoid direct dependencies on Level 2–11 implementations;
- avoid including Level 6 EngineRuntime headers or linking Level 6 targets;
- avoid platform-specific APIs in this portable lifecycle coordinator unless a separately reviewed platform contract requires them;
- keep all public declarations in `Engine.hpp` and implementation details in the owning module;
- avoid static/global registries and hidden singleton state.

A dependency cycle from FoundationComposition or FoundationHealth back to CoreEngineRuntime is prohibited.

## 9. Required test and verification coverage

Tests must exercise the production target and observe externally visible behavior. A test file's existence or CTest registration is not proof that the test was built or executed.

### 9.1 Unit/contract tests

- initial state and lifecycle health mapping for every enum value;
- valid and invalid transitions for every public lifecycle operation;
- one-shot initialization on both success and failure;
- registration closure after initialization begins;
- both descriptor and typed-service registration paths;
- exact propagation of dependency-plan and structured error results;
- repeated successful shutdown;
- destructor best-effort behavior under cleanup failure;
- snapshot contents and documented consistency;
- diagnostics/metrics delegation.

### 9.2 Integration tests

- dependency graph initialization through FoundationComposition;
- startup in dependency order and pause/shutdown in reverse order, as guaranteed by the orchestrator;
- partial initialization rollback;
- start, stop, and shutdown callback failures;
- cleanup error aggregation and service lifetime release;
- health registry aggregation with the Engine lifecycle probe;
- platform/capability filtering and missing required dependency behavior.

### 9.3 Concurrency and reentrancy tests

- concurrent registration racing with Initialize: exactly one legal outcome, with no lost or late registration;
- concurrent Start/Stop/Shutdown calls: no duplicate callback execution and no invalid state publication;
- concurrent snapshot and health reads during lifecycle transitions;
- callback attempting a reentrant lifecycle call: deterministic rejection/no deadlock;
- construction/destruction loops and repeated failure cleanup;
- stress under contention with bounded completion time.

Use barriers/latches and explicit timeouts. Do not use arbitrary sleeps as synchronization.

### 9.4 Failure-recovery and security tests

- injected failure at each lifecycle boundary;
- exceptions from callbacks according to the documented exception policy;
- cleanup failure after partial initialization;
- invalid state and malformed service descriptor rejection;
- no secret material in errors, diagnostics, or health messages;
- no use-after-free when service ownership is released;
- sanitizer/race-detector runs where the supported toolchain permits them.

### 9.5 Evidence reporting

Report each category independently:

| Evidence category | What it proves |
|---|---|
| Source inspection | What the reviewed source expresses |
| CMake configure | The selected build graph configures |
| Compilation/link | The selected targets compile and link |
| CTest discovery | Tests are registered and discoverable |
| CTest execution | The named tests ran and their reported outcomes |
| Concurrency/sanitizer run | Only the specific instrumented scenarios exercised |
| Install/package consumer | The installed public target is consumable |
| Platform/device validation | Only the actual platform/device path exercised |

Do not infer a passing runtime test from a successful compile, or infer package correctness from an in-tree build.

## 10. Build and packaging contract

The owning CMake target must compile `src/Engine.cpp` exactly once as part of the CoreEngineRuntime library. It must link the owning FoundationComposition and FoundationHealth targets and export the public header through the canonical include interface.

The implementation must remain compatible with the repository's C++20, compiler-warning, test-gating, installation, and export policies. Tests must link the production target rather than compile a private copy of this translation unit.

Any new source, helper, or test introduced for this implementation must be added to the correct owner target and package/test rules in the same change. No source globbing, duplicate library, fake target, or unowned implementation is acceptable.

## 11. Operational and performance expectations

- Lifecycle operations are infrequent control-plane operations; correctness and deterministic cleanup take precedence over micro-optimization.
- State reads should remain cheap and non-blocking.
- Engine must not create worker threads or perform expensive polling.
- Health evaluation may be bounded by FoundationHealth's probe deadlines and concurrency policy.
- Avoid repeated dependency-graph work in Engine; the composition owner supplies the plan.
- Avoid unnecessary allocations in simple state checks and error paths, while retaining useful diagnostics.
- No unbounded retry, wait, or callback loop is permitted in this translation unit.

## 12. Change-control checklist

Any modification to `Engine.cpp` must be reviewed against:

- [ ] lifecycle state transition table and one-shot initialization;
- [ ] atomic registration closure and both registration entry points;
- [ ] serialization, lock ordering, callback reentrancy, and shutdown races;
- [ ] exact Result/error propagation;
- [ ] delegation to FoundationComposition without duplicated orchestration;
- [ ] lifecycle probe registration and health aggregation;
- [ ] snapshot consistency and delegated diagnostics/metrics lifetime;
- [ ] destructor noexcept behavior and explicit-shutdown diagnostics;
- [ ] Level 1 ownership and acyclic dependency direction;
- [ ] production-target compilation and public package compatibility;
- [ ] meaningful unit, integration, concurrency, and failure tests;
- [ ] evidence statements limited to checks actually performed.

## 13. Definition of done

This implementation contract is satisfied only when:

1. Every public operation follows the specified state and admission rules.
2. The Engine state cannot diverge from the delegated composition outcome.
3. Registration and initialization cannot race into an inconsistent service set.
4. Lifecycle callbacks cannot deadlock the Engine through undocumented lock retention.
5. Shutdown is terminal, single-execution, and reports cleanup failure.
6. Health and snapshots are truthful and have explicit consistency semantics.
7. The owning composition and health systems remain the sole owners of their respective behavior.
8. Tests prove success, failure, concurrency, reentrancy, and teardown behavior.
9. Build/install/package checks pass in each claimed configuration.
10. The implementation report distinguishes inspected, compiled, executed, and platform-validated behavior.

---

## 14. Current evidence boundary (not normative behavior)

The current source files inspected for this specification show an Engine implementation that delegates lifecycle work to FoundationComposition, stores a runtime state atomically, serializes lifecycle methods with a mutex, and registers a critical lifecycle health probe. The current focused test target covers a normal lifecycle, health integration, initialization failure, and a missing required dependency.

That limited inspection does **not** establish that every requirement in this specification is implemented. In particular, the existing lifecycle test source does not itself prove concurrent registration races, concurrent shutdown behavior, callback reentrancy safety, start/stop/shutdown failure injection, package-consumer success, or runtime execution. The current implementation holds its operation mutex while delegating lifecycle calls; the interaction between that lock and arbitrary service callbacks must be addressed and tested rather than assumed safe.

The repository-wide tree was inspected to identify the current module layout, and the directly relevant CoreEngineRuntime, FoundationComposition, FoundationHealth, and architecture-contract files were sampled/read for this specification. **This task did not complete a fresh content-level reread of every file in the entire repository.** No repository-wide exhaustive audit, local Windows/MSVC build, CMake configure, CTest execution, sanitizer run, or package-consumer test is claimed here.
