# ApplicationCompositionRootTests.cpp — Test Architecture and Verification Contract

> **Canonical test source:** `Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/tests/ApplicationCompositionRootTests.cpp`  
> **This specification:** `Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/tests/ApplicationCompositionRootTests.cpp.README.md`  
> **Owning system:** Level 10 — Studio Interface and User Experience / Application Composition  
> **Production API:** `GPlatform::Editor::ApplicationCompositionRoot`  
> **Production target:** `GPlatformEditorApplicationComposition`  
> **Test executable:** `GPlatformApplicationCompositionRootTests`  
> **CTest name:** `GPlatform.ApplicationCompositionRoot`  
> **Language baseline:** C++20

## 1. Purpose

This test source is the executable behavioral specification for the application lifecycle coordinator. Its job is to prove that the real `ApplicationCompositionRoot` implementation correctly coordinates a sequence of independently owned application stages.

It must verify externally observable lifecycle guarantees, not merely that the class compiles, that callbacks can be stored, or that a happy-path example runs.

The test suite must establish that:

1. stage registration is validated and deterministic;
2. initialization follows registration/dependency order;
3. only successfully initialized stages are counted as active;
4. startup stops at the first failed stage;
5. rollback and normal shutdown execute in strict reverse order;
6. callback exceptions are contained according to the public `noexcept` contract;
7. cleanup continues when an individual shutdown callback fails;
8. state transitions and restart behavior are coherent;
9. the host can rely on the root's documented ownership and lifecycle semantics;
10. unsupported concurrency and reentrancy are not accidentally presented as supported behavior.

The test file is a test owner, not a second implementation of the composition root. It must link the production library and exercise the production public header.

## 2. Architectural position and ownership

Application Composition belongs to Level 10. It coordinates application lifecycle; it does not own the implementations of the engine, project, assets, scenes, renderer, audio engine, timeline, recorder, editor windows, or command system.

The test suite must preserve these boundaries:

- Level 1 owns foundation services and shared runtime infrastructure.
- Level 2 owns project, asset identity, asset registry, import and content services.
- Level 3 owns world and scene state and lifecycle.
- Level 5 owns rendering backends, graphics-device resources and rendering services.
- Level 6 owns engine/game runtime and execution services.
- Level 7 owns audio-domain services.
- Level 8 owns timeline, video composition and A/V synchronization policy.
- Level 9 owns screen-recording and capture services.
- Level 10 owns application composition and editor presentation integration.
- Level 11 owns command and automation infrastructure.

The root receives lifecycle callbacks from its host. Tests of the root must not instantiate private internals of those systems or duplicate their lifecycle logic. Real host-to-subsystem wiring belongs in a separate host integration test.

Creator Studio and Audio Mixer remain separate workspaces. Composition may coordinate their service lifetimes through explicit owner APIs, but tests must not introduce a merged visual workspace, shared mutable UI state, or a new Level 10 owner for audio/video domain behavior.

## 3. Contract under test

The public class is `GPlatform::Editor::ApplicationCompositionRoot`. Its current public surface consists of:

| API | Required observable contract |
|---|---|
| `AddStage(name, initialize, shutdown)` | Adds one uniquely named stage only while registration is permitted; rejects invalid input without changing the existing registration set. |
| `Initialize()` | Synchronously invokes registered initialization callbacks in registration order and returns true only if all required stages succeed. |
| `Shutdown()` | Performs best-effort reverse-order teardown of all successfully initialized stages and is safe to call repeatedly. |
| `GetState()` | Returns the documented lifecycle state. |
| `GetInitializedStageCount()` | Returns the number of successfully initialized stages whose shutdown has not yet been processed. |
| `GetLastError()` | Returns the most recent startup failure diagnostic, according to the documented clearing/retention policy. |

The state model is:

- `Configuring`
- `Initializing`
- `Running`
- `ShuttingDown`
- `Stopped`
- `Failed`

The production API is synchronous and is not currently a thread-safe lifecycle coordinator. Unless the API is deliberately extended and separately verified, callers must externally serialize registration, initialization, state inspection and shutdown. The test suite must not call undefined concurrent operations and then label the implementation thread-safe.

## 4. Test design principles

### 4.1 Test behavior, not implementation layout

Tests should observe callback traces, callback counts, state values, return values, initialized-stage counts and diagnostic content. They must not assert private member layout, container choice, internal loop structure, or incidental implementation details.

### 4.2 Use deterministic fixtures

A small local fixture should register named callbacks and record:

- initialization attempts;
- successful initialization completions;
- shutdown attempts;
- callback order;
- injected result or exception;
- observed root state and initialized count when relevant.

The fixture must be local to the test executable. Avoid process-wide mutable test state unless a test explicitly verifies process-level behavior.

### 4.3 Keep callbacks observable and bounded

Callbacks used by tests should perform only deterministic in-memory work. Do not introduce sleeps, arbitrary timing assumptions, real device access, filesystem mutation, network calls, UI message loops or dependence on an installed editor.

### 4.4 Assertions must never hide the operation being tested

A test must not rely on a side-effecting expression being evaluated only because assertions happen to be enabled. Prefer an explicit test/check helper that always evaluates its expression and reports a failure with context. If the existing `assert` convention is retained, the test translation unit must explicitly guarantee active assertions in every supported build configuration and must not allow the build system to remove the checks.

A failing check must produce a non-zero process exit code. The executable must not print a success result after any failed check.

### 4.5 No fake production results

A callback fixture is valid for testing orchestration semantics. It is not evidence that a concrete engine, project, scene, renderer, audio or editor subsystem initialized successfully. Such claims require separate integration tests that call the real owner APIs.

## 5. Required unit-test groups

### 5.1 Construction and initial state

Verify:

- a newly constructed root is in `Configuring`;
- the initialized-stage count is zero;
- the startup diagnostic is empty;
- destruction of a never-initialized root is safe;
- an empty registration set follows a documented policy (preferably a successful no-op initialization or an explicitly rejected empty application, but the chosen contract must be stable and tested).

The empty-stage behavior must not be left accidental.

### 5.2 Stage registration validation

Verify each case independently:

- a valid non-empty name and two valid callbacks are accepted;
- an empty name is rejected;
- whitespace-only names are rejected by the mature contract;
- a missing initialization callback is rejected;
- a missing shutdown callback is rejected;
- duplicate names are rejected;
- duplicate detection is deterministic and does not alter the first registration;
- failed registration does not change the number or order of previously registered stages;
- registration is rejected while initialization is executing;
- registration is rejected while the root is running;
- registration is rejected while shutdown is executing;
- registration after a completed shutdown follows the documented restart policy;
- a failed startup does not silently mutate the registered stage definitions.

If name normalization is ever introduced, tests must specify whether comparison is case-sensitive, whether leading/trailing whitespace is normalized, and whether Unicode normalization is relevant. Until then, do not invent normalization semantics in tests.

### 5.3 Successful initialization

Register at least three stages with observable callbacks. Verify:

- callbacks execute exactly once per initialization attempt;
- order equals registration order;
- each later stage observes earlier successful work as complete;
- the root reaches `Running` only after the final callback succeeds;
- the initialized count equals the number of successful stages;
- `Initialize()` returns true;
- the startup diagnostic is cleared at the documented point;
- no shutdown callback runs during successful startup.

The test must check both the callback trace and the final state; one does not substitute for the other.

### 5.4 Dependency-order contract

Registration order is the host-declared topological order of application dependencies. The root does not discover or sort a dependency graph.

Use a small dependency trace to prove that a dependent stage is never initialized before its prerequisite. Include a negative test showing that if a prerequisite stage fails, dependent and subsequent callbacks are never invoked.

Do not test arbitrary level numbers or assume one stage per architecture level. A stage represents a coherent lifecycle boundary, not necessarily a whole level.

### 5.5 Initialization returning false

Inject a false result at:

- the first stage;
- a middle stage;
- the final stage.

For each case verify:

- the failing stage is invoked once;
- later stages are not invoked;
- the failing stage is not counted as initialized;
- earlier successful stages are rolled back in reverse order;
- the final initialized count is zero after rollback;
- `Initialize()` returns false;
- the final state is `Failed`;
- the diagnostic identifies the failing stage and distinguishes a false return from an exception.

The failing callback is responsible for cleaning up any partial work it performed before returning false. The root can only roll back callbacks that completed successfully. A dedicated fixture must verify that the failed stage's own partial-acquisition cleanup is performed by that callback, not falsely attributed to the root.

### 5.6 Initialization exceptions

Inject both:

- a `std::exception` subtype with a known `what()` message;
- a non-standard exception (for example, an integer or a private sentinel type).

Verify:

- no exception escapes `Initialize()` if its public `noexcept` contract remains in force;
- the failure diagnostic identifies the stage;
- standard exception text is retained safely where possible;
- unknown exceptions produce a stable generic diagnostic;
- previously successful stages roll back in reverse order;
- the throwing stage is not counted as initialized;
- later stages are not called;
- the root ends in `Failed` with zero initialized stages.

The test must not assume that an exception thrown by a callback means the callback's partial work was automatically cleaned. The callback owns that cleanup.

### 5.7 Reverse-order rollback

Use a trace with multiple successful stages followed by a failure. Verify the exact reverse sequence and verify that each successfully initialized stage is shut down exactly once.

A test that checks only the final count is insufficient: incorrect teardown order can still produce zero.

### 5.8 Normal shutdown

After a successful startup, verify:

- shutdown callbacks execute in reverse registration order;
- each successfully initialized stage is shut down once;
- the count decreases consistently with teardown;
- the final state is `Stopped`;
- no callback is invoked for a stage that never initialized;
- shutdown is safe when requested again;
- a repeated shutdown does not repeat resource release.

The root's count represents successful stages still awaiting teardown, not total registered stages.

### 5.9 Shutdown callback exceptions

Inject a shutdown exception at the last, middle and first positions of the reverse teardown sequence. Verify:

- the exception does not escape the `noexcept` shutdown boundary;
- teardown continues for every remaining eligible stage;
- the final state and initialized count are consistent;
- no callback is invoked twice by a subsequent shutdown call.

Best-effort cleanup is mandatory. Silent loss of cleanup diagnostics is not a desirable mature contract: tests should be extended when a host-owned diagnostic sink or shutdown report becomes available. Do not invent an observable error API that the production class does not expose.

### 5.10 State transitions and invalid calls

Verify the documented transitions and rejected operations:

- `Configuring → Initializing → Running`;
- `Configuring → Initializing → Failed` after a failed startup and rollback;
- `Running → ShuttingDown → Stopped`;
- `Stopped → Initializing → Running` for a supported restart;
- repeated shutdown in `Configuring` and `Stopped` is harmless;
- calling `Initialize()` while already `Running`, `Initializing` or `ShuttingDown` is rejected;
- no rejected operation invokes a callback or corrupts the count;
- callback-observed states match the documented state at the time the callback runs.

Where a callback attempts a recursive lifecycle operation, verify the chosen policy explicitly. The current architecture prohibits recursive mutation of the same root; do not accidentally turn it into supported reentrancy.

### 5.11 Diagnostic lifecycle

Verify:

- successful initialization clears an earlier startup error at the documented point;
- false-return and exception failures identify the stage;
- diagnostics do not contain secrets supplied by unrelated test fixtures;
- the diagnostic remains stable until the next documented reset/replacement point;
- shutdown does not silently rewrite startup diagnostics unless the API contract explicitly says so.

The current `GetLastError()` surface is a startup summary. Shutdown failure reporting should remain a separate concern unless the public API is deliberately revised.

### 5.12 Restart and recovery

Verify at least these scenarios:

1. successful initialize → shutdown → initialize → shutdown;
2. failed initialize → shutdown/reset → successful initialize;
3. failure on a later attempt after a prior successful session;
4. no duplicate shutdown across sessions;
5. callback counters and stage state are reset by the fixture in a way consistent with the stage's restart contract.

A root restart does not prove that every real subsystem is restartable. The host may reuse the same registered callbacks only when their captured objects and owning services support another lifecycle session. If the composition graph or captured dependencies change, the host should create a new root after the old one is fully stopped.

## 6. Host integration tests — separate ownership

The unit executable must not pretend that synthetic callbacks prove Windows host wiring. The host integration suite should be owned by the Windows editor host and exercise its actual registration and process lifecycle.

At minimum, host integration coverage should verify:

- the host registers the concrete stage callbacks it owns;
- required runtime and service prerequisites are ready before dependent stages start;
- a required stage failure prevents normal editor message-loop entry;
- partial startup is unwound before the host returns;
- normal host exit requests teardown before platform facilities are released;
- windows and message handlers stop using services before those services are destroyed;
- event subscriptions are detached before the event bus is destroyed;
- asynchronous scene loading is cancelled/quiescent before scene/runtime dependencies are released;
- worker threads are stopped/joined before their job/runtime dependencies are destroyed;
- project/document and asset services are closed in dependency-safe order;
- rendering views/resources are released before the graphics device;
- audio/video consumers stop before their owning services;
- the process entry point retains responsibility for platform setup/teardown (including COM apartment setup where applicable).

These tests should use real owner APIs or narrow test seams around the host. They must not add production-only fake success paths.

## 7. Failure-recovery matrix

The suite should maintain explicit failure-injection cases:

| Failure point | Required proof |
|---|---|
| Invalid stage registration | Registration rejected; prior registration set unchanged. |
| First stage returns false | No later stage starts; no earlier rollback is needed. |
| Middle stage returns false | Earlier successful stages roll back in reverse order. |
| Final stage returns false | All earlier successful stages roll back. |
| Standard exception during startup | Exception contained; diagnostic identifies stage; rollback completes. |
| Unknown exception during startup | Exception contained; stable generic diagnostic; rollback completes. |
| Partial acquisition in failing callback | Failing callback releases its own partial resources. |
| Shutdown callback throws | Remaining shutdown callbacks are still attempted. |
| Repeated shutdown | No duplicate cleanup. |
| Retry after failed startup | Only permitted after the documented reset/stop sequence. |
| Restart after normal shutdown | Each supported stage starts and stops once per session. |
| Callback attempts reentrancy | Prohibited operation is rejected or handled according to an explicit tested contract. |
| Allocation failure while recording diagnostics | Must not violate a `noexcept` boundary; see Section 11. |

Failure tests must verify both the externally visible result and the cleanup trace. Catching an exception without proving cleanup is incomplete.

## 8. Concurrency and reentrancy boundary

The production class currently stores mutable state and a stage vector without synchronization. Its callbacks execute synchronously. Therefore the supported contract is externally serialized lifecycle access.

The current test suite must:

- document that limitation;
- avoid claiming thread safety from single-threaded callback tests;
- avoid launching competing `Initialize`, `Shutdown` or `AddStage` calls;
- verify that callback recursion is rejected if a safe rejection contract is implemented;
- ensure host-owned asynchronous work is quiescent before its stage shutdown returns.

If concurrent lifecycle operations become a product requirement, that is a production API change, not a test-only addition. Before writing concurrency tests, define:

- the thread allowed to initiate lifecycle transitions;
- synchronization and memory visibility guarantees;
- behavior when shutdown races initialization;
- cancellation semantics for a currently executing callback;
- whether callbacks may block and for how long;
- callback reentrancy policy;
- destruction behavior while callbacks are executing;
- exception and diagnostic behavior under contention.

Only after those contracts exist should a dedicated concurrency test target be added. Stress tests must use bounded deadlines and deterministic synchronization primitives rather than timing-only sleeps.

## 9. Resource lifetime and ownership assertions

The root orders callbacks; it does not own the resources acquired by those callbacks. Tests must model this distinction.

For each stage fixture, identify:

- the owner of the resource;
- the dependency it uses;
- the point at which the resource becomes visible;
- the cleanup path if initialization fails part-way;
- the shutdown action;
- whether the stage can be restarted.

Use lifetime sentinels or counters to verify that a dependent stage is stopped before its prerequisite is destroyed. Test callback captures whose target object remains alive through registration, startup, rollback and shutdown. Do not capture stack objects that have already expired.

For real host integration, include subscriptions, timers, UI callbacks, workers, scene-load requests, document sessions, renderer resources and platform handles where applicable.

## 10. Build and CTest contract

The owning module's `CMakeLists.txt` defines:

- production static library: `GPlatformEditorApplicationComposition`;
- public alias: `GPlatform::EditorApplicationComposition`;
- test executable: `GPlatformApplicationCompositionRootTests`;
- test source: `tests/ApplicationCompositionRootTests.cpp`;
- CTest registration: `GPlatform.ApplicationCompositionRoot`.

The test executable must be created only when `GPLATFORM_BUILD_TESTS` is enabled and must link the real production target. It must not compile `ApplicationCompositionRoot.cpp` a second time or use a copied test implementation.

Verification should cover:

- test option OFF: no test executable or test registration is added by this module;
- test option ON: exactly one owning executable and one stable CTest entry are registered;
- the executable links `GPlatformEditorApplicationComposition`;
- public includes resolve through the target's public include interface;
- supported MSVC configurations retain active checks;
- warning/conformance options are applied without leaking private flags to consumers;
- Debug and Release configurations use the same behavioral assertions;
- no generated test output is written into the source tree.

Useful commands in a supported Windows/MSVC developer environment (adjust the generator/toolchain to the repository's supported setup):

```powershell
cmake -S . -B build -A x64 -D GPLATFORM_BUILD_TESTS=ON
cmake --build build --config Debug --target GPlatformApplicationCompositionRootTests
ctest --test-dir build -C Debug --output-on-failure -R "^GPlatform\\.ApplicationCompositionRoot$"

cmake --build build --config Release --target GPlatformApplicationCompositionRootTests
ctest --test-dir build -C Release --output-on-failure -R "^GPlatform\\.ApplicationCompositionRoot$"
```

A successful configure is not a successful build. A successful build is not a passing test. A passing unit test is not proof of host integration or runtime readiness.

## 11. `noexcept`, allocation failure and diagnostic safety

The public methods `Initialize()` and `Shutdown()` are declared `noexcept`. This is a strong boundary: no exception may escape them, including exceptions caused by diagnostic construction or memory allocation while handling another exception.

The production implementation must be reviewed for this edge case. For example, assigning or concatenating strings in an exception handler can itself allocate and throw. If that occurs inside a `noexcept` function, the process terminates rather than returning a controlled failure.

The mature design should choose and document one of these approaches:

- use a bounded, allocation-independent failure recording path inside the `noexcept` boundary;
- store a compact error code/stage index and format diagnostic text outside the critical boundary;
- change the public exception contract deliberately (with all callers and tests updated) rather than retaining a misleading `noexcept` declaration.

Do not add a test that claims to prove allocator-failure safety without a real deterministic allocation-failure seam. If a seam is introduced, keep it test-only, narrow, and incapable of changing production semantics.

Shutdown exceptions must remain best-effort and observable when a diagnostic sink/report exists. Diagnostic reporting itself must never prevent cleanup.

## 12. Test organization and growth policy

The current module has one test executable and one test source. It may remain a single executable while the suite is small and fast. As coverage grows, use named test functions and a small local runner, or split targets only when doing so improves ownership and diagnosis.

Potential future separation:

| Test category | Appropriate owner |
|---|---|
| Root state machine, registration, ordering, rollback | ApplicationComposition unit tests |
| Real Windows host callback registration and message-loop gating | WindowsEditorHost integration tests |
| Process entry point and COM hand-off | WindowsEditorHost entry-point integration tests |
| Thread-safety and race behavior (only after supported contract exists) | Dedicated concurrency tests |
| Repeated lifecycle sessions and injected teardown failures | ApplicationComposition failure-recovery tests |

Do not create empty test files or targets to make the directory look comprehensive. Every registered target must contain executable assertions and be wired into CTest.

## 13. Evidence and reporting requirements

For every validation run, record:

- repository commit SHA;
- compiler and version;
- CMake version and generator;
- build configuration (Debug/Release);
- exact configure/build/test commands;
- exit codes;
- relevant test output;
- whether the result is unit, integration, concurrency, stress, failure-recovery or platform evidence.

Report each evidence category separately:

| Evidence | What it proves | What it does not prove |
|---|---|---|
| Source inspection | The test source and contracts can be read and reviewed. | Compilation or execution. |
| CMake inspection | The target and CTest declaration are present. | Successful configure or build. |
| Compilation | The selected translation units compile and link. | Correct runtime behavior. |
| Unit test execution | The tested root behavior passed in that configuration. | Real Windows host wiring. |
| Host integration execution | The tested host path and real adapters behaved as asserted. | Untested subsystems or platforms. |
| Concurrency/stress execution | Only the exercised supported concurrent scenarios. | General thread safety beyond the tested contract. |
| Manual platform validation | The explicitly exercised device/OS path. | Other devices, configurations or platforms. |

Never report a test as passing because its source exists, because CMake registers it, or because a workflow file exists. Do not trigger GitHub Actions after pushing; manual workflow execution remains the repository owner's responsibility.

## 14. Relationship to neighboring files

The test source is governed by, and must remain consistent with:

- `ApplicationComposition/include/GPlatform/Editor/ApplicationCompositionRoot.hpp` — public API and state declarations;
- `ApplicationComposition/src/ApplicationCompositionRoot.cpp` — production lifecycle behavior;
- `ApplicationComposition/CMakeLists.txt` — target and test ownership;
- `ApplicationComposition/README.md` — system-level architecture and integration contract;
- `ApplicationCompositionRoot.hpp.md` — public-header contract;
- `ApplicationCompositionRoot.cpp.README.md` — implementation contract;
- `WindowsEditorHost/CMakeLists.txt` — host integration and production linkage;
- `WindowsEditorHost/src/WindowsEditorHost.cpp` — concrete stage registration and host lifecycle;
- `WindowsEditorHost/tests/Integration/` — process/host integration evidence;
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — cross-level ownership boundaries;
- root `CMakeLists.txt` and repository engineering standards — build/test policy.

Changes to the public state model, callback signatures, exception guarantees, registration policy, restart semantics or shutdown reporting require corresponding updates to this test contract and its executable assertions.

## 15. Current baseline observations — not acceptance criteria

The currently inspected test source is a compact standalone executable using `assert`. It exercises successful three-stage startup and reverse shutdown, a false-return failure with rollback, repeated shutdown, a successful restart, a standard initialization exception, retry after a failed startup, and continuation after a shutdown callback throws.

The current production class is a synchronous callback coordinator. Its implementation catches callback exceptions, rolls back completed stages and suppresses shutdown callback exceptions to continue teardown. The module CMake registers one opt-in executable and one CTest name linked to the production library.

These observations describe the inspected baseline only. They do not reduce the target contract above. In particular, the test source should grow to cover registration validation, state-transition rejection, unknown exceptions, failure at multiple positions, callback-observed state/count, partial-initialization cleanup ownership, diagnostic lifecycle and stronger host integration evidence. Shutdown-error observability and allocation-failure safety require production API/design work before they can be asserted as implemented behavior.

## 16. Definition of done

This test source is ready for a production-quality acceptance review only when:

- every public lifecycle guarantee has at least one deterministic assertion;
- every failure path proves both failure reporting and cleanup order;
- callback and resource ownership are explicit;
- no test depends on undefined concurrency or reentrancy;
- no assertion can be compiled away or skip the operation under test;
- the executable links the real production target;
- CTest registration is correct and opt-in;
- host wiring is tested by the host's own integration suite;
- unimplemented production guarantees are marked as gaps, not simulated by test fixtures;
- build and execution evidence is reported with exact environment and commands.

**Status of this document:** normative target specification. It describes what the test suite and its production contract must guarantee; it is not a claim that every listed test or production capability already exists or has passed.
