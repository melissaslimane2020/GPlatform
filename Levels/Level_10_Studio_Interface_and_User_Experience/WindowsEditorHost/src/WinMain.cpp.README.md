# WinMain.cpp — Windows Process Entry-Point Contract

> **Document type:** normative architecture, lifecycle, reliability, security, and verification specification for `WindowsEditorHost/src/WinMain.cpp`.
>
> **Status semantics:** this document defines the production-quality behavior the file must guarantee. It is not a claim that every requirement below is implemented or verified. The current source must be inspected independently, and implementation/build/test/runtime evidence must be reported separately.

## 1. Mission and architectural position

`WinMain.cpp` is the narrow operating-system process-entry boundary for the GPlatform Windows Studio executable. It receives the Windows GUI startup arguments, establishes the process's required COM apartment, transfers control to the Level 10 Windows editor host exactly once, contains exceptions that escape that boundary, balances COM initialization, and returns the host's real process result.

It is deliberately a bootstrap translation unit. It must remain small, deterministic, auditable, and independent of editor feature details.

Canonical location:

```text
Levels/
  Level_10_Studio_Interface_and_User_Experience/
    WindowsEditorHost/
      src/
        WinMain.cpp
        WinMain.cpp.README.md
```

The public hand-off contract is declared by:

```cpp
GPlatform::Editor::RunWindowsEditorHost(HINSTANCE instance, int showCommand)
```

The process entry point must not become a second application host, a composition root, a window manager, a service locator, or an implementation location for editor features.

## 2. Responsibility boundaries

| Concern | Authoritative owner | Entry-point responsibility |
|---|---|---|
| Windows GUI process entry and original startup arguments | `WinMain.cpp` | Receive and validate the OS hand-off; preserve arguments |
| COM apartment for the GUI thread | `WinMain.cpp` | Initialize STA before host invocation and balance successful initialization |
| Native window classes, HWND lifetime, menus and message dispatch | `WindowsEditorHost.cpp` | Delegate; do not implement |
| Native message loop and quit/error mapping | `WindowsEditorHost.cpp` | Return the host's result unchanged |
| Ordered application-service initialization and reverse shutdown | `ApplicationComposition` | Delegate through the host; do not construct or own stages |
| Editor panels, commands and presentation | Level 10 owning modules | No feature-specific UI or command logic |
| Project/assets, scenes, rendering, runtime, audio, video and capture | Their owning levels | No domain implementation or direct resource ownership |
| Theme data and widget styling | ThemeSystem / WidgetStylingEngine / platform adapter | No duplicate palette, theme manager or style engine |
| Diagnostics infrastructure | Owning diagnostics services | Use only if an explicitly safe early-startup contract exists |

Dependencies flow from the entry point toward the host. Lower-level systems must not depend on this translation unit or include the host API merely to obtain process services.

The entry point is the sole owner of process-level COM initialization for this startup path. The host and composition stages must not blindly initialize the same GUI thread's apartment again.

## 3. Canonical entry-point contract

The Windows GUI executable must expose the platform-correct Unicode entry point:

```cpp
int WINAPI wWinMain(
    HINSTANCE instance,
    HINSTANCE previousInstance,
    PWSTR commandLine,
    int showCommand);
```

The contract is:

1. Receive the process instance handle, legacy previous-instance value, Unicode command-line pointer, and show-state value from Windows.
2. Establish the required COM apartment before invoking any host code that may use COM.
3. If COM initialization fails, do not invoke the host and return a nonzero process result.
4. Invoke `GPlatform::Editor::RunWindowsEditorHost(instance, showCommand)` exactly once after successful apartment initialization.
5. Forward `instance` and `showCommand` unchanged.
6. Preserve the host's returned integer exactly; do not convert a host failure into success or replace a meaningful exit code with a generic zero.
7. Contain any C++ exception that escapes the host call before it crosses the process-entry boundary.
8. Call `CoUninitialize` exactly once for each successful `CoInitializeEx` call, including the successful `S_FALSE` result.
9. Never call `CoUninitialize` after a failed `CoInitializeEx` call.
10. Return only after the COM apartment has been balanced and process-boundary cleanup has completed.

The previous-instance parameter is retained for the Win32 ABI and may be unnamed when unused. The command-line parameter may remain unused while the product has no documented command-line startup contract. If command-line arguments become meaningful, parsing and validation must be designed explicitly; do not silently add undocumented switches or pass untrusted strings into shell commands.

## 4. COM apartment lifecycle

### 4.1 Required apartment

The GUI thread initializes COM using `CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)` before calling the host. This establishes the STA contract required by COM-based Windows UI integrations and any host-owned COM consumers that document STA requirements.

The entry point must interpret HRESULT results correctly:

- `S_OK`: initialization succeeded; a matching `CoUninitialize` is required.
- `S_FALSE`: COM was already initialized compatibly; this call still succeeded and requires a matching `CoUninitialize`.
- A failing HRESULT, including `RPC_E_CHANGED_MODE`: initialization did not establish the required STA contract; do not enter the host and do not call `CoUninitialize` for this failed call.

Use `FAILED(hr)` / `SUCCEEDED(hr)` or an equivalently correct HRESULT test. Do not treat every nonzero HRESULT as failure; `S_FALSE` is a successful COM initialization result.

### 4.2 Thread and lifetime invariants

- Initialize COM on the same GUI thread that invokes the host.
- Keep the apartment alive for the complete synchronous host call, including the host message loop and orderly host shutdown.
- Do not move COM initialization or uninitialization to a worker thread.
- Do not uninitialize COM while windows, callbacks, dialogs, shell integrations, or host-owned COM objects may still be using the apartment.
- Ensure the host has completed its teardown before the entry point calls `CoUninitialize`.
- Any worker that uses COM must initialize and uninitialize its own apartment according to the COM contract for that worker; it must not borrow the GUI thread's apartment.

The entry point must not call `OleInitialize` as an incidental substitute. OLE initialization is a distinct contract and may only be introduced after a documented requirement and a coordinated change to the process/host lifecycle and tests.

### 4.3 Future-proof cleanup

The current synchronous hand-off can be kept simple. If more process-level resources are added later, use a small scope-bound owner or an equivalent single-exit structure so every successful acquisition has exactly one release. Avoid duplicated cleanup branches that can double-uninitialize COM or skip cleanup after an exception.

Do not add speculative framework layers or generic bootstrap registries for this one responsibility.

## 5. Host hand-off and exit-code semantics

The entry point calls the public host function once and does not inspect or reinterpret editor internals.

The host owns:

- native window registration, creation, display, and destruction;
- window procedures and message dispatch;
- menu, accelerator, focus, and command routing;
- the native message loop and interpretation of its termination;
- registration and execution of application-composition stages;
- startup rollback and reverse-order application shutdown;
- stopping callbacks and asynchronous work before dependent services are destroyed.

The entry point owns only the outer process boundary.

Exit-result rules:

| Condition | Required process result |
|---|---|
| COM initialization fails | Nonzero failure result; host is not called |
| Host returns normally | Return exactly the host's integer |
| Host throws across the public call | Return a nonzero failure result |
| Error notification cannot be displayed | Still return failure; never convert it to success |
| Future process-level cleanup reports failure | Preserve the primary failure and record cleanup failure without masking it |

The exact stable mapping of native failures to application exit codes should be documented by the executable/host contract. Until such a mapping is adopted, this translation unit must preserve the host result and use a clearly nonzero fallback for failures it owns.

## 6. Exception and failure containment

No C++ exception may escape `wWinMain` into the Windows process-entry ABI.

The host invocation must be contained by a deliberate exception boundary. A catch-all at this outer boundary is appropriate as a final safety net, but it must not be used to continue startup, fabricate a successful result, or hide failures from the user.

Required behavior:

- Initialize the result to a nonzero failure value before invoking host code.
- Replace it only with the actual host return value after a normal return.
- On an escaping exception, keep a nonzero result.
- Attempt a concise user-visible startup failure notification only from the GUI thread and only while the process can safely display it.
- Do not allow a notification failure to skip COM cleanup.
- Do not display exception text, stack details, filesystem paths, secrets, or untrusted data without sanitization.
- Do not attempt complex logging before the logging subsystem is ready.
- If a future early-startup diagnostic sink is introduced, it must be safe before application composition, bounded, non-throwing, and must not become a prerequisite for cleanup.

The host itself should catch exceptions at narrower boundaries where it can preserve operation context and perform local rollback. The entry-point catch-all is not a replacement for host-level error handling.

## 7. Startup ordering

The process startup sequence is intentionally short:

1. Windows invokes `wWinMain` on the process GUI thread.
2. The entry point initializes the STA COM apartment.
3. If initialization fails, it returns a failure result immediately.
4. The entry point invokes `RunWindowsEditorHost` exactly once with the original instance and show-state arguments.
5. The host registers and initializes application composition in dependency order.
6. The host creates its native windows and enters its message loop only after required startup stages succeed.
7. The host stops UI activity, callbacks, subscriptions and workers, then shuts application stages down in reverse dependency order.
8. The host returns its process result.
9. The entry point balances COM initialization.
10. The entry point returns the preserved result to Windows.

The entry point must not construct the runtime, project manager, asset registry, scene system, renderer, audio engine, timeline, capture pipeline, editor panels, theme manager, or plugin services directly.

A CMake link dependency only makes code available to the executable. It does not mean a service is initialized or ready. Readiness is established by the composition lifecycle and owning service contracts.

## 8. UI, localization, accessibility and security constraints

Although this file is not a UI implementation, its failure behavior is user-visible and must follow product-wide policies:

- Use Unicode Win32 entry points and APIs consistently.
- Keep failure text concise, localizable, and actionable.
- Distinguish startup failure from user cancellation where a future startup flow can be cancelled.
- Do not display a success notification from the entry point; the host owns application readiness.
- Do not disclose credentials, access tokens, private project contents, or sensitive environment details in dialogs or logs.
- Do not execute command-line text through a shell.
- Do not elevate privileges implicitly.
- Do not load arbitrary plugins or project-controlled code before the host's trust and authorization policies are active.
- Do not add UI styling or theme logic here; any owned notification should use the platform-appropriate minimal failure path.

If a richer crash/reporting experience is introduced, it must remain optional and must never prevent apartment cleanup or alter the original failure result.

## 9. Build and linkage contract

The owning module's CMake target graph must:

- compile `src/WinMain.cpp` exactly once into the isolated `GPlatformWindowsEditorHostEntryPoint` target;
- expose the stable public include root for `GPlatform/Editor/WindowsEditorHost.hpp`;
- apply the required Unicode and Windows header definitions consistently;
- link only the Windows system libraries directly required by this translation unit (currently COM and message-box APIs);
- keep the entry-point target independently linkable for its integration test;
- link that target into the production `GPlatform` Windows GUI executable;
- avoid compiling the entry-point source a second time directly into the executable;
- avoid pulling editor features, composition internals, or domain implementations into this target.

The owning CMake contract is `WindowsEditorHost/CMakeLists.txt`. The host executable and its platform-specific libraries remain owned by that module. Do not add broad system-library dependencies to reusable platform-neutral targets merely because the process entry point needs them.

## 10. Verification contract

A test file existing or being registered is not evidence that it passed. Each result must be tied to an actual Windows/MSVC execution.

### 10.1 Entry-point integration tests

The real entry-point translation unit must be linked into a test executable with a controlled host hand-off seam. Verify:

- COM STA is active before the host stub is entered;
- the host is invoked exactly once;
- the exact `HINSTANCE` value is forwarded;
- the exact show-command value is forwarded;
- the host's nonzero and zero return values are propagated unchanged;
- `S_OK` and compatible `S_FALSE` initialization paths are balanced correctly where the harness can arrange them;
- COM is no longer initialized on the calling test thread after the entry point returns;
- a host exception is contained and produces failure;
- no `CoUninitialize` occurs after failed COM initialization;
- the host is not invoked when COM initialization fails.

Use a narrow test seam for host substitution or COM result injection. The seam must preserve the production `wWinMain` implementation and must not replace the behavior under test with a duplicate test implementation.

### 10.2 Process-boundary failure tests

Add deterministic coverage for:

- COM initialization failure;
- `RPC_E_CHANGED_MODE` / incompatible pre-existing apartment;
- host returning a failure result;
- host throwing a standard exception;
- host throwing a non-standard exception;
- notification failure or suppression;
- cleanup after every normal and exceptional path;
- repeated test invocations without leaked COM apartment state.

Do not rely on inducing machine-wide COM failures nondeterministically. Use an explicit narrow seam or a dedicated process/test harness, and separately retain at least one real Windows COM integration check.

### 10.3 Build and static checks

Verify:

- the file compiles with the supported Windows SDK and MSVC configuration;
- the entry-point symbol is the expected Unicode GUI symbol;
- the target is compiled once and linked into the production executable;
- no duplicate `wWinMain` or alternate process-entry implementation is linked;
- no non-Windows build accidentally compiles this Windows-only target;
- warning and runtime-library policies match the repository's canonical settings;
- the public host declaration is self-contained for the entry-point translation unit.

### 10.4 Evidence labels

Use these terms precisely:

| Label | Meaning |
|---|---|
| Implemented | The behavior is present in source |
| Integrated | The production executable links and calls the owning contract |
| Built | The named target compiled successfully in a stated toolchain |
| Tested | The named test executable was actually run |
| Verified | An observable result supports the specific claim |
| Not run | No execution occurred |
| Blocked | A concrete prerequisite prevented execution |
| Planned | The behavior is a target requirement only |

A passing entry-point test does not prove that the native window, message loop, command routing, rendering, editor workspaces, or full application lifecycle work. Those require their own host and module integration tests.

## 11. Explicit non-goals

`WinMain.cpp` must not own or implement:

- the native main window, child windows, menus, accelerators, or message loop;
- application composition stages or service construction;
- project, asset, import, scene, world, runtime, rendering, audio, video, or capture behavior;
- editor panels, content browser, inspectors, command palette, or workspace UI;
- theme definitions, theme persistence, widget styling, or custom drawing;
- logging infrastructure, telemetry infrastructure, crash upload, or diagnostics storage;
- command authorization, plugin discovery, automation, or external process execution;
- generic dependency injection, service location, or global application state;
- a second COM lifecycle hidden inside the host or a reusable library.

Creator Studio/video editing and Audio Editor/Audio Mixer must remain separate workspaces. The process entry point merely starts one application process; it must not merge their windows, state, or lifecycles.

## 12. Maintainability requirements

- Keep the translation unit small enough that its entire lifecycle can be reviewed at a glance.
- Include only the host public header and the Windows/system headers actually required.
- Prefer explicit HRESULT handling and one obvious cleanup path.
- Avoid static initialization with side effects.
- Avoid mutable global state.
- Avoid hidden retries of COM initialization.
- Avoid swallowing exceptions and returning success.
- Avoid duplicate error dialogs from both host and process boundary for the same failure.
- Keep comments focused on non-obvious invariants rather than restating each line.
- Do not introduce abstractions unless they create a real test seam or own a real resource.
- Keep this document synchronized with the actual process-entry signature, COM policy, target graph, and executed tests.

## 13. Acceptance checklist

- [ ] The Windows Unicode GUI entry point has the correct ABI and signature.
- [ ] The GUI thread enters the required STA before host invocation.
- [ ] Both `S_OK` and `S_FALSE` are treated as successful COM initialization.
- [ ] Failed COM initialization prevents host invocation.
- [ ] Every successful COM initialization is balanced exactly once.
- [ ] The host is invoked exactly once.
- [ ] Original instance and show-command arguments are forwarded unchanged.
- [ ] The host's return value is preserved unchanged.
- [ ] Escaping exceptions cannot cross the process-entry ABI.
- [ ] Failure notification is best-effort and cannot interrupt cleanup.
- [ ] COM remains initialized until host teardown is complete.
- [ ] No editor/domain implementation leaks into the entry-point translation unit.
- [ ] The CMake target compiles this source exactly once and links it into the GUI executable.
- [ ] Real Windows integration tests cover normal, failure, and exception paths.
- [ ] Build/test/runtime claims are backed by recorded evidence.
- [ ] No GitHub Actions/workflow is triggered automatically as a side effect of a push.

## 14. Canonical neighboring contracts

- Public host API: `WindowsEditorHost/include/GPlatform/Editor/WindowsEditorHost.hpp`
- Public host API specification: `WindowsEditorHost/include/GPlatform/Editor/WindowsEditorHost.hpp.md`
- Native host implementation: `WindowsEditorHost/src/WindowsEditorHost.cpp`
- Native host specification: `WindowsEditorHost/src/WindowsEditorHost.cpp.README.md`
- Host module overview: `WindowsEditorHost/README.md`
- Host target graph: `WindowsEditorHost/CMakeLists.txt`
- Host build specification: `WindowsEditorHost/CMakeLists.README.md`
- Entry-point integration test: `WindowsEditorHost/tests/Integration/WindowsEditorHostEntryPointTests.cpp`
- Entry-point test target: `WindowsEditorHost/tests/Integration/CMakeLists.txt`
- Application lifecycle contract: `ApplicationComposition/README.md`
- Application composition API: `ApplicationComposition/include/GPlatform/Editor/ApplicationCompositionRoot.hpp`
- Level ownership contract: `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`
- Level 10 product contract: `Levels/Level_10_Studio_Interface_and_User_Experience/README.md`

**Canonical implementation:** `Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/src/WinMain.cpp`

**Canonical specification:** `Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/src/WinMain.cpp.README.md`
