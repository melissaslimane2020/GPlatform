# WindowsEditorHost.cpp — Native Host Architecture and Implementation Contract

> **Document type:** normative architecture, ownership, lifecycle, reliability, and verification specification for `src/WindowsEditorHost.cpp`.
>
> **Status semantics:** this document defines the required engineering target. It is not evidence that every behavior below is currently implemented, integrated, built, or tested. Each implementation claim requires source inspection and executable evidence from a supported Windows/MSVC environment.

## 1. Mission and architectural position

`WindowsEditorHost.cpp` is the Windows-native application-host boundary for the Level 10 GPlatform Studio executable. It connects the operating system's GUI model to the application composition root and to independently owned Studio modules.

Its job is to make the application run as one coherent Windows desktop process while preserving strict ownership boundaries. It is responsible for:

- creating and owning the main native host window and any genuinely host-owned native shell windows;
- registering and unregistering the window classes it owns;
- translating the Windows message queue into host-level input, lifecycle, and command events;
- dispatching authorized application commands to their owning services or presentation modules;
- coordinating the visible host shell with the application lifecycle;
- managing the lifetime of host-owned callbacks, timers, subscriptions, windows, and asynchronous work;
- reporting startup, runtime, and shutdown failures without hiding them or abandoning cleanup;
- returning a truthful process result to the process entry point.

It is **not** the implementation home for the project system, asset registry, scene/world model, renderer, runtime, audio engine, timeline engine, video composition, screen capture, theme engine, command authorization engine, or editor widget framework. It must consume those systems through their public owner contracts.

The host is an integration boundary, not an unlimited container for every feature that happens to be reachable from a menu.

## 2. Ownership and dependency direction

The host belongs to Level 10:

```text
Levels/
  Level_10_Studio_Interface_and_User_Experience/
    WindowsEditorHost/
      include/GPlatform/Editor/WindowsEditorHost.hpp
      src/WinMain.cpp
      src/WindowsEditorHost.cpp
```

The process entry point, native host, application composition, presentation modules, and domain systems are distinct owners.

| Concern | Authoritative owner | Host contract |
|---|---|---|
| Process entry, COM apartment setup/teardown | `src/WinMain.cpp` | Is invoked after platform setup; does not repeat process initialization |
| Native main-window lifecycle and Windows message pump | WindowsEditorHost | Owns only its native shell resources and dispatch |
| Ordered application service initialization and reverse shutdown | `ApplicationComposition` | Registers concrete stage callbacks and obeys its lifecycle result |
| Project identity, project documents, recovery and export | Level 2 owners | Requests operations and presents outcomes; does not implement persistence |
| Asset identity, registry, import, cooking and resolution | Level 2 owners | Routes user intent to owning services |
| Scene/world state, scene loading and transitions | Level 3 owners | Coordinates through scene APIs and asynchronous loader contracts |
| Rendering devices, render graph and viewport | Level 5 owners | Hosts or coordinates viewport presentation through public interfaces |
| Core and game runtime | Level 6 owners | Coordinates runtime lifecycle; does not duplicate execution |
| Audio engine, mixer, audio preview and device lifecycle | Level 7 owners | Opens the separate Audio Editor and invokes audio-facing contracts |
| Timeline, video editing, playback and composition | Level 8 owners | Opens/coordinates video workflows through their public modules |
| Screen capture and recording | Level 9 owners | Opens Creator Studio; does not implement capture or recording |
| Studio windows, widget presentation and application composition | Level 10 owners | Hosts and coordinates independent presentation modules |
| Commands, permissions, automation and scheduling | Level 11 owners | Sends requests through authorized command interfaces |

Dependencies flow from the host toward public interfaces owned by the relevant levels. Lower levels must not include this host implementation or depend on Level 10 to perform their domain work. Do not bypass an owning target by including private headers, compiling foreign implementation files, or reaching into another module's internal state.

### 2.1 Workspace isolation

Creator Studio and Audio Editor / Audio Mixer are separate workspaces with independent visual composition, state, and lifecycles.

The host may open both and may coordinate explicitly approved service-level hand-offs. It must not:

- merge their visual interfaces into one workspace;
- share mutable editor state accidentally;
- make closing one workspace implicitly close or corrupt the other;
- make the video editor own audio-engine behavior;
- make the audio editor own video timeline or capture behavior;
- bypass Level 7 or Level 8/9 service contracts.

A shared process or linked executable is not permission to merge workspace ownership.

## 3. Boundary with the public host API

The public declaration remains:

```cpp
namespace GPlatform::Editor
{
    int RunWindowsEditorHost(HINSTANCE instance, int showCommand);
}
```

The declaration is owned by `include/GPlatform/Editor/WindowsEditorHost.hpp`. The implementation in this file must preserve its namespace, symbol, parameter order, and documented return semantics unless a deliberate API migration is approved.

- `instance` is the exact process instance supplied by the Windows GUI entry point. Use it for instance-scoped window registration and creation.
- `showCommand` is the operating-system show-state value. Forward it unchanged to the main-window display operation.
- The returned integer is the actual host outcome. It must not be replaced by unconditional success.
- The host is called on the GUI thread and owns the message loop for that thread.
- A host session is single-instance unless concurrency/reentrancy is explicitly designed and tested.

The host must not expose its window procedure, menu handles, command IDs, private state, or message-loop internals through the public header.

## 4. Required internal design

The implementation should be organized around explicit, narrowly scoped internal components. These may be private classes or private helper units; they do not need to become public APIs merely to make the file look modular.

### 4.1 Host session context

A single host-session context should own the mutable state for one editor session. It should contain or reference:

- the process instance and main-window handle;
- registered window-class ownership;
- host window handles and child-window relationships;
- menu/accelerator resources;
- command routing and input translation adapters;
- references to application services whose lifetime is governed by composition;
- owned subscriptions, observers, timers, and callback registrations;
- pending asynchronous request identifiers and cancellation state;
- a shutdown state and the final host result.

Prefer explicit ownership and dependency injection over file-scope mutable globals. A session context must not outlive the application services it references. It must not be copied. Its construction and teardown order must be visible and deterministic.

Every HWND stored by the host must have a documented owner, creation point, destruction point, and validity rule. Do not treat a non-null HWND as proof that the underlying window still exists; use a deliberate validity/ownership strategy and handle destruction notifications.

### 4.2 Window-class and native-resource ownership

Each class registration must have one owner and one matching unregister path. Track whether this session actually registered a class; do not unregister a class owned by another component merely because registration reported that the class already exists.

Use RAII wrappers or equivalent scoped ownership for resources such as:

- window-class background brushes and other GDI objects;
- menus and popup menus;
- accelerator tables;
- icon, cursor, bitmap, and device-context resources created by the host;
- COM-allocated shell objects and buffers;
- temporary native handles returned by dialogs or shell APIs.

Every failure path must release only resources already acquired, exactly once. A failed window creation must not leak a registered class, brush, menu, or partially created child tree. Do not rely on process termination to clean up ordinary host-owned resources.

### 4.3 Window creation and dispatch

Window creation should be an explicit sequence:

1. validate the host session and required composition state;
2. acquire/register the host's window-class resources;
3. create menus and other required shell resources;
4. create the main window and establish its per-window session association;
5. create/attach the required Level 10 presentation modules;
6. establish theme, DPI, layout, and input integration;
7. show and update the main window using the original `showCommand`;
8. enter the message pump only after required startup stages have succeeded.

Use a reliable per-window association mechanism (for example, `WM_NCCREATE` plus `GWLP_USERDATA`) when a window procedure needs access to a host/session object. Validate that association before dispatching messages. Avoid hidden dependence on unrelated global singleton state.

The window procedure should be a thin dispatcher. It should:

- handle only messages owned by the host shell;
- delegate widget/control behavior to the owning UI module;
- delegate domain actions to their owning services;
- route commands through a single command-routing boundary;
- avoid embedding project, scene, timeline, export, media, or audio business logic;
- avoid performing long-running I/O, blocking waits, or unbounded work on the UI thread;
- preserve default Windows processing for messages the host does not own.

Split independently testable windows and feature workflows into their owning Level 10 modules. A large switch statement is not a substitute for clear ownership.

### 4.4 Command routing

Menus, accelerators, toolbar actions, keyboard shortcuts, and child-window notifications should converge on one deliberate command-routing policy.

For every command, define:

- a stable command identity owned by the command system or the appropriate module;
- the source/input gesture;
- its required capabilities and prerequisites;
- its owning service or presentation module;
- its execution context and UI-thread requirements;
- its enabled/disabled and checked state;
- cancellation and duplicate-invocation behavior;
- success, rejection, cancellation, and failure reporting.

The host must not infer command success from dispatching `WM_COMMAND`. A command is successful only when its owning operation reports success. A missing optional capability must produce an explicit unavailable/disabled state, not a fake implementation or silent no-op.

Authorization and policy belong to Level 11 where applicable. Do not make menu visibility the security boundary. Revalidate required state at execution time because the active project, scene, selection, workspace, or runtime mode may have changed after a menu was built.

Avoid reusing numeric command IDs across unrelated owners without a defined namespace or routing table. Prevent duplicate dispatch when both a child window and the main window can observe the same notification.

### 4.5 Input and message translation

The host translates OS input; it does not become the authoritative editor input model.

- Preserve correct focus and keyboard routing between the main window and child controls.
- Do not steal text-editing shortcuts from edit controls.
- Keep editor shortcuts distinct from timeline-specific and workspace-specific shortcuts.
- Respect active workspace, modal dialogs, capture state, and runtime/game mode.
- Translate mouse coordinates using the correct source and destination client spaces.
- Handle capture loss, focus loss, activation changes, and queued input during teardown.
- Keep input state consistent when the application is deactivated or the system suspends/resumes.
- Avoid dispatching the same physical input both through a host adapter and a child control path.

Keyboard accelerators should be represented and tested explicitly rather than accumulated as scattered key checks in the message loop.

## 5. Application composition and service lifecycle

The host is the platform-specific assembly point. It may create concrete service objects and register their callbacks with `ApplicationCompositionRoot`, but the composition root owns the ordered lifecycle execution and the authoritative initialization state.

### 5.1 Startup contract

The required sequence is:

1. The process entry point establishes the required platform/COM apartment.
2. The host validates that it is running on the intended GUI thread and that no conflicting host session is active.
3. The host constructs the session-owned adapters and service objects whose ownership belongs here.
4. The host registers each required lifecycle stage exactly once, with a stable diagnostic name and valid initialize/shutdown callbacks.
5. Registration order forms a topological dependency order: every prerequisite is initialized before a stage that uses it.
6. Each stage initializes only its owned resources and reports success only when those resources are ready.
7. A stage that fails after partial acquisition cleans up its own partial work before reporting failure.
8. The composition root rolls back previously successful stages in reverse order.
9. The host creates the native shell only after required services are ready.
10. Optional capabilities are discovered and represented explicitly; their absence must not make the application claim readiness it does not have.

Do not enter the message loop after required composition failure. Do not create UI callbacks that can reach a service before that service is ready.

### 5.2 Runtime contract

While running:

- services are accessed only through their owning public contracts;
- UI callbacks execute on the correct thread or marshal to it explicitly;
- background work communicates results through a safe completion mechanism;
- completion callbacks validate that the session, project, scene, and request are still current;
- command handlers revalidate their prerequisites at the moment of execution;
- diagnostics include the operation and safe failure detail;
- host state transitions are explicit (starting, running, stopping, stopped, failed).

A callback must never capture a reference to an object whose lifetime can end before the callback is detached.

### 5.3 Shutdown contract

Shutdown must be deterministic and idempotent. The order is:

1. mark the session as stopping and reject new commands/work;
2. stop accepting new asynchronous requests;
3. cancel pending requests and timers;
4. stop playback, preview, runtime activity, and other user-facing activity through the owning services;
5. detach input hooks, event subscriptions, theme observers, notifications, and callbacks;
6. close child/workspace windows while their backing services are still alive;
7. save or checkpoint recoverable user state according to explicit policy, preserving recovery data when a save fails;
8. destroy the main window and its child controls;
9. join or otherwise prove quiescence of host-owned workers;
10. release host-owned menus, brushes, class registrations, and other native resources;
11. shut down successfully initialized composition stages in reverse dependency order;
12. return the final result to the process entry point, which performs platform teardown.

Do not destroy a service while a window procedure, timer, worker, event callback, or completion handler can still access it. Cleanup should continue after an individual cleanup failure; collect/report failures without skipping independent teardown steps. Repeated close notifications must not double-release resources.

The host must not discard recovery data merely because a shutdown save was attempted. Discard recovery state only after the owning persistence service confirms the relevant durable state was committed.

## 6. Message-loop contract

The message loop is a central host responsibility and must distinguish all outcomes of `GetMessageW`:

- positive: a message was retrieved and should be processed;
- zero: `WM_QUIT` was received and its exit code must be preserved;
- minus one: message retrieval failed; capture the native error and return a failure result.

A loop condition that treats every non-positive value as normal quit is not sufficient.

The loop must:

- process the intended accelerator/translation path exactly once;
- preserve standard `TranslateMessage` and `DispatchMessageW` semantics where appropriate;
- avoid swallowing messages needed by child controls;
- handle modal/nested message-loop behavior deliberately;
- avoid unbounded work between message retrievals;
- define how frame/timer scheduling coexists with input and UI responsiveness;
- propagate the actual quit/failure result;
- stop dispatching application callbacks once teardown begins.

If the application uses a timer or frame pump, it must be bounded, measurable, and safe under delayed delivery. Do not assume timer intervals are exact or that every tick will be delivered. Use monotonic time for elapsed durations. Clamp or otherwise handle pathological frame deltas according to the runtime contract.

## 7. Asynchronous operations and UI-thread safety

Long-running project, asset, export, import, scene, media, and platform operations must execute in their owning service or worker system, not inside a window procedure.

Every asynchronous operation needs:

- a unique request/job identity;
- an explicit owner and lifetime;
- a defined cancellation policy;
- a completion channel marshalled to the UI thread;
- protection against stale completions after project/scene/workspace changes;
- a defined error and partial-result policy;
- shutdown behavior that cancels, drains, or joins the work safely;
- observable progress and final status where the user needs them.

Do not store worker-written strings or complex objects in shared state without a synchronization protocol. Atomics are appropriate for simple independent flags/counters; they do not make unrelated shared data race-free. Publish result data with a defined happens-before relationship and consume it only after completion is observed with the corresponding acquire/release discipline or through a synchronized queue.

A cancellation request is not proof that work has stopped. Do not destroy referenced services or UI state until the worker has acknowledged cancellation or completed and become quiescent. If an underlying operation cannot be cancelled, communicate that limitation and keep its dependencies alive until it finishes.

Never block the UI thread indefinitely waiting for an external process, file operation, worker, audio device, renderer, or dialog.

## 8. Persistence, project switching, and recovery

The host coordinates persistence workflows but does not implement the project/document formats.

- A project switch must not publish a partially validated candidate project.
- Validate candidate project, manifest, asset index, scene, and timeline through their owning services before replacing the active session state.
- Retire services that hold references to the old project before destroying or replacing the old project objects.
- Save the active scene and project document through the authoritative persistence APIs.
- If save fails, preserve the current in-memory session and recovery artifacts; do not report success or continue with a destructive transition.
- Treat scene, timeline, asset index, and project manifest as one coherent project state where the owning document service requires it.
- Keep autosave/recovery policy separate from normal user-initiated save semantics.
- Use explicit dirty/revision state from owning models rather than guessing from UI events.
- Do not clear renderer resources, asset caches, or runtime project bindings until the owner confirms the transition point.
- Surface partial failures precisely: a file copied but not indexed, a document written but project reference not committed, or a recovery snapshot retained must not be described as a complete save/import.

All path validation and project-root containment checks must use the owning project/asset APIs where available. If the host must validate a path, canonicalize it, handle filesystem errors, reject traversal and unintended root escapes, and account for symlinks/reparse points according to a documented policy. Do not assume lexical prefix matching is a secure containment check.

## 9. Native Windows behavior and platform quality

The Windows host must be a robust desktop application boundary, not merely a window that happens to open.

### 9.1 DPI, display, and window behavior

- Declare and initialize the product's supported DPI-awareness mode at the correct process/platform boundary.
- Handle `WM_DPICHANGED` and the suggested rectangle correctly.
- Use per-monitor-aware layout and scaling where supported.
- Handle resize/minimize/restore, multi-monitor movement, monitor removal, display-mode changes, and invalidated device/viewport state.
- Preserve sensible minimum/maximum sizing and avoid hard-coded layout assumptions that break at supported DPI scales.
- Ensure owned and modal windows have correct owner relationships, focus behavior, and z-order.
- Restore placement only from validated state and clamp it to currently available monitors.

### 9.2 Accessibility and localization

- Use keyboard-accessible command paths and predictable focus order.
- Do not rely on color alone to communicate state.
- Provide meaningful accessible names and roles for custom controls through the owning UI framework.
- Respect system text scaling and high-contrast requirements where supported.
- Keep user-visible strings localizable; do not scatter non-localized literals through core host policy.
- Ensure errors are actionable and distinguish user cancellation from system failure.

### 9.3 Windows API discipline

- Use Unicode Win32 APIs consistently.
- Check return values for every resource-acquiring or state-changing API.
- Capture `GetLastError()` immediately after a failing API that documents it.
- Do not call `GetLastError()` after unrelated cleanup and assume it still describes the original failure.
- Use the correct ownership/deallocation function for each API family.
- Treat shell/dialog cancellation separately from dialog failure.
- Do not perform COM operations on an apartment/thread that does not satisfy the relevant API contract.
- Keep Windows-specific dependencies private to the host target unless a public interface genuinely requires them.

## 10. Theme and presentation integration

The host coordinates theme propagation but does not own theme semantics, profile persistence, or widget styling policy.

- Theme data and profiles remain in ThemeSystem/ThemeProfilesRepository.
- Widget styling and native-control adaptation remain in the owning presentation/style modules.
- The host subscribes/unsubscribes to theme notifications with explicit lifetime ownership.
- Applying a theme must update the intended window tree without invalidating unrelated workspaces.
- Native menus and host-owned controls may use a host adapter, but must not become a second theme engine.
- Theme persistence failure during shutdown must be reported and must not prevent remaining cleanup.
- Logical widget identity and accessibility identity must remain stable across rebuilds where the theme/inspector system depends on them.

Do not keep a parallel mutable palette or duplicate profile store in this file.

## 11. Error model and diagnostics

Every failure must be classified sufficiently to support a safe response and meaningful diagnosis.

At minimum, distinguish:

- invalid host invocation or wrong-thread use;
- composition registration failure;
- required service initialization failure;
- window-class registration failure;
- menu/resource allocation failure;
- main or child window creation failure;
- message-loop retrieval failure;
- command rejection or unavailable capability;
- user cancellation;
- asynchronous operation failure/cancellation;
- project save/switch/recovery failure;
- worker shutdown timeout or incomplete cancellation;
- unexpected exception;
- cleanup failure.

Diagnostics should include the stage/operation, relevant request identity, safe native error code, and elapsed time where useful. Avoid leaking credentials, access tokens, private project contents, or unnecessarily sensitive paths.

Logging and error dialogs are secondary to cleanup. If logging or a dialog fails, teardown must continue. Do not show modal error dialogs from worker threads. Marshal user-facing notifications to the UI thread and suppress them when the owning window/session no longer exists.

Catch exceptions at deliberate boundaries: per-command boundary when a command can fail independently, window-procedure boundary to prevent exceptions crossing the Win32 callback ABI, host-run boundary, and worker entry/completion boundaries. Do not use broad catch-all blocks to turn unknown failure into success.

## 12. Performance and responsiveness

The host should remain responsive under realistic Studio workloads.

- Keep message handlers short and deterministic.
- Do not synchronously scan large asset trees, import directories, cook packages, export projects, or load large scenes on the UI thread.
- Coalesce redundant layout/paint/refresh requests where safe.
- Avoid rebuilding expensive UI trees on every timer tick.
- Use model revisions/change notifications to refresh only what changed.
- Avoid polling high-cost services at unnecessarily high frequency.
- Measure frame-pump, command-dispatch, window-creation, and shutdown latency where they affect user experience.
- Do not starve Windows message processing with rendering or background completion work.
- Use bounded queues and explicit back-pressure for worker-to-UI notifications.

Performance optimization must preserve correctness, cancellation, ordering, and diagnostics.

## 13. Security and trust boundaries

The host is a privileged integration point for project files, imported assets, external tools, and user-triggered commands.

- Validate user-selected inputs through their owning services.
- Treat project files, asset metadata, archive/package contents, and external-process output as untrusted.
- Do not construct shell command strings from user-controlled paths; use safe process argument APIs and explicit executable paths.
- Do not silently elevate privileges.
- Apply the repository's path, archive extraction, plugin trust, and command authorization policies.
- Keep secrets out of logs, dialogs, crash text, and persisted UI state.
- Ensure external-process cancellation and handle ownership are correct.
- Never let a stale callback act on a newly opened project merely because a global pointer now refers to a different session.

## 14. Explicit non-goals

This file must not become the implementation owner for:

- project, manifest, asset registry, import, cooking, package extraction or export logic;
- scene/world storage, entity/component mutation policy, or asynchronous scene-loader internals;
- runtime execution, frame scheduling policy, input-system internals, or engine configuration semantics;
- rendering backend/device/resource implementation;
- audio engine, audio mixer, audio workstation model, or audio editor UI;
- video timeline engine, clip editing model, playback scheduler, compositor, encoder, or muxer;
- screen capture, recording, or MP4 validation;
- theme data, profile storage, widget style engine, or widget implementation;
- command permission policy, automation execution, or durable command history;
- process entry-point definition or COM apartment initialization;
- a generic service locator, duplicate application lifecycle manager, or global mutable registry.

When a responsibility becomes independently meaningful, move it to its authoritative owner and leave a narrow host integration point.

## 15. Required verification strategy

A source file or registered test is not evidence that the behavior passed. The following suites are the target verification contract; add only real tests with executable assertions and deterministic seams.

### 15.1 Unit tests for host policy

Test private host logic through narrow internal seams without exposing test-only controls in the public API:

- command mapping and prerequisite evaluation;
- host state transitions and duplicate-start rejection;
- result-code mapping;
- stale completion rejection;
- path/request validation delegated to owner contracts;
- idempotent cleanup registration and teardown ordering;
- resource-owner bookkeeping;
- timer and subscription registration/removal.

### 15.2 Native window integration tests

On supported Windows environments, verify:

- class registration success, collision handling, and cleanup;
- main-window creation success and each partial failure point;
- correct `HINSTANCE` and show-command forwarding;
- per-window session association and invalidation;
- child-window ownership and close behavior;
- focus, activation, keyboard, mouse, capture, and accelerator routing;
- resize, DPI change, multi-monitor movement and monitor removal;
- menu/accelerator creation failure;
- `WM_CLOSE`, `WM_DESTROY`, `WM_QUIT`, and repeated close notifications;
- no callback reaches a destroyed window or service.

### 15.3 Message-loop tests

Verify all `GetMessageW` outcomes:

- ordinary messages are translated/dispatched exactly once;
- `WM_QUIT` preserves its exit code;
- `GetMessageW == -1` returns a failure result and preserves diagnostics;
- accelerator and child-control focus behavior is correct;
- shutdown prevents further application callback dispatch;
- nested/modal loops do not corrupt host state.

Use an injectable message-source seam or a real Windows integration harness; do not replace the production loop with a fake and then claim the production loop was tested.

### 15.4 Composition and lifecycle integration tests

Verify:

- each required stage is registered exactly once;
- dependency order is valid;
- the UI/message loop is not entered after required startup failure;
- a failing stage cleans up its own partial work;
- earlier successful stages roll back in reverse order;
- normal shutdown closes windows and detaches callbacks before service shutdown;
- shutdown continues after an individual cleanup failure;
- repeated shutdown is harmless;
- workers are cancelled/joined or proven quiescent;
- the process entry point remains the sole owner of COM setup/teardown.

### 15.5 Command and workflow integration tests

For each command family, verify real owner integration and truthful outcomes:

- project create/open/save/switch/export;
- scene create/open/save and asynchronous load completion;
- asset import/rescan and media registration;
- runtime play/stop and editor/runtime mode isolation;
- timeline open/edit/save/playback through Level 8 APIs;
- Audio Editor and Creator Studio open/close independently;
- theme profile and theme-change propagation;
- optional Android/external-tool workflows where they are supported.

Tests must verify that a failed owner operation is not reported as successful, that cancellation is distinct from failure, and that a stale completion cannot mutate a replacement project/session.

### 15.6 Failure-recovery, concurrency, stress, and security tests

Inject failures at every native resource acquisition and lifecycle boundary. Exercise:

- allocation failure;
- COM/platform prerequisite failure;
- window class/menu/window/child creation failure;
- service initialization and rollback failure;
- logger/dialog failure;
- project save and recovery failure;
- asynchronous cancellation races;
- completion arriving after project switch or window close;
- worker exception and worker shutdown delay;
- repeated launch/close cycles;
- rapid command activation and duplicate requests;
- shutdown with pending callbacks, queued messages, timers, and workers;
- invalid paths, path traversal, symlink/reparse-point cases, malformed project/package input, and hostile external-process output;
- native handle/GDI resource leak detection.

Concurrency claims require race-detection or stress evidence appropriate to the supported Windows toolchain. A UI-thread-only design should document that constraint rather than claim general thread safety.

### 15.7 Evidence record

For each verification claim, record:

- exact target and test name;
- exact command and configuration;
- compiler, Visual Studio version, Windows SDK, and architecture;
- test exit status and relevant output;
- whether the result was executed locally or in a separately authorized environment.

Use these labels accurately:

| Label | Meaning |
|---|---|
| Implemented | Behavior exists in source |
| Integrated | A real production caller uses the owning contract |
| Built | The named target compiled successfully |
| Tested | The named test was actually executed |
| Verified | An observable result supports the stated behavior |
| Not run | No execution occurred |
| Blocked | A concrete prerequisite prevented execution |
| Planned | The behavior is a target requirement only |

A successful CMake configure is not a successful build. A successful build is not a passing test. The entry-point integration test does not prove the native host message loop. Static inspection does not prove Windows runtime behavior.

## 16. Maintainability and implementation boundaries

The host implementation should remain readable and bounded.

- Keep the exported host function small: establish session ownership, coordinate composition, run the host, perform orderly teardown, and return the real result.
- Keep window procedures short and delegate feature behavior.
- Keep command registration separate from command implementation.
- Keep domain persistence and validation in the owner modules.
- Prefer RAII, explicit dependencies, and value-based results over mutable globals and hidden side effects.
- Avoid duplicate includes and unused platform dependencies.
- Use one canonical owner for every service and every native resource.
- Do not introduce empty adapter classes, speculative interfaces, placeholder tests, or fake feature implementations.
- Do not split files mechanically; extract a component only when its ownership, lifecycle, or test seam becomes clearer.
- Keep comments focused on invariants and non-obvious platform behavior.
- Keep this document synchronized with the real target graph and actual verified behavior.

A reasonable future decomposition may include a host session/lifecycle coordinator, a native window owner, a message-loop adapter, a command router, and small platform adapters. These are responsibilities, not a requirement to create empty files or duplicate existing owner modules.

## 17. Acceptance checklist

A change to `WindowsEditorHost.cpp` is acceptable only when all applicable conditions hold:

- [ ] The host remains the Level 10 Windows integration boundary.
- [ ] Process entry, host, composition root, and domain owners remain distinct.
- [ ] The public `RunWindowsEditorHost` contract is preserved or deliberately migrated.
- [ ] Host state and native resource ownership are explicit.
- [ ] No lower-level system depends on the Windows host.
- [ ] No foreign implementation is duplicated inside the host.
- [ ] Window creation and every partial failure have deterministic rollback.
- [ ] Window procedures are thin and never allow exceptions across the Win32 ABI.
- [ ] Command routing revalidates prerequisites and reports owner-confirmed outcomes.
- [ ] The message loop distinguishes normal quit from retrieval failure.
- [ ] UI-thread work is bounded; long-running work is asynchronous.
- [ ] Worker completion, cancellation, and stale-session handling are race-safe.
- [ ] Windows, callbacks, timers, subscriptions, and workers cannot outlive dependencies.
- [ ] Save failure preserves recovery data and prevents destructive transitions.
- [ ] Creator Studio and Audio Editor remain independent workspaces.
- [ ] DPI, focus, accessibility, display, and localization policies are respected.
- [ ] Diagnostics do not hide failures or interrupt cleanup.
- [ ] Shutdown is reverse-ordered, best-effort, and idempotent.
- [ ] Unit, native integration, message-loop, lifecycle, failure, stress, and security tests cover implemented behavior.
- [ ] Build/test/runtime claims match recorded evidence from a supported Windows/MSVC environment.
- [ ] No automatic GitHub Actions/workflow execution is triggered as a side effect of source changes.

## 18. Canonical repository references

The following files define neighboring contracts that this implementation must honor:

- Public host API: `WindowsEditorHost/include/GPlatform/Editor/WindowsEditorHost.hpp`
- Public host API contract: `WindowsEditorHost/include/GPlatform/Editor/WindowsEditorHost.hpp.md`
- Process entry and COM boundary: `WindowsEditorHost/src/WinMain.cpp`
- Host target graph: `WindowsEditorHost/CMakeLists.txt`
- Host build contract: `WindowsEditorHost/CMakeLists.README.md`
- Module overview: `WindowsEditorHost/README.md`
- Entry-point integration test: `WindowsEditorHost/tests/Integration/WindowsEditorHostEntryPointTests.cpp`
- Entry-point test target: `WindowsEditorHost/tests/Integration/CMakeLists.txt`
- Application lifecycle contract: `ApplicationComposition/README.md`
- Application composition API: `ApplicationComposition/include/GPlatform/Editor/ApplicationCompositionRoot.hpp`
- Editor presentation API: `EditorUI/include/GPlatform/Editor/EditorPanels.hpp`
- Level ownership contracts: `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`

**Canonical implementation:** `Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/src/WindowsEditorHost.cpp`

**Canonical specification:** `Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/src/WindowsEditorHost.cpp.README.md`
