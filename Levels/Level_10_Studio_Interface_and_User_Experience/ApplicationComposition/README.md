# Application Composition — Level 10 Studio

> Architectural contract for `Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition`.

## 1. Mission

Application Composition is the application-level composition root for the GPlatform Studio process. Its responsibility is to assemble already-owned systems into one coherent application lifecycle.

It defines:

- deterministic startup ordering;
- explicit ownership boundaries between levels;
- initialization failure propagation;
- reverse-order rollback of successfully initialized stages;
- orderly, best-effort shutdown;
- repeatable application-session initialization where supported;
- a single place where the host wires concrete services together.

It is an orchestration boundary, not another engine, project manager, scene manager, renderer, audio engine, asset registry, UI framework, or plugin runtime.

The goal is to make the Studio executable a composition of independently owned systems rather than a monolithic implementation with duplicated subsystem logic.

## 2. Architectural ownership

The composition root coordinates systems; it must not absorb their implementation or become their source of truth.

| Owner | Responsibility supplied to the Studio |
|---|---|
| Level 1 — Foundation | Runtime primitives and shared infrastructure such as jobs, events, memory/resources, configuration, diagnostics and tracing. |
| Level 2 — Project, Asset and Content Management | Project lifecycle, asset identity and registry, import/cooking, metadata, dependency resolution and project persistence. |
| Level 3 — 3D World and Scenes | Scene/world state, scene transitions, asynchronous loading and world services. |
| Level 5 — Rendering and 3D Engine | Rendering backends, device lifetime, render graph, viewport and presentation services. |
| Level 6 — Game Runtime and Execution | Core engine runtime, game runtime, execution and runtime-facing services. |
| Level 7 — Audio | Audio engine and audio workstation services. |
| Level 8 — Video Editing Studio | Timeline, playback, composition and audio/video synchronization services. |
| Level 9 — Screen Recording | Capture and recording services exposed to Studio workflows. |
| Level 10 — Studio Interface and User Experience | Application composition, editor windows, interaction, workspace and presentation integration. |
| Level 11 — Control, Commands and Automation | Commands, permission checks, scheduling and automation exposed to the Studio. |

The table describes architectural ownership and intended integration boundaries. It does not assert that every listed service is currently registered by the Windows host.

### Non-negotiable boundaries

1. A system is implemented and maintained in its owning level.
2. The composition root depends on public contracts, not private implementation details or copied source files.
3. Lower-level services must not depend back on Level 10 merely to be composed.
4. A host adapter may translate application lifecycle into an owning system's API; it must not reimplement that system.
5. UI presentation and application service lifetime are related but separate concerns.
6. Creator Studio and Audio Mixer remain separate workspaces. Composition may connect their services through explicit contracts, but must not merge their visual interfaces or mutable UI state.
7. Optional capabilities must remain optional; absence or failure must be reported explicitly rather than hidden behind a fake service.

## 3. Composition model

The Windows host is the platform-specific assembly point. It owns concrete instances and adapters and registers lifecycle callbacks with `ApplicationCompositionRoot`.

The composition root owns only the ordered list of named lifecycle stages and the execution state of that list.

A stage consists of:

- a stable, non-empty diagnostic name;
- an initialization callback;
- a shutdown callback;
- documented dependencies on earlier stages;
- a clearly defined owner for every resource it acquires.

A stage must not be registered twice under the same name. Both callbacks must be valid. Registration is permitted only while the root is in a configuration state or after a completed shutdown, according to the public API contract.

### Dependency ordering

If stage B uses a service created by stage A, A must be registered and initialized before B. Registration order is therefore a topological ordering of the application-level dependency graph.

Do not rely on incidental global construction order, static initialization side effects, or the order in which unrelated CMake directories happen to be configured.

### Stage initialization contract

An initialization callback:

1. validates its required inputs and prerequisite services;
2. acquires and initializes only the resources owned by that stage;
3. publishes the service to later stages only after successful initialization;
4. returns `true` only when the stage is ready for use;
5. returns `false` on a recoverable initialization failure;
6. does not allow an exception to cross a `noexcept` composition boundary;
7. cleans up its own partial work before returning failure.

The root counts a stage as initialized only after its callback returns `true`. Consequently, the failing stage is responsible for its own partial initialization cleanup; root rollback covers only earlier stages that completed successfully.

### Rollback and shutdown contract

- Successfully initialized stages are shut down in strict reverse registration order.
- Every eligible shutdown callback is attempted even if an earlier callback throws.
- Shutdown callbacks should be idempotent, bounded, and best-effort.
- Shutdown must release resources in the reverse order of acquisition.
- A shutdown failure must not prevent cleanup of independent earlier stages.
- The host must not destroy an object while another registered service or worker can still access it.
- Asynchronous workers, callbacks, subscriptions and windows must be stopped or detached before their dependencies are destroyed.
- Repeated shutdown calls must not repeat completed teardown.
- Restart is valid only when every stage can reinitialize from the post-shutdown state; otherwise restart must be rejected and documented.

## 4. Intended application lifecycle

The intended lifecycle is:

```text
Process entry
  └─ platform setup (for example, COM apartment setup)
      └─ Windows editor host
          ├─ construct owner-controlled service objects
          ├─ register composition stages
          ├─ initialize stages in dependency order
          ├─ create and run the Studio UI/message loop
          ├─ close windows and stop user-facing activity
          └─ shut down stages in reverse dependency order
      └─ platform teardown
Process exit
```

Platform setup belongs to the platform entry point. Application service composition belongs to this module. Window creation, message dispatch and widget behavior belong to the Windows host and editor UI modules.

### Current Windows host stage sequence

The current host implementation registers these four stages:

1. **Level 6 Core Engine Runtime** — initializes the core engine runtime and shuts it down through its owning API.
2. **Level 6 Game Runtime** — initializes and shuts down the game runtime.
3. **Level 3 Scene Services** — binds the scene manager to the engine event bus, creates the asynchronous scene loader, connects engine events and creates the initial scene.
4. **Level 10 Editor Document Services** — currently has a successful initialization callback; its shutdown callback destroys the timeline session, resets the asset pipeline, clears the asset registry and closes the project.

The current shutdown order is the reverse of this list. Project and asset services are currently represented in the editor-document cleanup stage; the table above does not imply they have already been split into separately registered lifecycle stages.

When the host grows, stages should be split only when doing so makes ownership, dependency order, failure isolation or teardown materially clearer. Do not create empty stages merely to make the sequence look comprehensive.

## 5. Public C++ interface

The public interface is:

```text
include/GPlatform/Editor/ApplicationCompositionRoot.hpp
```

Namespace:

```cpp
GPlatform::Editor
```

The root exposes the following contract:

| API | Contract |
|---|---|
| `AddStage(name, initialize, shutdown)` | Registers one uniquely named lifecycle stage when registration is allowed. |
| `Initialize()` | Runs stages in registration order; returns false on failure and rolls back previously completed stages. |
| `Shutdown()` | Performs reverse-order teardown and is safe to call repeatedly. |
| `GetState()` | Reports the lifecycle state. |
| `GetInitializedStageCount()` | Reports the number of successfully initialized stages still owned by the root. |
| `GetLastError()` | Exposes the most recent initialization failure diagnostic. |

The state model is:

- `Configuring`
- `Initializing`
- `Running`
- `ShuttingDown`
- `Stopped`
- `Failed`

The public class is non-copyable. Its callbacks are synchronous. The current implementation is not a thread-safe lifecycle coordinator: registration, initialization, state inspection and shutdown must be externally serialized by the host. Callbacks must not recursively mutate the same root.

The API must remain small and deterministic. Do not add a generic dependency-injection container, service locator, global mutable registry, hidden background thread, or UI-specific policy to this class.

## 6. CMake target contract

The module's `CMakeLists.txt` is the build-system ownership boundary for this component.

### Production target

| Property | Required contract |
|---|---|
| Target | `GPlatformEditorApplicationComposition` |
| Type | Static library |
| Alias | `GPlatform::EditorApplicationComposition` |
| Implementation | `src/ApplicationCompositionRoot.cpp` |
| Public include root | `include` |
| Language requirement | C++20 |
| Public header | `GPlatform/Editor/ApplicationCompositionRoot.hpp` |

The include directory is exposed through a build-interface include path. Consumers should include the public header by its installed-style include name and link the target or its alias rather than adding this module's source directory or compiling its implementation themselves.

The library should remain platform-neutral. It should not include Win32 headers, link Windows UI libraries, initialize COM, create windows, or depend on the Windows editor host. Platform-specific wiring belongs in the host target.

### Test target

When `GPLATFORM_BUILD_TESTS` is enabled, the module defines:

- executable: `GPlatformApplicationCompositionRootTests`;
- source: `tests/ApplicationCompositionRootTests.cpp`;
- link dependency: `GPlatformEditorApplicationComposition`;
- CTest name: `GPlatform.ApplicationCompositionRoot`.

The test target must remain opt-in under the repository-wide test switch. A normal production configuration must not silently build test executables. The test must link the real production library rather than compiling a duplicate implementation.

MSVC warning and conformance options should be applied consistently to the production target and test executable. Any future compiler-specific options must be guarded by compiler identification and must not leak into consumers through private implementation flags.

### Build graph integration

The owning host CMake directory includes this module with `add_subdirectory(../ApplicationComposition)` and links `GPlatformEditorApplicationComposition` into the `GPlatform` editor executable.

The root project reaches the host through the Level 10 Windows editor host directory. Do not add a second independent root-level inclusion of this module unless the build graph is deliberately redesigned; duplicate inclusion can cause target redefinition and ownership ambiguity.

### Build-system requirements for a mature module

The long-term CMake contract should additionally ensure:

- public headers are enumerated and installed as part of a deliberate package/export policy;
- the alias target remains the canonical consumer-facing name;
- target dependencies are explicit and minimal;
- build and install include interfaces are both correct when an install/export package is introduced;
- Debug and Release configurations behave consistently;
- test registration is deterministic and uniquely named;
- no generated files are written into the source tree;
- no dependency on the Windows host is introduced into the reusable static library;
- no global compiler flags or directory-wide include paths are used to conceal missing target dependencies.

Do not claim installation/export support until install rules, exported targets, package configuration and consumer-side package tests actually exist.

## 7. Required verification

The module's tests are expected to exercise observable lifecycle behavior, not merely compile the public header.

### Unit tests

At minimum, verify:

- successful registration and initialization;
- initialization order equals registration order;
- shutdown order is the exact reverse;
- a failed stage is not counted as initialized;
- a failed stage's own partial work is cleaned up by its callback;
- earlier successful stages are rolled back after a later failure;
- standard and unknown exceptions are contained at the lifecycle boundary;
- duplicate, empty and invalid stage registration is rejected;
- invalid state transitions are rejected;
- repeated shutdown is harmless;
- a completed session can be initialized again when the callbacks support restart;
- a throwing shutdown callback does not prevent remaining shutdown callbacks;
- error text identifies the failing stage without leaking secrets.

### Integration tests

The host-level suite should verify the real wiring:

- the host registers concrete owner callbacks;
- required prerequisites are available before dependent stages start;
- a startup failure prevents the message loop from running;
- partial startup is unwound before the host returns;
- normal process exit shuts down services before platform teardown;
- windows, subscriptions, timers and workers do not outlive the services they use;
- the process entry point remains responsible for its platform setup/teardown;
- the editor host links the production composition target, not a test-only substitute.

### Concurrency and failure recovery

If lifecycle operations are ever allowed from multiple threads, the API must first define and test synchronization, callback reentrancy, cancellation and destruction semantics. Until then, callers must serialize lifecycle operations.

Failure-injection coverage should include allocation or callback failures where practical, failed subsystem initialization, cleanup exceptions, repeated shutdown, restart after failure, and shutdown while asynchronous work is pending. Do not claim concurrency safety merely because callbacks can launch asynchronous work.

### Test evidence

A test is considered verified only when it has actually been built and run in a declared toolchain/configuration and its result is recorded. The existence of a CTest registration or test source file is not evidence that the test passed.

## 8. Diagnostics and observability

Every stage must have a stable diagnostic name. Startup and shutdown diagnostics should record:

- stage name;
- operation (initialize, rollback or shutdown);
- success/failure;
- elapsed duration where measured;
- failure category and safe diagnostic detail;
- application/session correlation identifier where available.

Diagnostics must not expose credentials, secrets, private project contents or sensitive file paths unnecessarily. Logging failure must not prevent teardown.

The composition root's last-error string is a useful immediate failure summary, not a replacement for structured application diagnostics or a durable crash report.

## 9. Resource and callback lifetime rules

- The host owns concrete service objects unless ownership is explicitly transferred.
- A callback must not capture references to objects whose lifetime ends before the callback is removed or the root is destroyed.
- A service must stop its workers and detach callbacks before its dependencies shut down.
- Event subscriptions must be unsubscribed before the event bus is destroyed.
- Asynchronous scene loading must be cancelled and joined or otherwise proven quiescent before scene/runtime dependencies are released.
- UI windows must close before services used by their message handlers are destroyed.
- Shutdown must not wait indefinitely for an unbounded external operation.
- A stage must not silently swallow a failure that leaves a resource live and reachable.

The root cannot enforce these resource rules by itself; they are obligations of stage owners and the host integration.

## 10. Explicit non-goals

This module does not own:

- project creation, loading, saving or recovery;
- asset import, registry, cooking or path resolution;
- scene/world implementation or persistence;
- engine/game runtime implementation;
- rendering devices, graphics resources or frame scheduling;
- audio playback, mixing or audio editor UI;
- Creator Studio capture or video editing UI;
- theme storage or widget styling;
- command permissions or automation execution;
- plugin discovery, loading or sandboxing;
- process entry-point responsibilities or COM apartment management.

Those systems remain in their authoritative owners and are composed through narrow public APIs.

## 11. Evolution criteria

A change to this module is justified when it improves at least one of:

- lifecycle correctness;
- explicit dependency ordering;
- failure isolation and recovery;
- resource lifetime safety;
- host integration clarity;
- testability of the real composition behavior;
- diagnostics needed to identify startup/shutdown failures.

Before adding a new stage, identify its owner, prerequisites, resources, partial-failure cleanup, shutdown behavior and test evidence. If these cannot be stated precisely, the stage is not ready to be integrated.

Before adding a new CMake dependency, establish why the composition library itself needs it. If only the Windows host needs it, link it to the host instead.

## 12. Current implementation versus target contract

This document defines the intended architectural contract. It is not a claim that every future requirement above is already implemented.

The currently inspected source establishes a small synchronous composition root, a static C++20 library, one opt-in CTest executable and four concrete host stages. The current unit-test source covers successful ordering, reverse shutdown, rollback, exception handling, restart and continuation after a shutdown callback throws.

The current module does not, by itself, establish thread safety, asynchronous lifecycle orchestration, install/export packaging, full host integration coverage, or proof that every Studio subsystem is composed. Those capabilities require implementation and executable verification before they can be reported as complete.

## 13. Change checklist

For every change to this module, review:

- [ ] Ownership remains in the correct level.
- [ ] Public headers remain minimal and platform-neutral.
- [ ] Dependencies are explicit and one-directional.
- [ ] Stage order is a valid dependency order.
- [ ] Every stage defines partial-failure cleanup.
- [ ] Shutdown is reverse-ordered and continues after individual failures.
- [ ] Callback and worker lifetimes are safe.
- [ ] Restart behavior is defined and tested.
- [ ] Tests link the production target and are gated by `GPLATFORM_BUILD_TESTS`.
- [ ] CTest names are unique and results are actually executed before being reported.
- [ ] No source-tree generated artifacts or hidden global build flags are introduced.
- [ ] Documentation distinguishes implemented behavior from future requirements.

---

**Canonical module path:** `Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition`  
**Canonical build file:** `Levels/Level_10_Studio_Interface_and_User_Experience/ApplicationComposition/CMakeLists.txt`  
**Canonical public target:** `GPlatform::EditorApplicationComposition`
