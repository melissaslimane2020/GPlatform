# RuntimeLifecycleTests — CoreEngineRuntime Lifecycle Contract

## 1. Purpose

`RuntimeLifecycleTests.cpp` is the executable integration specification for the Level 1 Foundation application/platform lifecycle host.

Its responsibility is to prove that `GPlatform::CoreEngineRuntime::Engine` coordinates registered Foundation services through the supported lifecycle, exposes coherent state and health information, preserves dependency ordering, handles failures deterministically, and performs terminal cleanup safely.

This test is about the **application and platform service host**. It is not a test of the Level 6 game/simulation runtime, frame scheduling, ECS/world execution, rendering, gameplay, or a second service registry.

The tests must validate observable behavior through the public CoreEngineRuntime API. They must not reach into private members, depend on implementation layout, or duplicate the implementation's algorithms in test code.

## 2. Architectural ownership and boundaries

The test is an integration boundary across these existing responsibilities:

- **CoreEngineRuntime / Engine:** owns the application-facing lifecycle state and serializes lifecycle operations.
- **FoundationComposition:** retains typed service instances, adapts service callbacks, and delegates lifecycle coordination.
- **LifecycleOrchestrator:** remains the authority for dependency planning, ordered lifecycle execution, rollback, and service-level cleanup.
- **FoundationHealth:** evaluates registered health checks and aggregates their results.
- **Individual Foundation services:** own their own service-specific behavior, diagnostics, resources, and health probes.

The test must not introduce a parallel dependency resolver, service state machine, scheduler, health registry, or ownership model. A test double may observe callback order and inject deterministic outcomes, but it must not replace the production orchestration path.

The test must preserve the Level 1 / Level 6 boundary: CoreEngineRuntime provides the host lifecycle; higher-level runtime systems consume that boundary without moving simulation responsibilities into Level 1.

## 3. Public contract under test

The public contract is defined by the behavior of:

- `Engine::Register` and `Engine::RegisterService<T>`
- `Engine::Initialize(platform, capabilities)`
- `Engine::Start()`
- `Engine::Stop()`
- `Engine::Shutdown()`
- `Engine::State()`
- `Engine::CaptureSnapshot()`
- `Engine::EvaluateHealth()`
- `Engine::Diagnostics()` and `Engine::Metrics()`

The tests should treat returned `Subsystems::Result` values as first-class outcomes. A failure is not adequately tested by checking only the final state: the error code, diagnostic context, callback trace, cleanup outcome, and subsequent legal/illegal operations must also be verified.

### 3.1 Runtime state model

The intended state model is:

```text
Created
  -> Initializing
  -> Initialized
  -> Running
  <-> Paused
  -> ShuttingDown
  -> Stopped

Lifecycle failure -> Failed
Failed -> ShuttingDown -> Stopped (when cleanup succeeds)
```

The following invariants must be covered:

1. A new engine begins in `Created`.
2. Registration is accepted only before initialization starts.
3. Initialization is one-shot for an Engine instance.
4. Successful initialization reaches `Initialized`.
5. Start is legal from `Initialized` and from a successfully paused `Paused` state.
6. Successful start reaches `Running`.
7. Stop pauses a running engine and reaches `Paused`; it is not terminal shutdown.
8. A successful resume returns to `Running`.
9. Shutdown is terminal and successful shutdown reaches `Stopped`.
10. Repeated successful shutdown is idempotent and does not repeat service cleanup callbacks.
11. A lifecycle operation that fails leaves the engine in a defined failure state and exposes the original failure.
12. A failed engine cannot be started or silently reinitialized.
13. Destruction performs best-effort cleanup; callers that need to inspect cleanup errors must call `Shutdown()` explicitly.

Tests must distinguish a rejected operation from a lifecycle failure. For example, calling `Start()` in an illegal state should return an invalid-state result without pretending that a service callback ran.

## 4. Service fixture and observation model

Use small deterministic service fixtures rather than real operating-system services. A fixture should:

- Have a stable service ID and, where relevant, a version and dependency declaration.
- Record each lifecycle callback in an externally owned, safely managed event log.
- Allow each callback to return success or a selected `Subsystems::Error`.
- Optionally block on a test-controlled synchronization primitive when exercising concurrency.
- Expose counters for initialize, start, stop, and shutdown invocations.
- Keep its observation state alive for the entire callback and cleanup lifetime.

The fixture must not rely on sleeps to create ordering. Use barriers, latches, condition variables, promises/futures, or other bounded synchronization primitives with explicit timeouts.

Every test must own its engine and fixtures locally. Avoid global mutable state, shared test ordering, environment-dependent paths, wall-clock assumptions, and nondeterministic random inputs.

## 5. Required behavioral test matrix

The suite should be organized into focused test cases with descriptive names. Each case should assert the returned result, state transition, callback trace, and relevant snapshot or health data.

### 5.1 Construction and registration

Verify:

- Initial state is `Created`.
- Valid descriptors and typed service registrations succeed.
- Duplicate or malformed service IDs are rejected according to the underlying subsystem contract.
- Null service ownership is rejected where the public registration contract requires a live instance.
- Required and optional dependencies retain their declared semantics.
- Registration after initialization begins is rejected.
- Rejected registration does not invoke lifecycle callbacks or corrupt previously registered services.
- Typed service ownership is retained for the required composition lifetime.

### 5.2 Dependency planning and initialization

Verify:

- Providers initialize before their dependants.
- Independent services follow the deterministic ordering guaranteed by the dependency planner.
- Platform constraints and requested capabilities are applied to planning.
- Missing required dependencies fail before any service lifecycle callback executes.
- Optional missing dependencies follow the documented optional-dependency policy.
- Dependency cycles and invalid dependency declarations produce explicit errors.
- The returned dependency plan identifies the actual startup order.
- A successful initialization invokes each required initialize callback exactly once.
- Repeated initialization is rejected and does not reinitialize services.

Do not assert an arbitrary order between independent services unless that order is an explicit, documented planner guarantee.

### 5.3 Start, pause, and resume

Verify:

- Services start in dependency order.
- A successful start reaches `Running`.
- Stop invokes stop callbacks in reverse dependency order.
- A successful stop reaches `Paused`.
- Resume starts services in the supported order and returns to `Running`.
- Repeated stop while not running is rejected without duplicate callbacks.
- Start from `Created`, `Initializing`, `ShuttingDown`, `Stopped`, or `Failed` is rejected.
- Callback counts and traces prove that pause/resume is distinct from terminal shutdown.

### 5.4 Terminal shutdown and destruction

Verify:

- Shutdown from each supported lifecycle state follows the documented cleanup contract.
- Service shutdown/cleanup follows reverse dependency order.
- Every eligible service is given its required cleanup opportunity even when another cleanup callback fails, subject to the orchestrator's documented guarantees.
- Cleanup failures are preserved in the returned result and diagnostics rather than silently discarded.
- Successful shutdown reaches `Stopped`.
- Repeated shutdown after success does not invoke callbacks again.
- Registration and start after successful shutdown are rejected.
- Destructor cleanup is best-effort and noexcept; explicit shutdown remains the observable error-reporting path.
- Service instances are released at the documented ownership boundary.

### 5.5 Initialization, start, and stop failure recovery

Inject failures at individual callback boundaries and verify:

- The original error code, message, and service context survive propagation.
- The engine enters the documented failed state.
- Services that completed earlier lifecycle stages are rolled back in the correct reverse order.
- A callback that fails is not incorrectly recorded as successfully completed.
- Rollback continues for other eligible services when the orchestration contract requires it.
- Cleanup errors do not overwrite or hide the initiating failure; all relevant errors remain diagnosable.
- The failed engine rejects new starts and registration.
- Explicit shutdown can perform remaining cleanup and reaches `Stopped` only when cleanup succeeds.
- Repeated cleanup does not double-release resources or repeat completed cleanup callbacks.

Each injected failure should be isolated in its own test so the failing boundary and expected trace remain obvious.

### 5.6 Health integration

Verify the runtime-owned lifecycle health check is registered with a stable identifier and criticality, and that its result tracks the runtime state.

The lifecycle probe must not be mistaken for a complete health assessment of the machine or every Foundation subsystem. Service-specific checks must be registered by their owning services.

Test at least:

- Health before initialization.
- Health after successful initialization.
- Health while running.
- Health while paused.
- Health during or after a lifecycle failure.
- Health after shutdown.
- Aggregate behavior when the runtime lifecycle probe is combined with additional critical and non-critical checks.
- Snapshot health and separately evaluated health are internally consistent for the state/revision they represent.

Assert the documented `FoundationHealth` aggregation policy, including how `Unknown`, `Degraded`, and `Unhealthy` results from critical checks affect the aggregate. Do not hard-code a policy that differs from the FoundationHealth contract.

### 5.7 Snapshots, diagnostics, and metrics

Verify:

- A snapshot contains the runtime state, service snapshots, and health report.
- Service snapshots represent the orchestrator's observable service states, not guessed states maintained by the test.
- Snapshot data is self-consistent and safe to inspect after capture.
- Diagnostics preserve service identity and failure context.
- Metrics reflect actual lifecycle operations and are not fabricated by test fixtures.
- Reading a snapshot or diagnostics does not itself mutate lifecycle state or invoke lifecycle callbacks.

If concurrent snapshot capture is part of the supported API contract, test it under concurrent lifecycle activity with bounded synchronization. If it is not yet a guaranteed contract, do not label the API thread-safe based only on an atomic runtime-state field; establish and document the synchronization guarantee before adding such an assertion.

### 5.8 Concurrency and reentrancy

The engine serializes lifecycle operations. Tests must verify the documented serialization behavior without depending on thread scheduling.

Cover:

- Concurrent attempts to perform mutually exclusive lifecycle operations.
- Registration racing with initialization: exactly one legal ordering must win, and no service may be registered after initialization has begun.
- Concurrent state reads while lifecycle operations are in progress.
- Bounded completion and absence of deadlock for supported call patterns.
- Observer/read-only callbacks where the underlying composition contract explicitly permits reentrant reads.

Service lifecycle callbacks must not synchronously call lifecycle operations on the same Engine instance unless the implementation explicitly supports that behavior. Tests must not accidentally deadlock themselves by violating this documented restriction. Any future reentrancy support must have a separately specified contract and dedicated tests.

### 5.9 Failure recovery and repeated use

Verify that an Engine instance is one-shot: after initialization has been attempted, callers create a new Engine for a new application lifetime. Do not simulate restart by resetting private state or reconstructing internal composition objects.

A new independent Engine must be able to execute a complete lifecycle after another Engine has stopped or failed, without inheriting the previous instance's service registrations, callback trace, health state, or diagnostics.

## 6. Assertion quality

Assertions must prove behavior, not merely that a function returned a truthy value.

For each important transition, assert as applicable:

- The exact result success/failure.
- The exact error code and relevant error context.
- The before/after runtime state.
- The exact ordered callback trace.
- Callback invocation counts.
- Dependency plan contents.
- Service snapshots and health states.
- Whether forbidden callbacks did not run.
- Whether a repeated operation caused no additional side effects.

Use explicit test failure messages or the project's chosen test framework when available. If plain `assert` remains the project convention, the test target must compile with assertions enabled in every configuration used for verification. The current CMake target explicitly undefines `NDEBUG`; preserve that guarantee or replace it with a test framework whose checks remain active in release builds.

Never place a required side effect solely inside an assertion expression. Tests must still execute the operation when assertion checks are compiled differently.

## 7. Test organization and maintainability

Keep each test focused on one contract or failure boundary. Prefer descriptive functions or framework test names such as:

- `ConstructionAndRegistration`
- `DependencyPlanAndInitialization`
- `StartPauseAndResume`
- `ShutdownIsIdempotent`
- `MissingRequiredDependencyFailsBeforeCallbacks`
- `InitializationFailureRollsBackCompletedServices`
- `StartFailurePreservesErrorAndCleansUp`
- `StopFailurePreservesCleanupDiagnostics`
- `HealthTracksLifecycleState`
- `SnapshotContainsCoherentRuntimeAndServiceState`
- `ConcurrentLifecycleCallsAreSerialized`
- `NewEngineStartsAnIndependentLifetime`

Shared helpers should reduce duplication without hiding the action under test. Avoid giant fixtures with implicit behavior, broad catch-all tests, magic sleeps, order-dependent test cases, and assertions against private implementation details.

The executable entry point must run every registered test case and return a non-zero process status when any case fails.

## 8. Build and CTest integration

The test is built only when `GPLATFORM_BUILD_TESTS` is enabled.

The existing CoreEngineRuntime CMake integration should continue to:

- Build `RuntimeLifecycleTests.cpp` as a dedicated test executable.
- Link the test to the public CoreEngineRuntime target and obtain transitive production dependencies through that target.
- Require C++20.
- Enable strict compiler warnings consistently with the module.
- Keep assertions/checks active in the test executable.
- Register a stable CTest name: `GPlatform.CoreEngineRuntime.Lifecycle`.
- Apply meaningful labels and a finite timeout.
- Avoid adding test-only dependencies to the production library or exporting the test executable as a production target.

The test must be runnable through the repository's normal configure/build/CTest workflow. Documentation of a registered test is not evidence that it has been built or executed.

## 9. Verification evidence and reporting

A verification report for this test must distinguish these states:

1. **Authored:** source or documentation exists.
2. **Configured:** CMake generated the test target and CTest registration.
3. **Built:** the test executable compiled and linked successfully.
4. **Executed:** the named CTest test ran.
5. **Passed:** the test process and CTest reported success.
6. **Environment coverage:** compiler, platform, build configuration, and relevant runtime environment are recorded.

Do not claim that lifecycle behavior is proven merely because the source contains assertions or because CMake registers the test. Do not report concurrency, stress, sanitizer, platform, or failure-recovery coverage unless the corresponding tests were actually implemented and executed in the stated environment.

## 10. Explicit non-goals

This file must not become a substitute for:

- Unit tests owned by FoundationComposition or LifecycleOrchestrator.
- FoundationHealth registry, timeout, cancellation, and aggregation tests.
- JobSystem, EventBus, MemoryResources, Configuration, LoggingDiagnostics, or TracingProfiling service tests.
- Level 6 simulation, ECS, world, frame scheduler, rendering, or gameplay tests.
- Operating-system integration tests for platform-specific resources.
- Performance benchmarks or long-running stress suites.

CoreEngineRuntime lifecycle integration tests may use those modules' public contracts, but each module remains responsible for proving its own implementation.

## 11. Definition of done

This test specification is satisfied only when:

- Every public lifecycle transition and legal/illegal operation has an explicit test.
- Dependency ordering and missing/cyclic dependency failures are proven through the real composition/orchestration path.
- Initialization/start/stop/shutdown failure injection proves error propagation and cleanup behavior.
- Health, snapshots, diagnostics, and metrics are checked against observable runtime behavior.
- Concurrency assertions match a documented synchronization contract and use bounded deterministic coordination.
- Test checks remain active in the configured build.
- The CTest registration is discoverable and the test is actually built and executed in a declared environment.
- Test reports state exactly what passed and what remains unverified.

The purpose of this file is to define the quality bar the test must meet. It is not a claim that every item above is already implemented or that any build/test command has been run.
