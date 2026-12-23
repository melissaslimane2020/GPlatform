# ApplicationCompositionRoot.hpp — Architectural Contract

> **Canonical public header:** `Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/include/GPlatform/Editor/ApplicationCompositionRoot.hpp`  
> **Owning system:** Level 10 — Studio Interface and User Experience / Application Composition  
> **Namespace:** `GPlatform::Editor`  
> **Language baseline:** C++20  
> **Audience:** maintainers of the composition root, Windows editor host, subsystem owners, and integration-test authors.

## 1. Purpose and architectural position

`ApplicationCompositionRoot` is the application-lifecycle coordinator for the GPlatform Studio process. It provides one explicit place to register and execute the ordered lifecycle callbacks that connect independently owned GPlatform systems into one application session.

Its responsibility is deliberately narrow:

- accept a validated, uniquely named set of lifecycle stages;
- preserve the registration order as the declared startup dependency order;
- initialize stages synchronously and report whether the complete sequence became ready;
- roll back successfully initialized stages in strict reverse order after a later stage fails;
- shut down a running or partially initialized application in reverse order;
- expose a small, deterministic lifecycle state and the latest startup diagnostic;
- permit a new session only when the registered stage callbacks support reinitialization.

The root is an **orchestrator**, not a subsystem implementation, dependency-injection framework, service locator, global service registry, plugin host, scheduler, UI framework, or process entry point. It must not become a second owner of systems already assigned to other levels.

The governing design rule is:

> Compose services at the application boundary; keep each service's implementation, state, and lifecycle contract in its authoritative owning system.

## 2. Ownership boundaries and dependency direction

The composition root belongs to Level 10 because it assembles the Studio application. It consumes public contracts supplied by the owning levels; it does not move those implementations into Level 10.

| Level | Authoritative responsibility | What composition may do |
|---|---|---|
| Level 1 — Foundation | Runtime primitives, jobs, events, memory/resources, configuration, logging, diagnostics and tracing | Arrange the lifetime of required foundation services and expose them to later stages. |
| Level 2 — Project, Asset and Content Management | Project lifecycle, asset identity/registry, import, cooking, metadata, dependency resolution and persistence | Connect project/document services to the editor after their prerequisites are ready. |
| Level 3 — 3D World and Scenes | Scene/world state, scene management, transitions, loading and persistence | Initialize scene-facing adapters after the runtime/event/job prerequisites. |
| Level 5 — Rendering and 3D Engine | Rendering backends, graphics-device lifetime, render graph, viewport and presentation | Ensure renderer/device services are ready before windows or viewports use them. |
| Level 6 — Game Runtime and Execution | Core engine runtime, game runtime and execution services | Invoke the owning runtime APIs and respect their startup/shutdown contracts. |
| Level 7 — Audio | Audio engine and workstation services | Connect audio services through their public interfaces without taking ownership of Audio Mixer UI state. |
| Level 8 — Video Editing Studio | Timeline, playback, composition and audio/video synchronization | Connect video-editing services without moving their implementation into the Studio host. |
| Level 9 — Screen Recording | Capture and recording services | Expose recording capabilities through the owning capture API. |
| Level 10 — Studio Interface and User Experience | Application composition, editor windows, workspaces, interaction and presentation integration | Own the composition root and the platform host that supplies concrete callbacks. |
| Level 11 — Control, Commands and Automation | Commands, permissions, scheduling and automation | Connect command capabilities only after their dependencies and authorization boundaries are ready. |

These are ownership boundaries, not a claim that every service is currently registered by the host.

### Non-negotiable rules

1. A subsystem has one authoritative implementation and one owning level.
2. The root depends on stable public APIs, not private headers, copied implementation files, or knowledge of another subsystem's internal data structures.
3. Lower levels must not depend on Level 10 merely to be composed by the application.
4. A host adapter may translate a lifecycle callback into an owning subsystem's API; it must not reimplement that subsystem.
5. UI construction and message dispatch are not the same responsibility as service lifetime.
6. Creator Studio and Audio Mixer remain separate workspaces with separate visual interfaces and mutable UI state. Service-level coordination is permitted only through explicit contracts.
7. Optional subsystems must be represented as explicitly optional capabilities. A missing optional service must not be replaced by a fake, no-op, or success-shaped placeholder.
8. No stage may silently claim readiness when a required dependency is absent or only partially initialized.

## 3. The stage abstraction

A stage is one named lifecycle unit registered with the root. The public header currently expresses it through:

- `InitializeStage`: a synchronous callback returning `bool`;
- `ShutdownStage`: a synchronous teardown callback returning `void`;
- a stable diagnostic name;
- a position in the ordered stage list.

A stage is not necessarily one entire architecture level. It should represent a coherent lifecycle boundary with a clear owner, prerequisites, acquired resources, failure cleanup, and teardown behavior.

### Stage registration requirements

A valid stage must have:

- a non-empty name (the mature contract should reject whitespace-only names as well);
- a name unique within the root's registration set;
- a non-empty initialization callback;
- a non-empty shutdown callback;
- documented prerequisites that are already represented by earlier stages or guaranteed by the host before composition begins;
- a named owner for every resource it acquires;
- a defined partial-initialization cleanup path.

Registration must fail without mutating the existing stage list if any validation fails. A failed registration must not leave a partially registered stage.

The name is a diagnostic identity, not a service locator key. Callbacks must capture only objects whose lifetime is guaranteed to exceed the registration and execution of those callbacks. Prefer explicit references to host-owned objects with a clearly documented lifetime over hidden global lookups.

### Registration freeze

The stage list must be stable while initialization, rollback, or shutdown is executing. A callback must not add, remove, reorder, or replace stages in the same root. Recursive calls into the same root are prohibited unless a future API explicitly defines and tests such behavior.

After a completed shutdown, the host may prepare another session only if the retained stage definitions and all captured dependencies remain valid. If the application needs a different composition graph, it should construct a new root after the previous session is fully stopped rather than mutate a live graph.

## 4. Dependency order is the startup order

Registration order is the declared topological order of the application-level dependency graph.

If stage B uses a service initialized by stage A, A must be registered before B. The root does not discover dependencies, reorder stages, or infer a graph from names.

A typical conceptual ordering is:

1. process/platform prerequisites supplied by the entry point;
2. foundation/runtime services required by the application;
3. project and asset services;
4. world and scene services;
5. rendering and presentation services;
6. editor document/workspace services;
7. optional authoring, capture, automation, and auxiliary integrations;
8. window/message-loop entry after all required application stages report ready.

This is an architectural example, not a mandate to create one stage for every bullet. The real order must be derived from actual public dependencies and lifecycle requirements. Avoid empty stages and artificial stage proliferation.

For each proposed stage, maintain a dependency record:

| Field | Required question |
|---|---|
| Owner | Which level/system owns the implementation? |
| Prerequisites | Which earlier stages or host prerequisites must be ready? |
| Acquisitions | Which resources, subscriptions, workers, handles or documents are created? |
| Publication | At what point may later stages access the service? |
| Failure | How is partial work undone before returning failure? |
| Shutdown | What must stop or detach before dependencies are destroyed? |
| Restart | Can the stage initialize again after its shutdown? |
| Evidence | Which tests prove the lifecycle behavior? |

## 5. Initialization contract

`Initialize()` is a synchronous, all-required-stages startup operation.

For every stage, the expected sequence is:

1. Verify that the root is in a state from which initialization is permitted.
2. Enter the initializing state and clear the prior startup diagnostic according to the documented error-retention policy.
3. Invoke the stage callback in registration order.
4. Treat `true` as success only when the stage is fully ready and all resources it promises are valid.
5. Count a stage as initialized only after its callback has returned success.
6. On `false` or an exception, record a safe diagnostic identifying the stage and failure category.
7. Roll back every earlier stage that completed successfully, in reverse order.
8. Enter the failed state and return failure; the host must not enter the normal message loop.

### Partial initialization belongs to the failing stage

The root cannot safely infer which resources a callback acquired before returning `false` or throwing. Therefore the callback itself must clean up all work performed by that failed attempt before it returns or propagates an exception to the root's boundary.

The root's initialized-stage count represents only callbacks that completed successfully. It must never include a failing stage merely because its callback began.

An initialization callback should:

- validate prerequisites before acquiring resources;
- acquire resources in a locally reversible order;
- publish handles or service access only after the stage is ready;
- return `false` for an expected initialization failure;
- avoid leaking exceptions through the composition boundary;
- clean up partial resources on every failure path;
- leave its owned objects in a documented state from which retry is either safe or explicitly rejected.

### Failure semantics

A failed stage stops startup immediately. Later stages are not invoked. Previously successful stages are rolled back in reverse order. A failed startup is not a running application, even if some earlier services had started temporarily.

The host must surface the failure to the user/operator through the application's diagnostic facilities and terminate or recover the startup attempt. It must not proceed to show a partially functional Studio as though initialization had succeeded.

## 6. Shutdown and rollback contract

Shutdown is the reverse of successful initialization.

If stages A, B and C initialize successfully, teardown must be C, B, A. This is required because dependent services must stop before the services they use.

Shutdown must be:

- reverse-ordered;
- safe to request more than once;
- best-effort across independent stages;
- bounded, with explicit cancellation/join policies for asynchronous work;
- safe against exceptions at the callback boundary;
- observable when a cleanup callback fails.

A failure in one shutdown callback must not prevent attempts to shut down earlier stages. The root must update its internal initialized-stage bookkeeping consistently so a callback is not accidentally invoked twice by a later shutdown request.

### Shutdown errors must not disappear

The current public surface exposes `GetLastError()` for startup diagnostics, while the current implementation suppresses exceptions thrown by shutdown callbacks so unwinding can continue. The mature contract should preserve best-effort cleanup while making teardown failures observable through a host-owned diagnostic sink or a deliberately extended result/report API.

Do not overload the startup error string with ambiguous mixed startup/shutdown history. Do not allow logging failure to interrupt teardown. Diagnostics must be safe, bounded, and must not disclose credentials, tokens, or sensitive project content.

### Host shutdown sequence

Before destroying a dependency, the host must ensure that all consumers have stopped using it. In particular:

- close or detach windows whose message handlers access services being destroyed;
- stop timers and recurring UI callbacks;
- cancel asynchronous scene loads and wait for their completion/quiescence according to the owning API;
- stop and join workers before releasing their job/runtime dependencies;
- unsubscribe event handlers before destroying the event bus;
- close project/document sessions before clearing their asset dependencies;
- release renderer/view resources before destroying the graphics device;
- stop audio/video playback and capture consumers before shutting down their owning engines;
- tear down platform facilities only after application services no longer use them.

The root orders callbacks; the stage owners and host must implement the actual resource quiescence.

## 7. Lifecycle state machine

The public state model is intentionally small:

| State | Meaning | Permitted operation |
|---|---|---|
| `Configuring` | Stage registration is being prepared; no stage is running. | Register valid stages; begin initialization. |
| `Initializing` | Startup callbacks are executing. | No external mutation or recursive lifecycle operation. |
| `Running` | Every required registered stage completed initialization. | Normal application operation; request shutdown. |
| `ShuttingDown` | Reverse-order teardown is executing. | No external mutation or recursive lifecycle operation. |
| `Stopped` | No successfully initialized stages remain. | Request idempotent shutdown; prepare/restart only under the documented session policy. |
| `Failed` | Startup failed and rollback was initiated/completed. | Inspect the startup diagnostic; complete/reset the failed session before retrying. |

Expected transitions:

```text
Configuring --Initialize succeeds--> Initializing --> Running
Configuring --Initialize fails-----> Initializing --> rollback --> Failed
Running ---------------------------> ShuttingDown --> Stopped
Failed ----------------------------> cleanup/reset --> Stopped
Stopped --new session allowed-----> Initializing --> Running or Failed
```

The implementation must reject invalid transitions rather than silently reinterpret them as success. In particular, a second `Initialize()` while already initializing or running must fail without invoking callbacks again.

The public getters expose an observation of the root's state. They do not themselves synchronize access or make the root thread-safe.

## 8. Threading and reentrancy model

The intended contract is **externally serialized lifecycle control**.

Unless the API is deliberately redesigned with synchronization and callback-execution semantics, the following operations must be called from one controlling thread or under host-owned serialization:

- `AddStage`;
- `Initialize`;
- `Shutdown`;
- `GetState`;
- `GetInitializedStageCount`;
- `GetLastError`.

The current class stores a vector, a state value, a count and a string without synchronization. It must not be described as thread-safe. Concurrent calls can race and invalidate observations.

Callbacks may start or stop work through the owning subsystem's own thread-safe APIs, but this does not make the composition root itself safe for concurrent lifecycle calls.

Callbacks must not call back into the same root to mutate or recursively advance its lifecycle. If multi-threaded lifecycle control ever becomes a real requirement, first specify:

- the controlling-thread or locking model;
- callback execution and lock ownership;
- reentrancy behavior;
- cancellation semantics;
- what happens when shutdown races with initialization;
- getter consistency guarantees;
- destruction behavior;
- deadlock avoidance and lock ordering.

Then implement and test that contract. Merely adding a mutex around the vector is not sufficient, and holding a root lock while invoking arbitrary callbacks can deadlock or cause reentrancy problems.

## 9. Exceptions, noexcept boundaries and memory safety

The public declarations currently mark `Initialize()` and `Shutdown()` as `noexcept`. This is a strong boundary contract: no exception may escape either operation.

Implementation requirements:

- contain exceptions thrown by user-supplied callbacks;
- avoid allowing diagnostic-string allocation or formatting failures to escape a `noexcept` function;
- keep rollback operational even if one shutdown callback throws;
- avoid invoking callbacks after their captured dependencies have been destroyed;
- ensure every state/count transition remains valid after an exception;
- never convert an exception into a success result;
- avoid retaining references to temporary strings or objects in stage records.

A `noexcept` declaration does not automatically make an implementation exception-safe. For example, constructing or assigning an error string may itself allocate and throw. The implementation must use a failure-safe diagnostic strategy or otherwise prove that all operations inside the boundary cannot escape.

The root should not own subsystem objects simply because it stores their callbacks. Callback captures do not transfer ownership unless that transfer is explicit in the API. The host remains responsible for object lifetime and destruction order.

## 10. Restart and session semantics

Restart is not equivalent to calling `Initialize()` repeatedly on arbitrary objects.

A new session is permitted only if:

- the previous session reached a fully stopped state;
- every successful stage completed its shutdown contract;
- no worker, subscription, window, timer or callback from the old session can access destroyed state;
- each stage's captured dependencies remain valid;
- each stage can reconstruct its resources from the stopped state;
- failed initialization attempts left the stage in a retry-safe state;
- session-specific identifiers and diagnostics are reset or correlated correctly.

If any stage is not restartable, the composition policy must reject restart or construct a fresh root and fresh stage objects. Do not advertise restartability merely because the root's state enum allows a later initialization attempt.

## 11. Error reporting and observability

Every stage name must be stable, human-readable and safe to expose in diagnostics. Startup and shutdown diagnostics should capture, where available:

- stage name and owning subsystem;
- operation: initialize, rollback or shutdown;
- outcome and failure category;
- safe error detail;
- elapsed duration measured by the host/diagnostics layer;
- application/session correlation identifier;
- whether cleanup completed or left a known degraded condition.

The root's `GetLastError()` is a concise immediate startup failure summary. It is not a durable log, crash report, telemetry pipeline, or substitute for the owning subsystem's diagnostics.

Do not add a second logging framework to this module. Use the existing diagnostics/logging owner through a narrow host-provided interface when richer reporting is needed. Diagnostic collection must never prevent the remaining cleanup callbacks from executing.

## 12. Public API contract

The header should remain a small, self-contained, platform-neutral C++ interface. Its current public concepts are:

| API | Required semantic contract |
|---|---|
| `InitializeStage` | Synchronous callback; returns true only when the stage is fully ready. |
| `ShutdownStage` | Synchronous callback; releases everything successfully acquired by that stage. |
| `State` | Explicit lifecycle state; invalid transitions are rejected. |
| `AddStage(name, initialize, shutdown)` | Validates and registers one uniquely named stage only while registration is permitted. |
| `Initialize()` | Runs the stable stage list in order; contains callback failures and rolls back successful predecessors. |
| `Shutdown()` | Attempts reverse-order teardown and is idempotent. |
| `GetState()` | Returns the current state under the documented external-serialization rule. |
| `GetInitializedStageCount()` | Returns the number of successfully initialized stages not yet shut down. |
| `GetLastError()` | Returns the most recent startup diagnostic according to the documented lifetime policy. |

The class is non-copyable because duplicating a callback list and lifecycle counter would create ambiguous responsibility for the same external resources. Move semantics should remain disabled unless ownership transfer and the validity of every captured callback are explicitly defined.

### API evolution discipline

Do not turn this header into a generic framework. Add a new public type or method only when a concrete host integration or test requirement cannot be expressed safely by the existing contract.

Potential future additions such as structured shutdown reports, explicit stage descriptors, cancellation tokens, lifecycle observers, or asynchronous startup must each have a concrete owner, error model, lifetime model, compatibility plan and tests before becoming public API.

Do not add Win32 types, COM setup, HWND ownership, renderer-specific types, audio/video types, or subsystem-private headers to this platform-neutral public header.

## 13. Windows host integration

The Windows editor host is the platform-specific composition site. It owns concrete service instances and registers callbacks that invoke the owning systems' real APIs.

The current inspected host source registers four named stages:

1. **Level 6 Core Engine Runtime** — initializes and shuts down the core engine runtime.
2. **Level 6 Game Runtime** — initializes and shuts down the game runtime.
3. **Level 3 Scene Services** — binds scene services to the runtime event/job facilities, connects engine events, creates the asynchronous scene loader and creates the initial scene; its shutdown cancels pending scene work and closes the scene services.
4. **Level 10 Editor Document Services** — currently uses a successful initialization callback; its shutdown destroys the timeline session, resets the asset pipeline, clears the asset registry and closes the project.

The fourth callback's current successful initialization does not prove that every project, asset, document, editor window, rendering, audio, video, capture or automation service has a separately owned and verified lifecycle stage. Split stages only when the split makes dependency order, failure isolation, ownership or teardown materially clearer.

The host must call `Initialize()` before entering the normal message loop and must call `Shutdown()` before destroying any dependency used by registered callbacks. If registration or initialization fails, it must report the failure and avoid entering a partially initialized normal application loop.

The process entry point remains responsible for process/platform concerns such as COM apartment setup and teardown. The composition root must not initialize COM or own the process entry point.

## 14. Build, target and packaging contract

The owning module is:

```text
Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/
```

The production target contract is:

| Property | Contract |
|---|---|
| CMake target | `GPlatformEditorApplicationComposition` |
| Alias | `GPlatform::EditorApplicationComposition` |
| Target type | Static library |
| Implementation source | `src/ApplicationCompositionRoot.cpp` |
| Public include root | `include` |
| Public include | `GPlatform/Editor/ApplicationCompositionRoot.hpp` |
| Language | C++20 |
| Platform dependency | None; keep the library platform-neutral |

The Windows host CMake directory adds the ApplicationComposition module and links the production target into the Studio executable. The root build reaches it through the owning Windows host; do not register a second independent copy of the same module in the root build graph.

The target should expose only the public include interface and explicit dependencies. Do not use directory-wide include paths or global compiler flags to conceal missing target dependencies.

If an install/export package is introduced later, it must provide a real install include interface, exported target, package configuration and consumer-side package test. Do not claim package/install support merely because the build-interface include directory works.

## 15. Verification contract

The test source is owned by ApplicationComposition and must link the real production target. Test registration remains gated by `GPLATFORM_BUILD_TESTS`.

### Unit tests

At minimum, verify:

- valid stage registration;
- empty/whitespace-only names, duplicate names and empty callbacks are rejected;
- failed registration leaves the stage list unchanged;
- initialization follows registration order;
- successful stages are counted exactly once;
- a failing stage is not counted as initialized;
- the failing stage cleans up its own partial initialization;
- later stages do not run after an earlier failure;
- prior successful stages roll back in exact reverse order;
- standard and unknown exceptions are contained;
- invalid lifecycle transitions do not invoke callbacks;
- repeated shutdown is harmless;
- shutdown continues after a callback throws;
- shutdown bookkeeping remains correct after callback exceptions;
- startup diagnostics identify the failing stage without exposing secrets;
- retry after failure follows the documented reset policy;
- restart works only for stages whose callbacks genuinely support it;
- diagnostic allocation/failure paths cannot terminate a `noexcept` operation.

### Host integration tests

The host-level suite should verify real integration, not just the root in isolation:

- concrete host callbacks invoke their owning subsystem APIs;
- dependency ordering matches actual service dependencies;
- failed registration prevents application startup;
- a failed stage prevents the normal message loop from starting;
- partial startup is unwound before the host returns;
- normal exit shuts down services before platform teardown;
- windows, subscriptions, timers and workers do not outlive the services they use;
- project/document and asset services close in a safe order;
- asynchronous scene work is cancelled and quiescent before its dependencies are released;
- the host links the production composition target.

### Concurrency and recovery tests

The current contract is externally serialized, so tests must verify that the host obeys that contract. Do not label the root thread-safe unless a concurrent API contract is implemented and race-tested.

Failure injection should cover failed subsystem initialization, thrown callbacks, partial acquisition cleanup, shutdown exceptions, repeated shutdown, retry after failure, restart, and shutdown with asynchronous work pending. If concurrent lifecycle control is later supported, add tests for contention, callback reentrancy, cancellation, shutdown/initialization races and destruction races.

### Evidence rules

A test file existing or a CTest entry being registered is not proof that the test passed. Record the exact command, toolchain, configuration, exit status and relevant output for every executed test. Keep source inspection, compilation, unit execution, host integration, Windows runtime validation and package validation as separate evidence categories.

## 16. Security and privacy

The composition root is a trust boundary between independently owned services. It must not weaken the security contracts of those services.

- Do not log credentials, tokens, private keys, secret configuration values or sensitive project data.
- Do not pass privileged capabilities to stages that do not need them.
- Ensure optional plugin or external-service callbacks cannot bypass owning-system authorization.
- Validate that callbacks and captured objects remain valid for the complete stage lifetime.
- Avoid exposing internal filesystem paths or user content in public error messages.
- Ensure failure diagnostics do not convert sensitive subsystem exceptions into unfiltered user-visible strings.
- Do not execute arbitrary commands or load plugins from this class.

## 17. Explicit non-goals

This header and its implementation must not own or implement:

- engine/game runtime internals;
- project, asset, import, cooking or persistence logic;
- scene/world state, scene loading algorithms or scene persistence;
- rendering devices, GPU resources, render graphs or frame scheduling;
- audio engine or Audio Mixer UI;
- video timeline, composition, encoding or Creator Studio UI;
- screen capture implementation;
- theme storage, theme editing or widget styling;
- command parsing, permissions, scheduling or automation;
- plugin discovery, loading, sandboxing or trust policy;
- process entry, COM initialization or Windows message dispatch;
- generic dependency injection or a global service locator.

These capabilities remain in their authoritative systems and are connected through narrow public contracts.

## 18. Current source observations and limits

This section records the baseline that was inspected for this document. It is not a claim that the target architecture is already fully implemented.

The inspected public header currently defines a non-copyable class with synchronous boolean initialization callbacks, void shutdown callbacks, six lifecycle states, a stage vector, an initialized-stage counter and a startup error string.

The inspected implementation currently:

- rejects registration outside the configuring/stopped states;
- rejects empty names, duplicate names and empty callbacks;
- initializes stages in registration order;
- catches callback exceptions during initialization;
- rolls back previously successful stages in reverse order;
- catches and suppresses shutdown callback exceptions so remaining callbacks can run;
- permits another initialization after a completed shutdown;
- does not provide internal synchronization;
- does not provide structured shutdown-failure reporting;
- does not make the root own or destroy the concrete subsystem objects captured by callbacks.

The inspected unit-test source covers successful ordering, reverse shutdown, rollback after a false return, exception containment, restart and continuation after a shutdown callback throws. These are source-level observations only; no build or test execution is implied by this document.

The inspected host source registers the four stages listed in Section 13. Its actual composition must continue to be audited as services are added or split. The existence of a callback or stage name does not prove that every product capability is initialized or operational.

The header's `noexcept` lifecycle methods require particular care: exception containment must include diagnostic construction and bookkeeping, not only the callback invocation. A string allocation failure inside a `noexcept` method must not terminate the process. This is an implementation-hardening requirement, not a claim that the current code has already solved it.

## 19. Acceptance criteria for changes to this header

A change is acceptable only when all applicable criteria are met:

- [ ] The class remains the single application lifecycle coordinator for this composition boundary.
- [ ] No subsystem implementation or duplicate source of truth is introduced.
- [ ] Public declarations remain platform-neutral and self-contained.
- [ ] Registration validation is deterministic and does not partially mutate the stage list on failure.
- [ ] Startup order is a valid topological ordering of real dependencies.
- [ ] A stage returning failure cleans up its own partial work.
- [ ] Successfully initialized stages roll back in exact reverse order.
- [ ] Shutdown attempts all eligible callbacks and reports cleanup failures through an explicit safe channel.
- [ ] `noexcept` methods cannot terminate due to diagnostic formatting/allocation failures.
- [ ] Thread-safety and reentrancy guarantees are explicit and match the implementation.
- [ ] Captured object lifetimes outlive every callback invocation.
- [ ] Restart is supported only when every participating stage is actually restartable.
- [ ] Host integration invokes the real owning subsystem APIs.
- [ ] Unit and host integration tests are registered with the correct owner and actually executed before results are reported.
- [ ] CMake target ownership and dependency direction remain correct.
- [ ] Creator Studio and Audio Mixer remain separate workspaces.
- [ ] Documentation distinguishes current behavior, required behavior and unverified capabilities.

---

**Canonical header:** `include/GPlatform/Editor/ApplicationCompositionRoot.hpp`  
**Owning module:** `Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition`  
**Canonical production target:** `GPlatform::EditorApplicationComposition`  
**Architecture principle:** the root coordinates lifecycle; subsystem owners retain implementation, state and resource authority.
