# Engine.hpp — Public Contract and Engineering Specification

> **Component:** GPlatform / Level 1 Foundation / CoreEngineRuntime  
> **Header:** `include/GPlatform/CoreEngineRuntime/Engine.hpp`  
> **Namespace:** `GPlatform::CoreEngineRuntime`  
> **Language baseline:** C++20  
> **Status of this document:** Normative target specification, with an explicit description of the currently observed implementation. This document describes what the public contract must guarantee; it does not certify unimplemented behavior.

## 1. Purpose and architectural ownership

`Engine.hpp` is the public application/platform lifecycle boundary for GPlatform's Level 1 Foundation runtime. It composes and governs the lifetime of registered Foundation services. It is not the game loop, simulation engine, world manager, renderer, editor host, or frame scheduler.

The boundary must remain narrow:

- **Level 1 owns:** application-level service registration, dependency-aware composition, lifecycle coordination, runtime state, orderly teardown, lifecycle snapshots, health integration, and lifecycle diagnostics.
- **Higher levels own:** domain behavior such as project/asset processing, ECS/world simulation, scene transitions, rendering, audio/video pipelines, editor UI, and automation.
- **Integration rule:** higher-level systems may consume the Foundation runtime and register their services through stable contracts. They must not cause Level 1 to absorb their domain-specific implementation or introduce a second competing lifecycle/dependency engine.

The runtime must delegate dependency planning and service lifecycle execution to the established Foundation composition/orchestration layer. It must not duplicate dependency graph algorithms, service registries, or per-service state machines.

## 2. Public-header responsibilities

The header is a stable, self-contained public contract. It should expose only the types and operations consumers need to own an application runtime:

1. Runtime state and immutable snapshot value types.
2. A non-copyable, non-movable `Engine` owner with deterministic lifetime semantics.
3. Descriptor-based and typed service registration.
4. Explicit initialization, start, pause/stop, and terminal shutdown operations.
5. Read-only state, snapshot, health, diagnostics, and metrics access.
6. Clear result/error contracts inherited from Foundation contracts.

Implementation details, synchronization primitives, service storage, callbacks, orchestration objects, and health-registry internals belong in private members or implementation files. Avoid exposing implementation headers solely to make internal details convenient.

The public header must compile as a standalone include under the supported C++20 toolchains. It must not rely on accidental transitive includes. Every standard-library type used in declarations or inline templates must have its defining standard header included directly.

## 3. Runtime state model

The public state model must represent lifecycle phases precisely and make invalid operations observable.

| State | Meaning | Permitted next operations |
|---|---|---|
| `Created` | Constructed; services may be registered | Register, Initialize, Shutdown |
| `Initializing` | Dependency plan and service initialization are in progress | Read state/snapshot; lifecycle mutation is serialized |
| `Initialized` | Required services initialized; not yet running | Start, Shutdown |
| `Running` | Runtime services are started | Stop/pause, Shutdown |
| `Paused` | Runtime services have completed a pause/stop transition | Start/resume, Shutdown |
| `ShuttingDown` | Terminal teardown is in progress | Read-only observation |
| `Stopped` | Terminal shutdown completed | Read-only observation; repeated Shutdown is idempotent |
| `Failed` | A lifecycle operation failed and runtime cannot be treated as operational | Read-only observation and best-effort Shutdown |

The legal normal path is:

```text
Created -> Initializing -> Initialized -> Running <-> Paused
                                      \                 /
                                       -> ShuttingDown -> Stopped
```

Any failed transition must enter or preserve `Failed`, with the original operation error and all cleanup errors retained in diagnostics. A failed runtime must never silently report itself as running or healthy.

### 3.1 One-shot initialization

Initialization is a one-shot operation for an Engine instance. Registration closes atomically when initialization begins. A second initialization attempt must return a typed invalid-state error and must not invoke service callbacks again.

If a new independent application lifetime is required, construct a new Engine instance. Do not quietly reset a failed or stopped instance into a partially initialized state.

### 3.2 Pause versus shutdown

`Stop()` is a reversible operational pause only if every required service has completed its stop/pause callback successfully. A successful pause preserves service ownership and enough state for a subsequent `Start()`.

`Shutdown()` is terminal. It must release owned service instances after orderly reverse-dependency teardown. It is not an alias for pause and must not be used as a temporary suspension mechanism.

The API documentation and implementation must use the same vocabulary. If the operation is intended to be a pause, the name and contract must say so; if it is a terminal stop, it must not promise resume.

## 4. Service registration contract

The runtime must support both descriptor-based registration and typed service registration where the underlying composition layer supports it.

Registration must validate, before mutating the registry:

- A non-empty, canonical, unique service identifier.
- A valid service descriptor and version.
- Dependency identifiers, dependency kinds, and version constraints.
- Platform and capability constraints.
- Required lifecycle callbacks and ownership/lifetime requirements.
- Any declared service metadata needed for diagnostics.

A registration failure must leave the registry unchanged. Duplicate identifiers, malformed descriptors, missing required callbacks, and invalid dependency declarations must produce actionable typed errors rather than exceptions or silent replacement.

Typed registration must make ownership explicit. A shared service handle must remain valid for every lifecycle callback and until teardown has completed. The Engine must not retain raw pointers to caller-owned objects without an explicit lifetime guarantee.

Registration is accepted only before initialization starts. Concurrent registration racing with initialization must have a deterministic outcome: either registration completes before the transition and is included in the plan, or it is rejected. It must never be partially included.

## 5. Dependency planning and service ordering

Dependency resolution belongs to FoundationComposition / the designated dependency graph implementation. Engine must request and expose the resulting plan rather than calculate a second plan.

The plan must be deterministic for the same registry, platform, capability set, and policy. It must detect and report:

- Missing required dependencies.
- Dependency cycles.
- Incompatible versions.
- Unsupported platform/capability requirements.
- Invalid or ambiguous service identifiers.
- Optional dependency absence according to documented policy.

Initialization and start must follow dependency order. Pause/stop and shutdown must use reverse dependency order so dependents are quiesced before their providers are torn down.

The plan should be inspectable before or as part of initialization where the composition contract allows it. Diagnostics must preserve the failing service, dependency edge, and reason. A plan must not claim success if any required dependency is unresolved.

## 6. Lifecycle operation semantics

### 6.1 Initialize

Initialization must:

1. Atomically close registration and enter `Initializing`.
2. Resolve and validate the complete dependency plan before invoking callbacks.
3. Initialize services in dependency order.
4. Record every successful and failed callback with service identity and timing.
5. On failure, roll back already initialized services in reverse order.
6. Preserve the primary failure and all rollback failures.
7. Publish `Initialized` only after the entire required initialization transaction succeeds.

The operation must not return a successful plan while a required service remains uninitialized. Rollback must be best-effort and must continue after an individual cleanup callback fails.

### 6.2 Start

Start is legal only from `Initialized` or `Paused`. It starts services in dependency order. A failure must be surfaced and must trigger the documented compensation policy for services already started in this attempt. The runtime must not report `Running` unless the complete required start transition succeeds.

Resume after pause must be tested separately from first start. Services that distinguish cold start from resume must receive an explicit lifecycle context in the underlying service contract rather than infer it from undocumented global state.

### 6.3 Stop / pause

Pause is legal only from `Running`. It quiesces services in reverse dependency order. A partial pause failure must not be reported as a clean `Paused` state. The implementation must define whether it attempts to restore already paused services or marks the runtime failed; the chosen policy must be consistent, observable, and tested.

The operation must not destroy service instances or erase the dependency plan.

### 6.4 Shutdown

Shutdown must be safe to request from every constructed lifecycle state, including partially initialized and failed states. It must be idempotent after successful completion.

It must:
- Enter `ShuttingDown` before teardown begins.
- Invoke only callbacks appropriate to each service's achieved lifecycle state.
- Tear down dependents before providers.
- Continue cleanup after individual callback failures.
- Release owned service instances only after their callbacks and dependent cleanup are complete.
- Preserve cleanup errors without hiding the original failure.
- End in `Stopped` only when the documented terminal cleanup contract has completed; otherwise end in `Failed` with diagnostics.

A destructor may perform best-effort, non-throwing cleanup, but it cannot replace explicit Shutdown when the caller needs to inspect errors. Destruction must never throw. The documented policy for destruction while another thread is executing a lifecycle operation must be explicit; callers must not destroy an Engine concurrently with active calls on that object.

## 7. Thread safety, serialization, and callback rules

The public contract must distinguish thread-safe observation from serialized mutation.

- Lifecycle mutations must be serialized per Engine instance.
- Registration and initialization must have a well-defined race boundary.
- State observation must be data-race-free.
- Snapshot capture must return an internally coherent view or explicitly identify the consistency level it guarantees.
- Diagnostics and metrics references must not outlive the Engine and must not be read concurrently with mutation unless the underlying type guarantees safe access.
- No callback may be invoked while holding a lock that can deadlock when the callback performs permitted read-only operations.
- Callback re-entry into mutating lifecycle operations on the same Engine must be explicitly rejected or safely coordinated; it must never deadlock silently.
- Lock ordering across Engine, composition, health, diagnostics, and service-owned locks must be documented and tested.
- No user callback may execute under a global registry lock if it can block, call external code, or acquire unrelated locks.

A mutex around the public methods alone is not sufficient proof of thread safety. The implementation must be reviewed for callback re-entry, lock inversion, destructor races, concurrent snapshots, and lifetime races. If synchronous re-entry is forbidden, return a typed `ReentrantOperation`/invalid-state result where possible and document the restriction at the call site.

## 8. Snapshot contract

`RuntimeSnapshot` is an observation value, not a second owner of services. It must contain:

- The runtime lifecycle state.
- A value snapshot of every registered service's identity, version, lifecycle state, and relevant dependency/health summary.
- A health report captured under a documented consistency model.
- A monotonically increasing snapshot or runtime revision where consumers need to detect stale observations.
- Capture timestamp/monotonic time when the diagnostics contract supports it.
- Explicit completeness or partial-capture information if a component cannot be sampled.

Snapshots must not expose mutable internal references, service pointers, locks, or registry containers. Consumers must be able to retain a snapshot after the Engine changes or is destroyed.

If service state and health are collected from separate registries, the API must not imply atomic consistency unless a coordinated snapshot boundary exists. A best-effort snapshot must say so.

## 9. Health integration

The runtime should register one stable, uniquely identified lifecycle health check with FoundationHealth. The check reports the Engine's lifecycle condition; it is not a substitute for service-specific health checks.

The mapping must be explicit and stable:
- Healthy: initialized and running, with no lifecycle failure.
- Degraded: paused or in a documented transitional condition.
- Unknown: not yet initialized or already stopped, subject to the aggregator's critical-check policy.
- Unhealthy: lifecycle failure or invalid internal state.

Health evaluation must not mutate lifecycle state, call arbitrary service callbacks, or block indefinitely. The health registry's aggregation semantics, including how critical Unknown results affect the aggregate, must be documented and tested.

The runtime lifecycle probe must not claim that storage, networking, GPU, audio, rendering, or every registered subsystem is healthy. Each service owns and registers its own domain-specific health checks. Duplicate probe registration and failed registration must be visible rather than silently ignored.

## 10. Diagnostics, metrics, and observability

The Engine must expose read-only access to delegated diagnostics and metrics without creating a parallel telemetry system.

At minimum, diagnostics should make it possible to determine:
- Which lifecycle operation was attempted and when.
- Previous and resulting runtime states.
- Which service callback ran, its duration, and its result.
- Dependency-plan failures and the relevant dependency edge.
- Rollback and shutdown cleanup failures.
- Whether a failure was primary or secondary.
- Whether a runtime is partially initialized, partially started, paused, or partially torn down.

Metrics should distinguish operation counts, success/failure counts, callback durations, startup/shutdown duration, and rollback/cleanup failures. Metrics must use bounded labels; service IDs or arbitrary error text must not create unbounded cardinality.

Logging and tracing integration must use the Level 1 logging/tracing contracts where available. Engine must not write secrets or sensitive service configuration into diagnostic messages. Observability failures must not corrupt the runtime lifecycle.

## 11. Error model and exception safety

All expected operational failures must use the repository's typed `Subsystems::Result` / error contract. Errors must include a stable error code, concise explanation, and relevant service or operation context.

The contract must distinguish invalid state, duplicate registration, invalid descriptor, missing dependency, dependency cycle, version mismatch, unsupported platform, callback failure, timeout/cancellation (if supported), re-entrant operation, and cleanup failure.

The public API should not leak exceptions as its normal error channel. Allocation failures and unexpected exceptions must follow a documented exception-safety boundary. No exception may escape a `noexcept` destructor. Error reporting must preserve both the original failure and subsequent rollback/shutdown failures.

## 12. Cancellation, deadlines, and blocking callbacks

For production-grade use, lifecycle operations that can wait on external or long-running services should eventually support an explicit operation context containing a cancellation token and deadline. This must be introduced only when the underlying service lifecycle contract can honor it; adding a token to Engine while services ignore it is not meaningful cancellation.

The API must define:
- Whether callbacks are synchronous.
- Whether operations can block indefinitely.
- How timeout is represented.
- Whether cancellation triggers rollback.
- What happens when a callback cannot be interrupted.
- Whether shutdown waits for in-flight service work to quiesce.

Until these guarantees exist in the implementation, documentation must not claim bounded shutdown, cancellation safety, or timeout enforcement.

## 13. Ownership and lifetime guarantees

Engine owns the composition lifecycle and the registered service handles according to the registration contract. It must not outlive resources required by its callbacks, and callbacks must not retain references to Engine internals beyond their valid invocation.

The contract must define what happens to service handles after failed initialization, failed start, partial shutdown, and successful shutdown. Shared ownership must not conceal cycles between Engine, services, and callbacks. Weak references or explicit host interfaces should be used where a service needs to call back into the runtime.

The Engine is deliberately non-copyable and non-movable unless a future design proves that moving an active runtime preserves callback captures, synchronization state, and service ownership. Any such change requires a separate compatibility review.

## 14. Platform and capability policy

The `platform` and `capabilities` inputs to initialization must be treated as validated policy inputs, not arbitrary strings silently accepted by the runtime.

The contract must specify:
- Canonical platform identifiers and case/normalization rules.
- Capability naming and version semantics.
- How unknown capabilities are handled.
- How optional and required platform constraints differ.
- Whether the selected platform/capability set is retained in diagnostics and snapshots.

Platform filtering must be performed by the designated composition layer. Engine must not embed platform-specific service selection logic or introduce OS-specific dependencies into this public header.

## 15. Relationship to other Level 1 systems

Engine is an orchestrator boundary, not a replacement for the Foundation systems it composes.

| System | Relationship |
|---|---|
| FoundationContracts / Subsystems | Stable IDs, descriptors, versions, dependencies, results, and errors |
| FoundationComposition / LifecycleOrchestrator | Registration, dependency plan, callback ordering, rollback, service snapshots |
| DependencyGraph | Authoritative dependency resolution; no duplicate graph in Engine |
| FoundationHealth | Runtime lifecycle probe and aggregate health report |
| LoggingDiagnostics | Structured lifecycle events and failure context |
| TracingProfiling | Operation and callback spans/timing |
| Configuration | Supplies validated runtime configuration through an explicit service boundary |
| JobSystem | May be registered as a service; Engine must not own a second scheduler |
| EventBus | May be registered as a service; lifecycle ordering follows declared dependencies |
| MemoryResources | May be registered as a service; teardown order must respect dependents |

The runtime must not directly depend on Level 2+ application/gameplay modules. Those modules depend downward on Level 1 contracts.

## 16. Public API usage

The canonical consumer flow is:

```cpp
#include <GPlatform/CoreEngineRuntime/Engine.hpp>

using GPlatform::CoreEngineRuntime::Engine;

Engine runtime;

// Register descriptors or typed services while the runtime is Created.
// Check every Result; do not discard registration errors.

auto plan = runtime.Initialize("desktop");
if (!plan) {
    // Inspect the typed error and diagnostics.
    (void)runtime.Shutdown();
    return;
}

auto started = runtime.Start();
if (!started) {
    // Preserve the failure and perform explicit best-effort cleanup.
    (void)runtime.Shutdown();
    return;
}

// Application services are operational.
// Pause/resume only if the application lifecycle requires it.

auto snapshot = runtime.CaptureSnapshot();
// Consume the value snapshot; do not retain references into Engine internals.

auto shutdown = runtime.Shutdown();
if (!shutdown) {
    // Report cleanup failure; destructor cleanup is only a last resort.
}
```

This is an API-shape illustration. It is not a claim that every production service, cancellation path, or failure policy described above is implemented.

## 17. Build, packaging, and ABI requirements

The CoreEngineRuntime target must:
- Publish the intended C++20 requirement.
- Export the canonical target name consistently with repository naming conventions.
- Publish only the public include directory.
- Link its actual lower-level dependencies as public dependencies when required by exposed header types.
- Install the public header and exported target through the repository's package/export mechanism.
- Avoid accidental dependency on source-tree include paths.
- Build with the supported MSVC configuration and at least one supported non-MSVC compiler where the project promises portability.
- Keep warning levels enabled and avoid suppressing diagnostics to force a build.

The canonical include is `<GPlatform/CoreEngineRuntime/Engine.hpp>`. Changes to public enums, structs, signatures, inline templates, or exposed dependency types are API/ABI changes and require compatibility review.

## 18. Required verification strategy

A single happy-path lifecycle test is not sufficient for this boundary. The test suite must exercise the public contract at several levels.

### Unit tests
- Every legal and illegal state transition.
- Registration validation, duplicate IDs, invalid descriptors, and registration closure.
- State-to-health mapping and unknown-state handling.
- Snapshot value semantics and revision/completeness metadata.
- Error-code and error-context preservation.

### Integration tests
- Dependency-ordered initialize/start and reverse-order pause/shutdown.
- Optional and required dependencies.
- Platform/capability filtering.
- Typed and descriptor registration.
- Health aggregation and diagnostics integration.
- Correct linkage through the installed public target.

### Failure-recovery tests
- Failure at each service initialization position.
- Failure at each start, pause, and shutdown position.
- Rollback continues after one rollback callback fails.
- Primary error and cleanup errors are both retained.
- Repeated shutdown after success and after failure.
- Destruction after partial initialization.
- No false `Running`, `Paused`, or `Stopped` state after partial failure.

### Concurrency tests
- Concurrent read-only State and snapshot calls.
- Registration racing with initialization.
- Multiple concurrent lifecycle mutation requests.
- Snapshot capture during lifecycle transitions.
- Callback re-entry and lock-order inversion detection.
- Destruction is not raced with active member calls; invalid lifetime use is documented.

### Stress and soak tests
- Repeated construct/register/initialize/start/pause/resume/shutdown cycles.
- Large service registries and dependency graphs.
- Long-running callbacks and slow teardown.
- Bounded memory growth in diagnostics and metrics.
- Repeated failure/cleanup cycles.

### Security and robustness tests
- Malformed identifiers, dependency metadata, and capability input.
- No secret/configuration leakage through errors, logs, snapshots, or metrics.
- No use-after-free through service handles or callbacks.
- No unbounded diagnostic labels or uncontrolled resource retention.

### Toolchain and packaging tests
- Standalone public-header compile.
- MSVC and supported compiler warning-clean builds.
- Debug and Release configurations.
- CMake install/export consumer test.
- Public API compile test from an external consumer target.

Every test must assert behavior, not merely compile or check that a file exists. Test results must be reported only after the relevant test command has actually run. A configured CTest entry is not evidence that the test passed.

## 19. Acceptance criteria for Engine.hpp

The header and implementation are ready for production use only when all of the following are true:

1. The public contract is self-contained, minimal, and documented.
2. All state transitions are explicit and invalid transitions return typed errors.
3. Registration and initialization have a race-free boundary.
4. Dependency planning is delegated to one authoritative implementation.
5. Lifecycle ordering and compensation are deterministic and tested.
6. Shutdown is best-effort, idempotent after success, and preserves cleanup failures.
7. Service ownership and callback lifetimes are unambiguous.
8. Thread-safety guarantees cover callbacks, snapshots, diagnostics, and destruction.
9. Snapshots are immutable value objects with a declared consistency model.
10. Health reports only what the runtime actually knows.
11. Diagnostics and metrics are actionable, bounded, and do not leak secrets.
12. Cancellation/deadline guarantees are claimed only when enforced end-to-end.
13. The installed public API works from an external C++20 consumer.
14. Unit, integration, concurrency, stress, failure-recovery, security, and packaging evidence exists for the guarantees claimed.

## 20. Current repository implementation observed on 2026-12-24

This section deliberately separates the current source from the target contract above.

### Files inspected for this specification

- `Engine.hpp`: public state enum, snapshot, registration APIs, lifecycle methods, health/diagnostics accessors, and private composition/health members.
- `src/Engine.cpp`: lifecycle forwarding, operation mutex, atomic state updates, lifecycle health registration, snapshot assembly, and destructor-triggered shutdown.
- `CoreEngineRuntime/CMakeLists.txt`: C++20 target, public include path, FoundationComposition and FoundationHealth linkage, one lifecycle CTest executable, and install rules.
- `tests/RuntimeLifecycleTests.cpp`: one integration-style executable covering normal lifecycle, pause/resume, health, snapshot, idempotent shutdown, late registration rejection, initialization failure, and missing required dependency.
- `CoreEngineRuntime/README.md`: module ownership, API summary, state model, health notes, and test-scope description.
- `FoundationComposition/README.md` and `FoundationHealth/README.md` were identified as neighboring subsystem documentation; the full source and all tests of those subsystems were not exhaustively audited in this task.

### Confirmed from the inspected source

- `Engine` is final, non-copyable, non-movable, and has a `noexcept` destructor.
- Runtime state is stored in an atomic; lifecycle methods use an instance mutex.
- Registration is accepted only in `Created`.
- Initialization is one-shot.
- Start is accepted from `Initialized` or `Paused`; Stop is accepted only from `Running`.
- Shutdown returns success immediately when already `Stopped`; otherwise it delegates to composition.
- Dependency resolution, service callbacks, snapshots, diagnostics, and metrics are delegated to FoundationComposition.
- A critical lifecycle health check is registered in the constructor.
- The current snapshot combines runtime state, composition service snapshots, and a health evaluation.
- The current CMake file registers one lifecycle integration test executable.

### Important limits visible in the inspected source

- The public lifecycle methods hold `operation_mutex_` while calling into composition. The documented callback restriction against synchronous lifecycle re-entry is therefore significant; callback lock behavior and re-entry rejection deserve explicit verification.
- `RegisterService` is an inline template in the public header and calls composition while holding the same operation mutex.
- The health-check registration result in the constructor is discarded; registration failure is not surfaced by Engine construction or a diagnostic path in the inspected implementation.
- The current snapshot is assembled from separate state, composition, and health reads. The inspected code does not establish an atomic cross-component snapshot.
- The inspected public API does not expose cancellation tokens, deadlines, asynchronous lifecycle operations, or a structured lifecycle operation context.
- The inspected Engine wrapper does not itself demonstrate bounded callback execution or bounded shutdown.
- The inspected Engine tests do not establish broad concurrency, stress/soak, security, external installed-consumer, or comprehensive per-callback failure coverage.
- The inspected CMake file registers a single lifecycle test target. Registration of that target is not evidence that it has been built or executed.
- The current implementation delegates rollback and cleanup semantics to FoundationComposition. Those guarantees must be verified in that subsystem before being attributed to Engine.

These are observations from the files listed above, not a claim that no related implementation exists elsewhere in the repository.

## 21. Scope and evidence boundary

The requested repository-wide, file-by-file reread is broader than the evidence gathered for this file-specific specification. The entire GPlatform repository, every Level 1 dependency source, and every test suite have **not** been exhaustively re-read here. No statement in this document should be interpreted as such an audit.

No local MSVC/CMake build or test execution is claimed. The purpose of this document is to define the intended public contract and the verification evidence required to prove it, while keeping current implementation facts separate from future requirements.
