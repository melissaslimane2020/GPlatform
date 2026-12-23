# ApplicationCompositionRoot.cpp — Architectural Contract

> **Canonical implementation:** `Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/src/ApplicationCompositionRoot.cpp`  
> **Public contract:** `../include/GPlatform/Editor/ApplicationCompositionRoot.hpp`  
> **Owning system:** Level 10 — Studio Interface and User Experience / Application Composition  
> **Namespace:** `GPlatform::Editor`  
> **Language baseline:** C++20  
> **Document type:** Normative target-state contract for the implementation, its host integration, and its verification.

## 1. Purpose

`ApplicationCompositionRoot.cpp` is the implementation of the application-level lifecycle coordinator for the GPlatform Studio process. It executes a host-supplied, ordered collection of lifecycle stages and maintains the state of that composition session.

Its job is to make application startup and shutdown deterministic:

1. accept valid stage registrations before a session starts;
2. initialize required stages in declared dependency order;
3. count a stage only after its initialization callback has completed successfully;
4. stop startup at the first failed or throwing stage;
5. unwind previously completed stages in strict reverse order;
6. shut down all successfully initialized stages in reverse order, even when an individual shutdown callback fails;
7. expose a truthful lifecycle state and useful failure diagnostics;
8. permit another session only when the registered stage callbacks and their captured dependencies support reinitialization.

The implementation is deliberately small in architectural scope but critical in responsibility. It is the single application composition mechanism, not the implementation of the systems it composes.

**Core rule:** the composition root controls *when* owner-provided lifecycle operations run. The owning subsystem controls *what* those operations do, which resources they own, and how those resources are made safe.

## 2. Ownership and dependency boundaries

The composition root is owned by Level 10. It consumes public contracts from the authoritative owners:

| Owner | Authoritative responsibility | Composition-root responsibility |
|---|---|---|
| Level 1 — Foundation | Runtime primitives, jobs, events, memory/resources, configuration, diagnostics and tracing | Ensure required foundation services are ready before their consumers. |
| Level 2 — Project, Asset and Content Management | Project lifecycle, asset identity/registry, import, cooking, metadata, dependency resolution and persistence | Sequence project/document services after their prerequisites. |
| Level 3 — 3D World and Scenes | World/scene state, scene management, transitions, loading and persistence | Sequence scene-facing services after runtime and event prerequisites. |
| Level 5 — Rendering and 3D Engine | Graphics devices, rendering backends, render graph, viewport and presentation | Ensure rendering services are ready before consumers use them. |
| Level 6 — Game Runtime and Execution | Engine runtime, game runtime, sessions and execution services | Invoke the owning runtime APIs in their required lifecycle order. |
| Level 7 — Audio | Audio engine, mixing, routing and workstation services | Connect audio services without owning audio-domain behavior or Audio Mixer UI state. |
| Level 8 — Video Editing Studio | Timeline, playback, composition and audio/video synchronization | Sequence video-editing services without implementing them. |
| Level 9 — Screen Recording | Capture and recording services | Sequence capture services through their public owner APIs. |
| Level 10 — Studio Interface and User Experience | Application composition, editor windows, workspaces and interaction | Own this coordinator and the host that registers its concrete callbacks. |
| Level 11 — Control, Commands and Automation | Commands, permissions, scheduling and automation | Connect capabilities only after their prerequisites and authorization boundaries are ready. |

These are ownership boundaries, not a claim that every capability is currently registered by the Windows host.

### Mandatory boundaries

- Each subsystem has one authoritative implementation, state model, public contract and lifecycle owner.
- The composition root must not include private implementation headers, copy subsystem source, or maintain shadow representations of domain data.
- Lower levels must not depend on Level 10 merely to be composed by the application.
- A host adapter may translate a lifecycle callback into an owning subsystem's API; it must not reimplement the subsystem.
- The root must not create windows, run a message loop, initialize COM, create a graphics device, load a project, create a scene, start audio, capture a screen, or execute commands directly.
- Creator Studio and Audio Mixer remain separate workspaces with separate visual interfaces and mutable UI state. Service-level coordination is permitted only through explicit owner-defined contracts.
- Optional capabilities must be explicitly optional. Missing optional services must never be disguised by no-op or success-shaped substitutes.
- A successful stage means its documented postconditions are true, not merely that an object was allocated or a callback was invoked.

## 3. Stage model

A stage is a named lifecycle unit registered by the host. The public API represents a stage using:

- a stable diagnostic name;
- an initialization callback returning `bool`;
- a shutdown callback returning `void`;
- its position in the registration sequence.

A stage is not automatically equivalent to an architecture level. It should represent one coherent lifecycle boundary with a clear owner, prerequisites, acquisitions, failure cleanup, shutdown behavior and restart policy.

### 3.1 Registration invariants

A registration is valid only when:

1. the root is in `Configuring` or a documented post-shutdown registration state;
2. the name is non-empty (the mature validation policy should reject whitespace-only names);
3. no previously registered stage has the same name;
4. both callbacks are callable;
5. the stage's prerequisites are already guaranteed by host setup or earlier stages;
6. the stage has a named owner for every resource it acquires;
7. the callback's capture lifetime is guaranteed for every permitted initialize/shutdown cycle.

A rejected registration must leave the stage list unchanged. Registration must not partially append a stage or mutate an existing one.

The name is a diagnostic identity, not a service locator key. The root must not resolve dependencies by looking up names, infer dependencies from naming conventions, or use a hidden global registry.

The stage list is frozen while initialization, rollback or shutdown is in progress. A callback must not add, remove, reorder or replace stages, nor recursively advance the same root's lifecycle.

### 3.2 Callback lifetime

Callbacks may capture references or pointers only to host-owned objects whose lifetime exceeds every invocation of those callbacks. The host must destroy the root or permanently retire its callbacks before destroying captured objects.

Prefer explicit host-owned objects and clearly documented lifetime relationships. Avoid implicit global access where it obscures ownership. The root does not extend the lifetime of captured objects and cannot detect dangling captures.

## 4. Dependency order

Registration order is the declared topological order of the application-level dependency graph.

If stage B requires a service created by stage A, A must be registered and successfully initialized before B. The root executes the list as supplied; it does not discover, validate or reorder an arbitrary dependency graph.

For each stage, the host and owner should be able to state:

| Contract field | Required definition |
|---|---|
| Owner | The system/level that owns the implementation and state. |
| Prerequisites | Earlier stages or platform prerequisites that must be ready. |
| Acquisitions | Resources, subscriptions, workers, handles and sessions created. |
| Readiness | Observable conditions that make the callback's success result truthful. |
| Publication | When later stages may use the initialized service. |
| Failure cleanup | How all partial work is undone before failure is returned/thrown. |
| Shutdown | What must stop, detach, close or be joined before dependencies disappear. |
| Restart | Whether the same objects and callbacks can safely initialize again. |
| Evidence | Tests proving success, failure and lifetime behavior. |

Do not create one empty stage per architecture level merely to make a sequence look complete. Split a stage only when doing so materially improves ownership clarity, dependency ordering, failure isolation, teardown safety or testability.

### 4.1 Current documented host sequence

The ApplicationComposition module's architectural overview describes the Windows host sequence as:

1. Level 6 Core Engine Runtime;
2. Level 6 Game Runtime;
3. Level 3 Scene Services;
4. Level 10 Editor Document Services.

Shutdown is the reverse sequence. Project and asset cleanup is described as part of the editor-document stage; that description does not establish that those services are already separate composition stages.

This sequence is a documented host integration contract, not a universal fixed list embedded in this source file. Any change must be derived from real public dependencies and reflected in the host's tests and documentation.

## 5. Initialization contract

`Initialize()` is a synchronous operation that attempts to bring every required registered stage to readiness.

### 5.1 Preconditions and state transition

- Initialization is accepted only from a state explicitly permitted by the public state contract.
- A second call while already initializing or running must fail without invoking any callback.
- Before callbacks begin, the root enters `Initializing`, resets the successful-stage count for the new attempt, and establishes a clean diagnostic context.
- The root must not report `Running` until every required stage has returned success.

### 5.2 Per-stage algorithm

For each registered stage, in registration order:

1. Invoke its initialization callback exactly once for this attempt.
2. Treat `true` as success only if all stage readiness postconditions hold.
3. Increment the initialized-stage count only after the callback returns `true`.
4. On `false`, record a diagnostic identifying the stage and the failure category.
5. On a standard exception, contain it at the composition boundary and record safe diagnostic detail.
6. On a non-standard exception, contain it and record an unknown-exception diagnostic.
7. On any failure, do not invoke later stages.
8. Roll back all earlier stages that completed successfully, in reverse order.
9. Enter `Failed` and return failure.

The root must never count a stage merely because its callback started. The count represents completed initialization callbacks that still require shutdown.

### 5.3 Partial initialization belongs to the failing stage

The root cannot know which resources a callback acquired before it returned `false` or threw. Therefore the failing stage is responsible for undoing every resource acquired by that attempt before it returns failure or allows an exception to reach the root.

A correct initialization callback:

- validates inputs and prerequisites before acquiring resources;
- acquires resources in a locally reversible order;
- does not publish partially initialized services to later stages;
- releases partial resources on every failure path;
- returns `true` only when its promised service is ready;
- leaves its owner-controlled objects in a documented retryable or terminal state.

Rollback by the root covers only earlier stages whose callbacks returned success. It is not a substitute for local failure cleanup inside the callback that failed.

### 5.4 Host behavior after startup failure

If required composition fails, the host must not enter the normal Studio message loop or present the application as fully operational. It must report the startup failure through a safe diagnostic path, complete rollback, and return a failure result or enter an explicitly designed recovery flow.

A partially initialized application must never be represented as `Running`.

## 6. Rollback and shutdown contract

Shutdown is the reverse of successful initialization.

If A, B and C initialize successfully, teardown order is C, B, A. A dependent must stop before the dependency it uses is destroyed.

### 6.1 Rollback

Rollback is used after a later initialization stage fails. It must:

- visit only stages counted as successfully initialized;
- decrement/update bookkeeping consistently for each attempted shutdown;
- invoke shutdown callbacks in strict reverse order;
- continue after a callback throws;
- contain every exception at the `noexcept` boundary;
- leave no successfully initialized stage counted after rollback completes.

The failing stage is not included in the root's rollback count; it must already have cleaned up its own partial work.

### 6.2 Normal shutdown

Normal shutdown must:

- be safe to request repeatedly;
- transition through `ShuttingDown` only when there is work to unwind;
- attempt every eligible shutdown callback even if one fails;
- avoid invoking a completed callback a second time on a later shutdown request;
- finish in the documented stopped state once all callbacks have been attempted;
- preserve an honest diagnostic record of cleanup failures through the host's diagnostics contract.

A shutdown callback should be idempotent, bounded, best-effort and safe when the owning service has already entered a degraded state. It must not wait indefinitely for external work.

### 6.3 Teardown failure observability

Continuing teardown is more important than propagating an exception from an individual shutdown callback. However, swallowing the exception without any record is not sufficient for a production application.

The mature system must expose shutdown failures through a host-owned diagnostic sink or a deliberately extended lifecycle report. Do not ambiguously mix startup and shutdown failures in one string without identifying the operation. Logging/diagnostic failure must never abort remaining teardown.

The current public API exposes a last-error string and does not define a structured shutdown report. Any extension must preserve the small orchestration role and update the header, tests and callers together.

## 7. State machine

The public state vocabulary is:

| State | Meaning |
|---|---|
| `Configuring` | Stage registration is being prepared; no stage is active. |
| `Initializing` | Startup callbacks are executing. |
| `Running` | All required registered stages completed successfully. |
| `ShuttingDown` | Reverse-order teardown is executing. |
| `Stopped` | No successfully initialized stages remain. |
| `Failed` | Startup failed and rollback was performed or is being completed according to the synchronous contract. |

Expected transitions:

```text
Configuring -> Initializing -> Running
                         \-> rollback -> Failed
Running -> ShuttingDown -> Stopped
Failed -> Stopped (explicit cleanup/reset policy)
Stopped -> Initializing -> Running or Failed (only when restart is supported)
```

Invalid transitions must be rejected, not silently treated as success. State and initialized-count getters are observations; they do not synchronize concurrent access or imply thread safety.

### 7.1 Restart policy

Restart is not automatically guaranteed by retaining the vector of callbacks. Every stage must be able to reinitialize, every captured dependency must remain alive, and every shutdown callback must restore its owner to a valid pre-initialization state.

The host must document whether a failed session can be retried, whether a stopped session can be restarted, and whether a new composition root is required for a changed service graph. If any stage is not restartable, the root/host must reject restart rather than attempt a partially valid session.

A fresh composition graph should normally use a fresh root after the prior root is fully stopped and its captured objects have been retired.

## 8. Threading and reentrancy

The root's contract is externally serialized lifecycle control.

Unless the public API is deliberately redesigned and tested, these operations must be called by one controlling thread or under host-owned serialization:

- `AddStage`;
- `Initialize`;
- `Shutdown`;
- `GetState`;
- `GetInitializedStageCount`;
- `GetLastError`.

The root's vector, state, count and diagnostic string are ordinary in-process data. They are not made thread-safe by callbacks launching work on other threads.

Callbacks may use the owning subsystem's concurrency APIs, but lifecycle mutation of the root remains serialized. Callbacks must not recursively call lifecycle methods on the same root.

If concurrent lifecycle operations ever become a requirement, define before implementation:

- controlling-thread and synchronization semantics;
- whether callbacks execute under or outside internal locks;
- behavior when shutdown races initialization;
- cancellation and callback quiescence;
- reentrancy rules;
- getter consistency;
- destruction while callbacks are active;
- deadlock avoidance and lock ordering.

A mutex around the stage vector alone is not a complete concurrency design. Holding a root lock while arbitrary callbacks execute can also introduce deadlocks and reentrancy hazards.

## 9. Exceptions, noexcept and diagnostic safety

The public lifecycle methods are declared `noexcept`. No callback exception may escape them.

The implementation must contain standard and non-standard callback exceptions and must preserve valid state/count invariants on every path. It must also account for exceptions raised while constructing or appending diagnostic strings: allocating memory to report an exception inside a `noexcept` method can itself fail and terminate the process.

Therefore the error-reporting path must have a non-throwing fallback. Suitable designs include a bounded/preallocated diagnostic buffer, a safe best-effort assignment wrapped in its own catch-all with a constant fallback state, or a non-throwing host diagnostic interface. The exact design must remain consistent with the public API and avoid adding unrelated logging infrastructure to the root.

Do not include credentials, access tokens, private project contents or unnecessary sensitive paths in diagnostics. Error messages should identify the stage and operation, classify the failure, and preserve safe detail where available.

The root must not catch an exception and then continue as though the failed stage succeeded.

## 10. Resource lifetime and asynchronous work

The root orders lifecycle callbacks; it does not itself prove that asynchronous work has stopped.

Before a stage returns from shutdown, its owner must establish that no worker, callback, subscription, timer, window handler or queued operation can access resources that are about to be destroyed.

The host and stage owners must ensure, as applicable:

- windows close or detach before services used by their handlers are destroyed;
- timers and recurring UI callbacks stop;
- scene-load requests are cancelled and reach the owning API's quiescent state;
- workers are stopped and joined, or otherwise proven unable to access dependencies;
- event subscriptions are removed before the event bus is destroyed;
- project/document sessions close before asset services are cleared;
- viewport/render resources are released before the graphics device;
- audio/video playback and capture consumers stop before their owner engines;
- command/automation work is cancelled or drained according to its contract;
- platform facilities remain alive until all application services stop using them.

Shutdown ordering must reflect actual acquisition and dependency order. A stage must not return from shutdown while it leaves a live resource reachable through a callback or worker.

## 11. Diagnostics and observability

Every stage must have a stable, human-readable diagnostic name. The application should be able to determine:

- which stage was being initialized or shut down;
- which operation was performed;
- whether it succeeded, failed or was skipped;
- the failure category and safe detail;
- elapsed time where measured by the host;
- the application/session correlation identifier where available.

The root's last-error value is an immediate lifecycle summary, not a replacement for structured application logging, tracing, telemetry policy or crash reporting.

Do not make the root depend on the full logging subsystem merely to report its own failure. The host can translate the root's result into the authoritative diagnostics system after the lifecycle call returns.

## 12. Public API and implementation discipline

The public interface is:

`include/GPlatform/Editor/ApplicationCompositionRoot.hpp`

The implementation must preserve the narrow API contract:

| API | Required behavior |
|---|---|
| `AddStage(name, initialize, shutdown)` | Validate and register one unique stage only in an allowed configuration state. |
| `Initialize()` | Execute in order; count only completed stages; stop on first failure; reverse-roll back prior successes. |
| `Shutdown()` | Attempt reverse-order teardown; continue after callback exceptions; remain repeat-safe. |
| `GetState()` | Return the current lifecycle state without implying synchronization. |
| `GetInitializedStageCount()` | Return the number of successfully initialized stages still awaiting teardown. |
| `GetLastError()` | Return the latest safe lifecycle diagnostic according to the documented retention policy. |

The source should contain only the implementation and small private helpers required for these semantics. It should not accumulate:

- a generic dependency-injection container;
- a service locator or global service registry;
- a plugin discovery/loading framework;
- a scheduler or thread pool;
- a second engine/runtime state machine;
- project, asset, scene, renderer, audio, video or recording implementation;
- Win32 window creation, message dispatch or COM setup;
- UI policy, workspace state or editor document models.

Any API change must be made in the public header, implementation, header contract, module README, host integration and tests as one coherent change.

## 13. Host and process-entry integration

The Windows host is the platform-specific assembly point. It owns concrete service instances and registers callbacks against the composition root. It also owns window creation, message dispatch and editor-specific interaction.

The process entry point owns platform setup/teardown such as COM apartment initialization. The composition root must not absorb those responsibilities.

The intended high-level flow is:

```text
Windows process entry
  -> platform setup
  -> Windows editor host
       -> prepare host-owned service objects
       -> register lifecycle stages
       -> initialize composition root
       -> if startup fails: report and return without entering message loop
       -> create/run Studio UI and message loop
       -> close/detach UI consumers
       -> shut down composition root in reverse dependency order
  -> platform teardown
  -> process exit
```

The root must not create or destroy the host's windows and must not own the message loop. The host must not independently duplicate the root's lifecycle order in a second hidden startup/shutdown path.

## 14. Build-system contract

The owning CMake module is:

`Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/CMakeLists.txt`

The production library contract is:

- target: `GPlatformEditorApplicationComposition`;
- alias: `GPlatform::EditorApplicationComposition`;
- type: static library;
- implementation source: `src/ApplicationCompositionRoot.cpp`;
- public include root: `include`;
- language baseline: C++20.

The library must remain platform-neutral. It must not link Win32 UI libraries, initialize COM, depend on the Windows host, or acquire platform-specific process responsibilities.

The opt-in test contract is:

- option gate: `GPLATFORM_BUILD_TESTS`;
- executable: `GPlatformApplicationCompositionRootTests`;
- source: `tests/ApplicationCompositionRootTests.cpp`;
- CTest name: `GPlatform.ApplicationCompositionRoot`;
- tests link the real production library, not a duplicate source implementation.

The Windows host includes the module once and links its production target. Do not add a second independent inclusion or compile the source directly into the executable.

A mature package/export policy should explicitly install the public header and export the target with correct build/install include interfaces. Do not claim package installation or consumer-side export support until those rules and their tests exist.

## 15. Required verification

Test source presence and CTest registration are not evidence that tests were built or passed. Verification claims must name the actual toolchain, configuration, command and result.

### 15.1 Unit tests

The owning unit suite must verify:

- valid registration;
- empty, whitespace-only, duplicate names and empty callbacks are rejected;
- rejected registration leaves the list unchanged;
- registration is rejected during forbidden lifecycle states;
- initialization follows registration order;
- shutdown and rollback are strict reverse order;
- a stage is counted only after returning success;
- a failed stage is not counted and later stages are not invoked;
- the failing stage cleans its own partial work;
- prior successful stages are rolled back after a later failure;
- standard and unknown exceptions are contained;
- diagnostic fallback remains safe if formatting/allocation fails where injectable;
- shutdown continues after one or more shutdown callbacks throw;
- cleanup failures are observable through the declared diagnostic contract;
- repeated shutdown does not invoke completed callbacks again;
- invalid state transitions do not invoke callbacks;
- retry/restart behavior matches the documented policy;
- callback reentrancy is rejected or otherwise follows a specifically tested contract.

### 15.2 Host integration tests

Host-level integration tests must verify:

- the production host registers real owner callbacks;
- prerequisites are ready before dependent callbacks execute;
- failed startup prevents the message loop from running;
- partial startup is unwound before the host returns;
- normal exit closes UI consumers before service teardown;
- workers, subscriptions, timers and callbacks do not outlive dependencies;
- process/platform setup and teardown remain in the entry point;
- the host links the production composition target;
- the documented stage sequence matches the real registration order.

### 15.3 Failure recovery and lifetime tests

Inject failures at each stage boundary and verify:

- the failing stage cleans up partial acquisitions;
- all earlier successful stages are shut down in reverse order;
- cleanup continues after shutdown exceptions;
- no later stage is initialized after failure;
- repeated shutdown is safe;
- retry after failure is permitted only when every stage supports it;
- shutdown with pending asynchronous work reaches a safe quiescent state;
- captured host objects outlive all callback invocations.

### 15.4 Concurrency tests

The current contract is externally serialized. Do not label the root thread-safe or claim concurrent lifecycle support.

If a future design introduces concurrent lifecycle control, add tests for simultaneous initialize/shutdown, registration races, state observation, callback reentrancy, cancellation, destruction and deadlock behavior before advertising that capability.

### 15.5 Evidence standard

A test is verified only after it has actually been built and run in a declared environment. A source file, assertion, CMake target, CI definition or documentation statement alone does not prove a passing test.

## 16. Security and privacy

The composition root is not an authorization system. It must preserve the security boundaries of its owners and host:

- never treat UI visibility as authorization;
- never bypass owner-level permission checks;
- do not place secrets in stage names, captures or diagnostics;
- avoid logging private project data or sensitive file paths;
- do not load untrusted plugins or content from this module;
- ensure failure messages do not expose credentials or internal sensitive data;
- ensure shutdown does not skip security-sensitive cleanup because another callback failed.

Authorization and policy decisions remain with the owning services and Level 11 command/permission infrastructure.

## 17. Performance and determinism

Startup and shutdown are synchronous by contract. The root should perform only bounded orchestration work: iterate stages, invoke callbacks, update bookkeeping and record safe diagnostics.

It must not perform expensive subsystem work itself, poll background tasks in a busy loop, wait on unbounded operations, or execute UI rendering.

Stage callbacks may have different durations; the host/diagnostics layer may measure and report them. Any asynchronous initialization design requires a deliberate API evolution with cancellation, progress, timeout, completion and rollback semantics. It must not be smuggled into the existing synchronous callback contract.

For a fixed registration list and deterministic callbacks, invocation order and rollback order must be deterministic.

## 18. Change and review criteria

A change to this source is justified only when it improves one or more of:

- lifecycle correctness;
- explicit ordering and dependency safety;
- failure isolation and rollback correctness;
- teardown reliability and resource lifetime safety;
- diagnostic truthfulness;
- restart correctness;
- testability of real composition behavior.

Before adding or changing a stage contract, reviewers must identify its owner, prerequisites, resources, publication point, partial-failure cleanup, shutdown semantics, restart policy and evidence.

Before adding a dependency to the library, explain why the composition coordinator itself needs it. If only the Windows host needs that dependency, it belongs on the host target.

Reviewers must also verify that public ownership has not moved, no duplicate service implementation was introduced, and Creator Studio/Audio Mixer workspace separation remains intact.

## 19. Definition of done

This implementation is architecturally complete only when all of the following are true:

1. The public header and implementation describe the same lifecycle semantics.
2. Registration validation is complete and non-mutating on failure.
3. Dependency order is explicit and matches real host wiring.
4. Startup counts only completed stages and stops on the first failure.
5. The failing stage cleans its own partial work.
6. Rollback and shutdown are reverse-ordered and continue after callback exceptions.
7. Shutdown failures remain observable without interrupting teardown.
8. The `noexcept` error path cannot terminate due to an uncaught diagnostic-allocation failure.
9. Threading and reentrancy restrictions are explicit and enforced by the host contract.
10. Callback captures and all asynchronous consumers obey lifetime rules.
11. Restart is allowed only when all stages and captured dependencies are restart-safe.
12. The host does not enter the message loop after required startup failure.
13. Platform setup/teardown remains outside the root.
14. Cross-level implementations remain in their authoritative owners.
15. Unit, host integration and failure-recovery tests exercise observable behavior.
16. Build/test results are reported only when actually executed and recorded.

## 20. Final architectural statement

`ApplicationCompositionRoot.cpp` is the deterministic lifecycle boundary between the Windows Studio host and independently owned GPlatform systems. Its quality is measured not by how many services it directly knows about, but by whether it composes those services in a correct order, contains failures, unwinds resources safely, preserves ownership boundaries and gives the host truthful evidence of application readiness.

It must remain a small, predictable coordinator whose callbacks invoke real owner APIs. The root orchestrates the application; it does not become the application’s second engine.
