# EventMiddlewarePipelineTests.cpp — Normative Test Contract and Verification Specification

**Document status:** Normative target-state specification  
**Owning level:** Level 1 — Foundation  
**Owning system:** EventBus  
**Test source:** `tests/EventMiddlewarePipelineTests.cpp`  
**Specification:** `tests/EventMiddlewarePipelineTests.cpp.README.md`  
**Public dependency:** `GPlatform::Events`  
**Primary public headers:** `<GPlatform/Events/EventMiddlewarePipeline.hpp>`, `<GPlatform/Events/EventMiddleware.hpp>`  
**Related public contracts:** `EventContext.hpp`, `EventResult.hpp`, `EventSecurity.hpp`  
**Implementation under test:** `src/EventMiddlewarePipeline.cpp`  
**Build registration:** `tests/CMakeLists.txt`  
**CTest identity:** `GPlatform.Events.EventMiddlewarePipelineTests`  
**Language:** C++20

> This document defines what the test executable is required to prove. It is a normative behavioral contract and verification plan, not a description of current shortcomings and not evidence that every scenario listed here has already been implemented or passed.

---

## 1. Mission and verification boundary

`EventMiddlewarePipelineTests.cpp` is the focused contract suite for the middleware composition boundary owned by Level 1 EventBus. It must prove that a pipeline can register, inspect, replace, clear, and execute middleware while preserving phase ordering, descriptor identity, version monotonicity, capability restrictions, data-classification boundaries, continuation integrity, result integrity, exception containment, and execution-budget semantics.

The central verification question is:

**Can every middleware stage participate in event processing only within its declared phase, identity, version, data clearance, capabilities, and execution budget, without bypassing or corrupting the downstream EventBus result?**

The executable must test the public pipeline API and externally observable behavior. It must not inspect private members, depend on source-layout details, or link the implementation source directly. It must consume the exported `GPlatform::Events` target exactly as an ordinary Level 1 consumer does.

This suite owns the detailed middleware contract. It is not a second EventBus core suite, a general concurrency stress suite, a security-provider suite, a benchmark, or a distributed transport test. Those systems may appear as dependencies in a minimal integration scenario, but their independent guarantees remain with their owning tests.

## 2. Architectural ownership and boundaries

| Concern | Authoritative owner | Responsibility of this test |
|---|---|---|
| Middleware descriptor, phase, capability, and handler contracts | `EventMiddleware.hpp` | Verify their observable validation and enforcement through the pipeline |
| Pipeline registration and execution | `EventMiddlewarePipeline` | Exhaustively verify Add, Replace, Clear, Descriptors, and Execute |
| Event metadata and classification | `EventContext` | Supply valid contexts and verify classification gates |
| Result states and accepted/failure semantics | `EventResult` | Verify exact status and result-field preservation |
| Principal authentication and central authorization | `EventSecurity` / EventBus access controller | Verify only middleware-local classification/capability checks; do not claim this replaces central authorization |
| EventBus phase integration and dispatch lifecycle | `detail/EventBusCore.hpp` | Keep at most a small integration assertion if needed; do not duplicate the core suite |
| Thread-safe registration snapshot | `EventMiddlewarePipeline` | Verify public snapshot behavior and safe concurrent operations |
| General producer/subscriber concurrency | `EventConcurrencyTests.cpp` | Do not reproduce its broad stress matrix |
| Routing and policy decisions | `EventRoutingContractTests.cpp` and `EventSecurityTests.cpp` | Do not test unrelated routing/provider policies |
| CMake target and CTest registration | `tests/CMakeLists.txt` | Remain a registered executable linked to `GPlatform::Events` |

The pipeline is an execution-policy boundary, not an event store, router, transport, persistence engine, access-controller implementation, scheduler, or subscriber registry. Tests must preserve those ownership boundaries.

## 3. Public contract model

### 3.1 Middleware descriptor

Each registered stage has an `EventMiddlewareDescriptor` that describes:

- A stable, unique `identity` within the pipeline.
- A non-zero semantic version represented by `versionMajor`, `versionMinor`, and `versionPatch`.
- Exactly one phase: `BeforeStorage`, `AfterStorage`, or `BeforeDelivery`.
- An explicit capability set.
- A maximum permitted `DataClassification`.
- A positive execution budget expressed in milliseconds.

The descriptor is policy input, not decorative metadata. Every test must prove that changing a field which affects enforcement changes the externally observable behavior as specified.

### 3.2 Identity and version

Identity must be non-empty, no longer than 256 bytes, and contain no NUL character. It must be unique among the stages in one pipeline. A duplicate identity must be rejected; it must never silently replace an existing handler.

A descriptor version of `0.0.0` is invalid. Versions are compared lexicographically as semantic tuples: major, then minor, then patch. Replacement is valid only when the new tuple is strictly greater than the installed tuple. Equal versions and downgrades must be rejected without changing the installed descriptor or handler.

The test must distinguish identity uniqueness from version progression. Reusing an identity is permitted only through the explicit Replace operation with a strictly newer version.

### 3.3 Phases and execution order

The phases have a fixed global order:

1. `BeforeStorage`
2. `AfterStorage`
3. `BeforeDelivery`

Registration order must be non-decreasing by phase. Within one phase, middleware executes in registration order. A call to `Execute(phase, ...)` executes only stages belonging to that exact phase, followed by the supplied terminal handler.

The suite must prove all three phases independently, prove that a phase does not accidentally execute a stage from another phase, and prove the complete callback sequence. It must not infer ordering from timing.

A Replace operation may retain the existing phase or change it only when the resulting position remains valid relative to both neighboring stages. An invalid phase move must leave the previous registration intact.

### 3.4 Capabilities

The capability contract currently defines:

| Capability | Required meaning |
|---|---|
| `ReadContext` | Required baseline declaration for every middleware |
| `ReadConfidentialMetadata` | Explicit permission required when processing Confidential or Restricted context |
| `ShortCircuit` | Permission to return without invoking the downstream continuation |
| `OverrideResult` | Permission to return a result different from the downstream result after invoking it |

No capability beyond `ReadContext` is implicit. Tests must use the bitwise operators and `HasCapability` contract through real descriptors, and must verify that the absence of a required capability is rejected or denied at the correct boundary.

The suite must verify the least-privilege default: a middleware without `ShortCircuit` cannot skip the continuation, and a middleware without `OverrideResult` cannot alter the downstream result. A middleware with one capability must not thereby acquire the other.

### 3.5 Classification boundary

The classification order is `Public`, `Internal`, `Confidential`, then `Restricted`. A stage may execute only when the event classification does not exceed its descriptor's `maximumClassification`. For Confidential and Restricted contexts, the middleware must additionally declare `ReadConfidentialMetadata`.

Tests must cover both independent gates:

- The event exceeds the descriptor's maximum classification.
- The event is Confidential or Restricted but the middleware lacks the confidential-metadata capability.

They must also prove the positive cases: a stage with sufficient maximum classification and the required capability can execute. A failure must return `Unauthorized`, must not invoke that stage's handler, and must not invoke the terminal handler through that rejected stage. Error messages must identify the policy category without disclosing confidential event payload or metadata.

These middleware checks do not replace EventBus authentication, principal authorization, schema policy, or routing authorization. The suite must not claim that passing middleware classification checks grants an event principal permission to publish or deliver.

## 4. Registration and management behavior

### 4.1 Add

For every Add overload, the suite must establish:

1. A non-empty handler and valid descriptor are accepted.
2. An empty handler is rejected with `std::invalid_argument`.
3. An invalid descriptor is rejected with `std::invalid_argument`.
4. A duplicate identity is rejected without changing the original handler or descriptor.
5. A phase regression is rejected without changing existing registration order.
6. A valid addition preserves insertion order within its phase.
7. The descriptor snapshot exposes the registered metadata in that same order.

Descriptor validation cases must include empty identity, identity over the 256-byte limit, embedded NUL, zero version, invalid phase enum value, missing `ReadContext`, invalid capability bits if the public contract rejects them, invalid classification enum value, zero timeout, and negative timeout. Tests must construct invalid enum values deliberately and safely, without relying on undefined behavior.

Each negative test must assert both the exception type and the postcondition that the pipeline remains unchanged. A rejected Add must not leave a partially registered stage.

### 4.2 Replace

Replace is an atomic registration update, not a remove-then-add sequence visible to callers. The suite must prove:

- Replacing an unknown identity is rejected.
- An empty replacement handler is rejected.
- An invalid descriptor is rejected.
- Equal and older versions are rejected.
- A strictly newer version is accepted.
- A valid replacement updates the descriptor and handler for subsequent executions.
- A replacement that violates phase ordering is rejected.
- A failed replacement preserves both the old handler and old descriptor.
- A successful replacement preserves the stage's position and does not duplicate its identity.

Tests must verify behavior, not merely inspect the new version number: execute before and after replacement and prove which handler is called. A replacement must never expose a mismatched descriptor/handler pair.

### 4.3 Clear and Descriptors

`Clear()` must remove all registrations. After Clear:

- `Descriptors()` returns an empty collection.
- Executing a valid phase calls only the terminal handler.
- Re-adding a stage starts from an empty phase-ordering state.
- Repeated Clear calls are safe and idempotent.

`Descriptors()` must return a value snapshot. Mutating or retaining the returned vector must not mutate the pipeline. The suite must verify the order and complete relevant descriptor fields, not only the vector size.

### 4.4 Legacy compatibility overload

The compatibility overload `Add(EventMiddleware)` must remain a constrained adapter:

- It creates a generated identity in the `legacy.callback.` namespace.
- It runs in `BeforeDelivery`.
- It receives only the baseline `ReadContext` capability.
- Its maximum classification is `Internal`.
- It cannot short-circuit or override a downstream result.
- An empty legacy callback is rejected.

The test must verify the observable phase, capabilities, classification ceiling, and behavior. It must not assert a particular process-global generated numeric suffix, because that value is not a stable test contract. Two independent legacy registrations must not collide within one pipeline.

The legacy overload exists for source compatibility; it must not become an escape hatch around descriptor validation or least-privilege enforcement.

## 5. Execution and continuation contract

### 5.1 Terminal handler

A valid Execute call requires a non-empty terminal handler. If the terminal handler is empty, the pipeline must return `MiddlewareRejected` with a useful diagnostic and must not invoke any middleware.

When no middleware is registered for the selected phase, a valid terminal handler must be invoked exactly once and its result must be returned unchanged.

### 5.2 Registration order and nesting

Middleware is composed so that the first registered stage is the first stage entered. When each stage calls `next()`, the next registered stage executes, and the terminal handler is last. The suite must use an ordered trace and assert the complete sequence, including unwind behavior when a middleware records work after `next()` returns.

Tests must cover zero, one, and multiple stages in a phase, plus stages registered in other phases. The exact result from the terminal handler must remain observable at the end unless a declared capability explicitly permits a valid transformation.

### 5.3 Exactly-once continuation

For one middleware invocation, `next()` may be invoked at most once. The suite must prove:

- Calling next once proceeds downstream exactly once.
- Calling next twice is rejected as `MiddlewareRejected`.
- The second call does not execute the downstream chain a second time.
- The middleware cannot hide the repeated call by returning the first result.
- The terminal handler's invocation count remains one.

The test should record downstream invocations independently from the returned EventResult. A result-only assertion is insufficient to prove exactly-once execution.

### 5.4 Short-circuit

A middleware without `ShortCircuit` must be rejected if it returns without calling next. A middleware with `ShortCircuit` may intentionally stop the chain, but it must not claim an accepted outcome without executing downstream.

The suite must cover:

- Unauthorized short-circuit attempt.
- Authorized short-circuit returning a failure/rejection result.
- Authorized short-circuit attempting to return an accepted status such as Delivered, Accepted, AcceptedQueued, Stored, or NoSubscribers.
- Proof that the terminal handler is not called for a valid authorized short-circuit.
- Proof that a rejected short-circuit does not accidentally report successful delivery.

The test must assert exact status, delivered count, message semantics where stable, and terminal invocation count. It must not equate `EventResult::Accepted()` with proof that the event was actually delivered.

### 5.5 Result integrity and OverrideResult

When middleware calls next, it receives the downstream result. Without `OverrideResult`, it must return an identical result. Equality for this contract includes status, delivered count, message, and sequence.

The suite must prove that changing any one of those fields without permission is rejected. It must also prove that an authorized override can make a deliberate, bounded change and that the final result is the one returned by the middleware.

An authorized override is not permission to forge delivery side effects. The test must distinguish changing result metadata from invoking subscribers or repeating downstream work. A middleware that changes a result must not be able to make a non-delivery terminal appear to have delivered callbacks unless the broader EventBus contract independently establishes that behavior.

## 6. Exception containment and failure behavior

Middleware is user-supplied callback code. Exceptions must not escape the pipeline's Execute boundary.

The suite must include:

- A middleware that throws `std::runtime_error`.
- A middleware that throws another `std::exception` subtype.
- A middleware that throws a non-standard exception.
- A downstream/terminal handler exception, with behavior asserted according to the documented boundary contract.
- A handler that throws after next has already executed.
- A handler that throws before next.

For middleware exceptions, the observable result must be `MiddlewareRejected`; the diagnostic should identify the middleware identity and distinguish a standard exception from an unknown exception without exposing secret context data. The suite must verify whether downstream was reached and must ensure the exception is not allowed to escape to the caller.

Failure paths must not leave pipeline registration corrupted. A later independent Execute call must still work. The suite must avoid asserting implementation-specific exception text beyond stable diagnostic fragments that form part of the public contract.

## 7. Execution budget and deadline semantics

### 7.1 Meaning of timeout

The descriptor timeout is a middleware execution budget, not a mechanism that forcibly terminates an arbitrary C++ callback. The execution context exposes `DeadlineExceeded()` and `Remaining()` so a cooperative middleware can observe its deadline and stop its own work.

The current contract excludes time spent executing downstream from the current middleware's active budget. The suite must prove this distinction:

- A slow terminal handler alone must not cause an otherwise fast middleware to exceed its own budget.
- A slow downstream middleware must be accounted for as downstream work by the upstream stage.
- Time spent by a middleware before and after next remains part of that middleware's own budget.
- A middleware that exceeds its own budget returns `MiddlewareRejected`, even if it returns a different result.
- A cooperative handler can observe `DeadlineExceeded()` and a non-increasing `Remaining()` value.
- Remaining time is zero once the deadline is reached and positive before the deadline, subject to millisecond rounding.

### 7.2 Deterministic timing tests

Timing tests must be bounded, isolated, and tolerant of normal scheduler jitter. Use small positive margins rather than asserting exact elapsed milliseconds. Where practical, use synchronization gates to control when downstream work starts and finishes. Do not rely on a single extremely short sleep as the sole proof of a deadline transition.

The test must always have a finite upper bound and must release every gate on all exit paths. A timeout test that can hang indefinitely is itself a test defect.

### 7.3 No false hard-cancellation claim

The pipeline cannot safely preempt arbitrary synchronous C++ middleware. Documentation and assertions must not describe timeout as thread termination, forced cancellation, or a hard real-time guarantee. The contract is budget detection and cooperative observation, followed by rejection when execution returns after its budget.

## 8. Concurrency, snapshots, and reentrancy

The pipeline protects its registration collection with an internal mutex and copies the selected stages before invoking handlers. Tests must validate the public consequences without depending on the private mutex implementation.

Required scenarios:

1. **Concurrent read:** multiple threads call Descriptors and Execute while registrations remain stable; each sees a valid complete snapshot.
2. **Concurrent registration:** Add and Replace operations are serialized and produce no duplicate identity or invalid phase order.
3. **Execute versus Add:** an execution already holding a snapshot follows one coherent set of stages; a later execution sees the newly registered stage.
4. **Execute versus Replace:** an in-flight execution may finish using the old captured handler while a subsequent execution uses the replacement; descriptor and callback must remain paired.
5. **Execute versus Clear:** an in-flight snapshot remains safe, while executions beginning after Clear observe an empty pipeline.
6. **Reentrant observation:** a middleware may call safe public inspection operations such as Descriptors without deadlocking.
7. **Callback isolation:** arbitrary middleware callbacks must not run while the registration lock is held.

Use barriers, latches, promises, or condition variables to establish race windows deterministically. Avoid sleeps as synchronization. Use atomics or mutex-protected observations for shared test state. Every spawned thread must be joined, and every synchronization primitive must have a bounded wait.

This executable should include focused concurrency regression cases for pipeline snapshot semantics. Large randomized stress loops, broad EventBus producer/consumer contention, queue pressure, and shutdown races belong to `EventConcurrencyTests.cpp`.

## 9. Input and state invariants

The test must construct valid EventContext objects for ordinary scenarios. Invalid contexts must be introduced only when the scenario explicitly verifies the pipeline's behavior for that input; the test must not accidentally conflate EventContext validation with middleware authorization.

The pipeline is expected to preserve caller-owned context: handlers receive a const reference and must not be able to mutate the original event context through the public signature. The suite should verify that context identity and classification observed by each handler remain consistent throughout one Execute call.

Each scenario must use fresh pipeline state unless it is explicitly testing Add/Replace/Clear transitions. No test may depend on execution order, prior static identity allocation, wall-clock date, machine load, or another test's side effects.

## 10. Required scenario matrix

| Area | Minimum scenario | Required proof |
|---|---|---|
| Descriptor validity | Valid descriptor | Registration and metadata snapshot succeed |
| Descriptor rejection | Empty, oversized, NUL identity; zero version; invalid phase/capability/classification; non-positive timeout | `invalid_argument`; no partial mutation |
| Identity | Duplicate Add | Rejected; original handler remains installed |
| Phase ordering | Phase regression | Rejected; existing order remains unchanged |
| Execution phases | BeforeStorage, AfterStorage, BeforeDelivery | Only selected phase runs, in registration order |
| Terminal | Empty terminal | `MiddlewareRejected`; no middleware invocation |
| Empty phase | No matching middleware | Terminal invoked exactly once; result unchanged |
| Replace | Unknown identity, empty handler, invalid descriptor, stale/equal version | Rejected; old handler and descriptor remain |
| Replace | Strictly newer version | New handler and descriptor used by subsequent executions |
| Replace phase | Move across preceding/following phase boundary | Invalid move rejected without mutation |
| Clear | Clear empty and populated pipeline | Empty descriptor snapshot; terminal-only execution |
| Legacy adapter | Add legacy callback | BeforeDelivery, Internal-only, ReadContext-only, no elevated behavior |
| Classification | Above maximum classification | Unauthorized; middleware and downstream are not invoked through rejected stage |
| Confidential capability | Confidential/Restricted without capability | Unauthorized |
| Confidential capability | Sufficient ceiling and capability | Handler and terminal execute |
| Continuation | Call next once | Downstream exactly once |
| Continuation | Call next twice | MiddlewareRejected; downstream still exactly once |
| Short-circuit | Missing capability | MiddlewareRejected |
| Short-circuit | Authorized failure result | Returned as the intentional terminal result; downstream not called |
| Short-circuit | Authorized accepted result | MiddlewareRejected |
| Result integrity | Change status/count/message/sequence without capability | MiddlewareRejected |
| Result override | Authorized bounded override | Expected final result and no duplicate side effect |
| Exceptions | Standard and non-standard throws | MiddlewareRejected; exception contained |
| Deadline | Handler exceeds own budget | MiddlewareRejected after return |
| Deadline | Slow downstream | Excluded from upstream middleware's own budget |
| Cooperative deadline | Handler inspects execution context | Deadline and remaining-time observations are correct |
| Snapshot | Execute concurrent with Add/Replace/Clear | Coherent old/new snapshots, no partial state |
| Reentrancy | Inspect descriptors from callback | No deadlock |
| Reuse | Execute after a rejected operation or callback failure | Pipeline remains usable |

This matrix is the minimum baseline. New public descriptor fields, phases, capabilities, result states, or execution-context behavior must add corresponding positive and negative cases.

## 11. Test fixture and implementation quality

The test source should remain readable and diagnostically useful. Prefer small named scenario functions or narrowly scoped blocks, a shared descriptor factory with explicit overrides, and small recording helpers.

Requirements:

- Keep each scenario independent and reset its own observed state.
- Assert exact `EventStatus` values, not only boolean conversion or `Accepted()`.
- Assert callback counts and ordered traces separately from result values.
- Use explicit descriptors in security-sensitive scenarios; do not rely on defaults accidentally.
- Verify postconditions after every rejected operation.
- Keep callback bodies short and free from unrelated production logic.
- Do not use arbitrary sleeps for synchronization.
- Use bounded waits and guaranteed thread cleanup in concurrency/timing scenarios.
- Avoid global mutable test state except where the legacy generated identity behavior itself is being verified.
- Provide failure messages or named scenario boundaries so a failed assertion can be traced to the contract under test.
- Do not suppress compiler warnings or weaken production validation to make tests pass.

The test currently follows a standalone `main()`/assertion style. If that style remains, CMake must keep assertions enabled for the test executable in every supported configuration. The current test registration applies `-UNDEBUG` (and the corresponding MSVC option) for this purpose. A future test-framework migration must preserve the same guarantees and must not silently turn assertions off in Release.

## 12. Build and CTest contract

The test must remain registered in `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt` under the existing `EventMiddlewarePipelineTests` executable entry.

Expected build properties:

- C++20.
- Link only to `GPlatform::Events` for the production API.
- Inherit the EventBus sanitizer configuration through `gplatform_events_apply_sanitizer`.
- Keep warning flags consistent with neighboring EventBus tests.
- Register exactly one discoverable CTest test named `GPlatform.Events.EventMiddlewarePipelineTests`.
- Remain gated by `GPLATFORM_EVENTS_BUILD_TESTS`; it must not become an always-on production dependency.
- Do not add a second executable or duplicate test registration for the same source.

A test source that exists but is not built and registered is not sufficient. Conversely, this specification does not authorize changing build configuration unless the actual build registration is found to be incorrect.

## 13. Verification profiles

The following commands are reproducible examples; use a supported toolchain and an out-of-source build directory. They are not evidence that the commands have been executed.

### 13.1 Configure and build the focused target

```powershell
cmake -S . -B build-eventbus-tests -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build-eventbus-tests --config Debug --target EventMiddlewarePipelineTests
```

### 13.2 Run the focused CTest

```powershell
ctest --test-dir build-eventbus-tests -C Debug --output-on-failure -R "^GPlatform\\.Events\\.EventMiddlewarePipelineTests$"
```

### 13.3 Run the EventBus test suite

```powershell
ctest --test-dir build-eventbus-tests -C Debug --output-on-failure -R "^GPlatform\\.Events\\."
```

### 13.4 Sanitizer profile

Where a supported non-MSVC GCC/Clang environment is available, configure a separate build directory with an appropriate EventBus sanitizer profile, for example:

```powershell
cmake -S . -B build-eventbus-tsan -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON -DGPLATFORM_EVENTS_SANITIZER=THREAD
cmake --build build-eventbus-tsan --target EventMiddlewarePipelineTests
ctest --test-dir build-eventbus-tsan --output-on-failure -R "^GPlatform\\.Events\\.EventMiddlewarePipelineTests$"
```

Sanitizer availability is platform/compiler-dependent. Do not claim race freedom from a normal unit-test pass. Record the exact compiler, platform, configuration, command, exit code, and sanitizer output for every actual run.

## 14. Acceptance criteria

The test specification is satisfied only when all of the following are true:

1. The executable exercises the public `EventMiddlewarePipeline` API through `GPlatform::Events`.
2. Descriptor validation and registration invariants have positive and negative coverage.
3. Phase ordering and phase isolation are proved with deterministic traces.
4. Add, Replace, Clear, and Descriptors have state-preservation and snapshot coverage.
5. Capability and classification boundaries are independently verified.
6. Continuation invocation is at-most-once and short-circuit behavior is proven.
7. Result tampering is rejected unless explicitly authorized.
8. Standard and unknown exceptions are contained at the middleware boundary.
9. Timeout semantics distinguish a middleware's own active work from downstream execution and do not claim hard cancellation.
10. Concurrency tests prove coherent snapshots and callback isolation without unbounded waits.
11. The test remains correctly registered in CMake/CTest and assertions remain enabled.
12. Test output and reports distinguish implemented scenarios from scenarios actually executed.

A passing test executable proves only the behaviors it actually asserts and runs. It does not prove all EventBus security, routing, persistence, distributed delivery, or system-wide concurrency guarantees.

## 15. Evidence and reporting rules

When reporting this test, use precise evidence labels:

- **Implemented:** a scenario exists in the test source.
- **Registered:** CMake builds the executable and CTest discovers it.
- **Built:** the named target compiled successfully in a stated environment.
- **Tested:** the named CTest executable was actually run.
- **Verified:** the observed result supports a specific contract claim.
- **Not run:** no execution was performed.
- **Blocked:** a concrete missing prerequisite prevented execution.
- **Planned:** a scenario is specified but not implemented.

Never infer that a test passed because it is present in the repository. Never infer runtime correctness from successful compilation. Never claim complete middleware verification while required cases are absent or unexecuted.

## 16. Change-control requirements

Any change to the middleware descriptor, phase enum, capability flags, result semantics, timeout model, continuation contract, or replacement behavior must update this specification and the executable test source in the same change set.

Changes must preserve Level 1 ownership and the public EventBus dependency direction. Do not add a dependency on Level 2 or higher systems to test middleware behavior. Do not weaken access controls, shorten safety checks, or change production semantics solely to satisfy an assertion.

The specification must be reviewed whenever the public middleware contract changes. It must not drift into a claim that describes intended future behavior as already implemented.

## 17. Related files

- `include/GPlatform/Events/EventMiddlewarePipeline.hpp` — public pipeline operations and stage storage abstraction.
- `include/GPlatform/Events/EventMiddleware.hpp` — descriptors, phases, capabilities, handler signatures, and execution-budget context.
- `include/GPlatform/Events/EventContext.hpp` — event context and data classification.
- `include/GPlatform/Events/EventResult.hpp` — status, delivery count, message, sequence, and accepted semantics.
- `include/GPlatform/Events/EventSecurity.hpp` — central principal/authentication/authorization contracts.
- `src/EventMiddlewarePipeline.cpp` — pipeline registration, replacement, snapshot, and execution implementation.
- `include/GPlatform/Events/detail/EventBusCore.hpp` — EventBus integration and phase invocation context.
- `tests/EventCoreTests.cpp` — public EventBus core contract.
- `tests/EventConcurrencyTests.cpp` — broader EventBus concurrency contract.
- `tests/EventRoutingContractTests.cpp` — routing and policy contract.
- `tests/EventSecurityTests.cpp` — EventBus security contract.
- `tests/CMakeLists.txt` — executable and CTest registration.
- `CMakeLists.txt` — EventBus target, language standard, and test options.

## 18. Final contract

`EventMiddlewarePipelineTests.cpp` must be the authoritative executable proof that middleware composition is ordered, explicit, least-privilege, versioned, bounded, exception-contained, and safe under concurrent registration changes.

The pipeline must remain a small and predictable policy-composition mechanism. Middleware may inspect context only within its declared clearance, may skip or transform downstream behavior only with explicit capabilities, may invoke downstream at most once, and must not turn a failed or unexecuted delivery into a success-shaped result. The test suite must make these guarantees observable through the public API and must remain separate from the responsibilities of EventBus routing, authorization, storage, transport, and subscriber lifecycle systems.
