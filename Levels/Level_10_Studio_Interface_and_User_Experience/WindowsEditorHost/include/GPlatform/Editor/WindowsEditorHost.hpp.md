# WindowsEditorHost.hpp — Public API and Platform Boundary Contract

> **Document type:** normative design specification for
> `include/GPlatform/Editor/WindowsEditorHost.hpp`.
>
> **Purpose:** define what this public header must guarantee as the stable
> Level 10 Windows editor-host boundary. This document describes the required
> contract and intended behavior; it must not be interpreted as proof that
> every host behavior, lifecycle path, or test described here is implemented.

## 1. Executive purpose

`WindowsEditorHost.hpp` is the narrow public declaration boundary between
the Windows process entry point and the Level 10 native editor host.

Its central responsibility is to publish the callable host entry operation:

```cpp
namespace GPlatform::Editor
{
    int RunWindowsEditorHost(HINSTANCE instance, int showCommand);
}
```

The header must make this operation available to the process-entry translation
unit without exposing the host's internal window procedures, menus, command
IDs, application services, editor panels, message-loop implementation, or
concrete subsystem objects.

It is an API boundary, not the implementation of the Windows application, not
the application composition root, and not a second owner of platform
initialization.

The header should remain deliberately small. Its quality is measured by the
clarity, stability, self-containment, and enforceability of its contract—not
by the number of declarations it contains.

## 2. Architectural ownership

The module belongs to:

```text
Levels/
  Level_10_Studio_Interface_and_User_Experience/
    WindowsEditorHost/
      include/GPlatform/Editor/WindowsEditorHost.hpp
```

The ownership boundaries are:

| Concern | Authoritative owner | Contract of this header |
|---|---|---|
| Windows process entry and COM apartment setup/teardown | `WindowsEditorHost/src/WinMain.cpp` | Does not expose or own process-entry mechanics |
| Native host startup, main-window lifetime, message dispatch and message loop | `WindowsEditorHost/src/WindowsEditorHost.cpp` | Declares the host invocation only |
| Ordered application service initialization and reverse shutdown | `ApplicationComposition` | Does not expose composition stages or own service objects |
| Project and asset operations | Level 2 owners | No project/asset implementation types in this API |
| Scene and world operations | Level 3 owners | No scene implementation types in this API |
| Rendering and viewport implementations | Level 5 owners | No graphics device or renderer implementation types in this API |
| Runtime execution | Level 6 owners | No runtime implementation types in this API |
| Audio engine and Audio Mixer | Level 7 owners | No mixer implementation types in this API |
| Timeline and video editing | Level 8 owners | No timeline implementation types in this API |
| Screen capture | Level 9 owners | No capture implementation types in this API |
| Studio presentation modules | Level 10 owners | Host invokes and coordinates their public interfaces |
| Commands and automation | Level 11 owners | No command registry or automation implementation types in this API |

Dependencies flow toward the host from lower-level public contracts. Lower
levels must never include this header or depend on the Windows editor host.

The header must not become a convenience include for unrelated Level 10
windows. A module that needs a window-specific API must include that window's
own public header.

## 3. Public API contract

### 3.1 Canonical declaration

The public declaration must retain the stable namespace and symbol:

- Namespace: `GPlatform::Editor`.
- Function: `RunWindowsEditorHost`.
- Parameters: `HINSTANCE instance`, followed by `int showCommand`.
- Return type: `int`, carrying the host/process exit status to the entry point.
- Linkage: ordinary C++ linkage, unless a separately approved ABI policy
  explicitly requires otherwise.

The parameter order and types are part of the source/link contract. Do not
silently replace them with global lookups, environment-only startup, a
parameterless function, or a different platform abstraction.

### 3.2 Parameter semantics

`instance` is the process instance handle supplied by the Windows GUI entry
point. The host must use the supplied instance consistently for window-class
registration and other instance-scoped Win32 operations. It must not silently
substitute a separately discovered or unrelated module instance.

`showCommand` is the show-state value supplied by the operating system to
the GUI entry point. The host must forward it to the main-window display
operation without changing its meaning. The header does not prescribe a
specific show state.

Neither argument transfers ownership of an OS resource to the caller or
permits the host to retain the values beyond the process/session lifetime.

### 3.3 Return-value semantics

The returned integer is the host's process exit result:

- successful normal message-loop termination returns the message-loop exit
  code according to the host's documented policy;
- startup or initialization failure returns a non-success result;
- window registration or creation failure must not be reported as success;
- an unexpected exception contained at the host boundary must produce a
  failure result;
- the host must not replace a meaningful failure code with an unconditional
  success value.

The exact mapping of Win32 errors to application exit codes should be
documented and stable once adopted. Callers must treat zero as success and
nonzero as failure only if that convention is explicitly maintained by the
application's process contract.

### 3.4 Platform availability

This is a Windows-specific API. The declaration is available only when
`_WIN32` is defined. Non-Windows translation units must not accidentally
receive a declaration that requires Win32 types or imply that the native
Windows host is portable.

A non-Windows build should exclude the Windows host target at the build-graph
boundary. The header guard is not a substitute for correct CMake platform
selection.

## 4. Header hygiene and self-containment

The header must:

1. use `#pragma once` or the repository's single consistent include-guard
   convention;
2. include the canonical Windows SDK declaration for `HINSTANCE` when the
   Windows API is enabled;
3. declare only the host entry function and any strictly necessary API
   annotations or contract types;
4. use the project namespace consistently;
5. avoid using-directives and global namespace pollution;
6. avoid implementation-specific macros, mutable globals, static objects,
   and function bodies;
7. avoid pulling in engine, project, scene, rendering, audio, timeline, media,
   theme, or UI implementation headers;
8. compile when included as the first include in a translation unit;
9. remain safe when included by more than one translation unit;
10. avoid introducing unnecessary transitive dependencies.

Do not add forward declarations for concrete services merely to avoid including
their owning public headers. This header should not mention those services at
all.

If a future requirement genuinely needs an additional public type, first
establish that the type belongs to the host boundary, is stable for callers,
and cannot remain an implementation detail. Prefer a small value type or
opaque handle over exposing a concrete subsystem.

## 5. Process entry and host separation

The process entry point and host are separate lifecycle boundaries.

### 5.1 Process entry responsibilities

The Windows GUI entry point is responsible for:

- receiving the OS-supplied process arguments;
- establishing the required COM apartment before invoking host code;
- checking COM initialization failure and returning a failure result without
  entering the host when setup fails;
- invoking `RunWindowsEditorHost` exactly once;
- forwarding the original instance and show-command arguments unchanged;
- containing exceptions that escape the host boundary;
- balancing successful COM initialization on every path;
- returning the host's result without fabricating success.

COM initialization belongs to the process boundary. It must not be duplicated
inside this header or accidentally performed by a declaration-level helper.

### 5.2 Host responsibilities

The host implementation is responsible for:

- registering and unregistering its native window classes;
- creating, showing, updating, and destroying its owned windows;
- routing native messages and editor commands;
- maintaining the message loop and translating its termination into the
  process result;
- coordinating presentation modules through their public interfaces;
- connecting host events to the owning application services;
- ensuring child windows and callbacks do not outlive the services they use;
- returning only after host-owned UI activity has been shut down safely.

The header must not expose `HWND` values, window procedures, menu handles,
message IDs, command enumerations, accelerators, or the internal message
dispatch mechanism.

### 5.3 Application composition responsibilities

The host may register concrete callbacks with the Level 10
`ApplicationCompositionRoot`, but service construction and lifecycle remain
governed by their owning modules and the composition contract.

The required lifecycle shape is:

1. Register the host's required application stages.
2. Initialize stages in dependency order.
3. Enter native editor startup and the message loop only after successful
   composition.
4. On startup failure, prevent entry into a partially initialized UI session
   and unwind successfully initialized stages.
5. On normal exit or contained host failure, close host-owned windows and
   stop asynchronous activity before dependent services are shut down.
6. Shut down initialized stages in reverse dependency order.
7. Return the final host result to the process entry point.

A C++ declaration in this header does not prove that these stages are
registered, initialized, rolled back, or shut down correctly.

## 6. Runtime, threading, and lifetime guarantees

The host API must document and preserve these operational rules:

- **Calling thread:** invoke the host from the process's GUI thread. The host
  owns the message loop on that thread.
- **UI affinity:** window creation, destruction, and ordinary Win32 UI
  operations remain on the appropriate owning UI thread unless a specific
  marshaling mechanism is implemented and documented.
- **Single active host session:** the process entry path must not start two
  concurrent host sessions against the same global host state.
- **Argument lifetime:** the host may copy argument values, but it must not
  retain references to caller stack storage.
- **Window lifetime:** all host-owned windows and child controls must be
  destroyed or detached before services used by their handlers are shut down.
- **Callback lifetime:** unregister callbacks, observers, timers, and event
  subscriptions before destroying the state they capture.
- **Worker lifetime:** cancel and join or otherwise prove quiescence of
  host-owned workers before releasing their dependencies.
- **Failure cleanup:** partial window creation and partial service startup must
  have deterministic cleanup paths.
- **Reentrancy:** recursive or concurrent calls to the host entry function
  must not be assumed safe. If reentrancy is ever supported, it must be an
  explicit, tested contract rather than an accidental property.
- **No hidden success:** failure to initialize a required subsystem must
  prevent the application from entering a falsely healthy running state.

The public header should not claim thread safety, restartability, or
reentrancy unless the implementation and tests prove those guarantees.

## 7. UI workspace isolation

The host is an integration boundary for separate editor workspaces. It must
preserve their ownership and independent lifecycles.

In particular:

- Creator Studio is a video/capture/editing workspace.
- Audio Editor / Audio Mixer is a separate audio workspace.
- The host may open either workspace and may connect them through explicitly
  owned service APIs where required.
- It must not merge their visual interfaces into one workspace.
- It must not create accidental shared mutable UI state between them.
- Closing one workspace must not implicitly destroy or corrupt the other.
- Service-level communication must not bypass the owning audio/video
  contracts.

No workspace-specific state or window API belongs in
`WindowsEditorHost.hpp`.

## 8. Error handling and diagnostics

The host boundary must make failures observable without leaking sensitive
information.

The implementation should distinguish, at minimum:

- application composition/required-service initialization failure;
- window-class registration failure;
- main-window creation failure;
- UI/message-loop termination;
- expected user cancellation or normal close;
- unexpected exception or unrecoverable host failure.

Diagnostics should identify the failed operation and provide a safe error
category or native error code where useful. Avoid logging credentials,
private project contents, access tokens, or unnecessarily sensitive paths.

Error reporting must not itself prevent cleanup. A failed logger or failed
notification dialog must not skip service shutdown or resource release.

The public declaration should not grow an ad-hoc error string output parameter,
global last-error variable, or exception-specific type unless a concrete
consumer requirement justifies a deliberate API redesign. The exit status and
the application's diagnostic subsystem should remain separate channels.

## 9. ABI, compatibility, and evolution policy

Because this is a public header, changes must be reviewed as API changes.

Before changing the function name, namespace, parameter types, calling
convention, return semantics, platform guard, or export visibility:

1. inspect all repository consumers and build targets;
2. search for direct includes and symbol references;
3. identify the process entry point and test seams;
4. determine whether source or binary compatibility is required;
5. update the owning CMake target and tests if the contract changes;
6. document migration requirements;
7. verify the Windows build with the supported compiler before claiming
   compatibility.

Do not add overloads that create ambiguous startup behavior. Do not expose
implementation classes to make tests easier. Prefer a narrow test seam at the
link/build boundary over a production API polluted with test-only controls.

If the host later needs a richer result than an integer, design a named
`HostRunResult` value with a stable error category and exit-code conversion
only after enumerating real consumers and compatibility requirements. Do not
introduce such a type speculatively.

## 10. Required verification strategy

The header and its real consumers should be validated through layered tests.
A test source file or CTest registration is not evidence that a test passed.

### 10.1 Header contract checks

- Include the header as the first include in a minimal Windows translation
  unit.
- Compile it under the supported MSVC language mode and Windows SDK.
- Verify the declaration is visible only for the intended Windows platform.
- Verify repeated inclusion is harmless.
- Verify no unrelated subsystem header is required to use the declaration.
- Verify the public include spelling remains
  `GPlatform/Editor/WindowsEditorHost.hpp`.

### 10.2 Process-entry integration checks

The entry-point test should link the real entry-point target and verify:

- STA COM is active before the host is invoked;
- the host is invoked exactly once;
- the supplied instance and show command are forwarded unchanged;
- the host's return value is propagated unchanged;
- successful COM initialization is balanced before returning;
- COM initialization failure prevents host invocation;
- host exceptions are contained and COM teardown still occurs.

The host function may be replaced at a controlled link seam for this test, but
the real entry-point translation unit must remain under test.

### 10.3 Host lifecycle and native UI checks

A separate host-level suite should exercise:

- composition failure prevents message-loop entry;
- partial startup rolls back only successfully initialized stages;
- window-class registration failure releases already acquired resources;
- main-window creation failure unregisters the class and releases owned GDI
  resources;
- normal close exits the loop and preserves the intended quit code;
- `GetMessage` error and quit paths are distinguished;
- command dispatch does not execute against unavailable services;
- child windows close before their backing services;
- timers, event subscriptions, callbacks, and workers are detached or stopped;
- shutdown continues safely when one cleanup operation fails;
- repeated close notifications do not double-release resources;
- DPI, resize, multi-monitor, focus, and display-removal behavior are covered
  where supported by the product requirements.

### 10.4 Failure, recovery, and stress checks

Where the host lifecycle permits the scenario, inject failures into:

- COM initialization;
- class registration;
- main and child window creation;
- service-stage initialization;
- dialog creation and shell operations;
- asynchronous operation startup and cancellation;
- cleanup callbacks and diagnostic reporting.

Exercise repeated launch/close cycles, rapid close during pending work,
repeated command activation, and shutdown while callbacks are queued. Use
Windows-native tooling for handle/resource leak checks and concurrency
instrumentation where available.

### 10.5 Evidence requirements

For every claimed result, record the exact target, command, configuration,
toolchain, and exit status. Distinguish:

- **Implemented:** the declaration or behavior exists in source.
- **Integrated:** a real production caller uses it.
- **Tested:** a named test was executed.
- **Verified:** an observable result supports the claim.
- **Not run:** no execution occurred.
- **Blocked:** a concrete prerequisite prevented execution.
- **Planned:** the capability is a target requirement only.

A successful compile does not prove correct runtime lifecycle. An entry-point
test does not prove the complete message loop or every command handler. A
Windows-only runtime claim requires execution evidence from a supported
Windows/MSVC environment.

## 11. Build and consumer contract

The owning Windows host target must publish the include root that makes this
stable spelling available:

```cpp
#include "GPlatform/Editor/WindowsEditorHost.hpp"
```

The process-entry target must link the host implementation at the final
application link boundary. The declaration's presence does not itself link
the implementation.

CMake must keep these concerns distinct:

- the process entry-point library compiles the entry translation unit;
- the Windows editor executable compiles the host implementation;
- the executable links the process entry-point target and the application
  composition target;
- tests are opt-in and link the production entry-point target;
- Windows system libraries are attached to the smallest target that needs
  them;
- the host does not compile foreign-level implementation files merely to
  bypass their owning targets.

The header is a build-interface contract, not an install/export guarantee.
If public package installation is introduced, the header must be included in
the install interface and verified by a clean consumer project.

## 12. Explicit non-goals

This header must not:

- implement or initialize COM;
- define `wWinMain`;
- own application service objects or composition stages;
- expose the internal `WindowProcedure`;
- expose menu construction, command IDs, accelerators, or message constants;
- expose project, asset, scene, runtime, renderer, audio, timeline, video, or
  capture implementation details;
- create a second application lifecycle manager;
- act as a global editor umbrella header;
- merge Creator Studio and Audio Editor workspaces;
- promise non-Windows support for a Win32 host;
- add speculative abstractions, placeholder functions, or test-only production
  controls;
- claim build, runtime, stress, or failure-recovery verification without
  executed evidence.

## 13. Acceptance checklist

A change to this header is acceptable only when all applicable points hold:

- [ ] The namespace and host entry symbol are intentional and stable.
- [ ] The instance and show-command arguments retain documented semantics.
- [ ] The return value represents the real host result.
- [ ] Win32 declarations are guarded by the intended platform condition.
- [ ] The header is self-contained and safe as a first include.
- [ ] No unrelated implementation headers or mutable globals are introduced.
- [ ] Process entry, host, and application composition remain separate owners.
- [ ] Lower-level systems do not depend on the Level 10 host.
- [ ] UI windows and callbacks cannot outlive services they use.
- [ ] Creator Studio and Audio Editor remain distinct workspaces.
- [ ] Failure paths preserve cleanup and observable diagnostics.
- [ ] All real consumers and build targets are checked before API changes.
- [ ] Header and process-entry tests are built and executed on supported
  Windows/MSVC.
- [ ] Host lifecycle tests cover the actual native host behavior.
- [ ] Documentation distinguishes target requirements from proven behavior.

## 14. Repository-specific reference points

The following files define the neighboring contracts that must remain
consistent with this header:

- Process entry: `WindowsEditorHost/src/WinMain.cpp`
- Native host implementation: `WindowsEditorHost/src/WindowsEditorHost.cpp`
- Host target graph: `WindowsEditorHost/CMakeLists.txt`
- Entry-point integration test:
  `WindowsEditorHost/tests/Integration/WindowsEditorHostEntryPointTests.cpp`
- Entry-point test target:
  `WindowsEditorHost/tests/Integration/CMakeLists.txt`
- Application lifecycle API:
  `ApplicationComposition/include/GPlatform/Editor/ApplicationCompositionRoot.hpp`
- Application lifecycle contract: `ApplicationComposition/README.md`
- Level ownership and runtime contracts:
  `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`
- Level 10 ownership: `Levels/Level_10_Studio_Interface_and_User_Experience/`

**Canonical header:** `Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/include/GPlatform/Editor/WindowsEditorHost.hpp`

**Canonical documentation:** `Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/include/GPlatform/Editor/WindowsEditorHost.hpp.md`
