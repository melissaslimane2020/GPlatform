# WindowsEditorHostEntryPointTests.cpp — Process Entry-Point Integration Test Contract

> **Document type:** normative test architecture, behavior, lifecycle, failure, security, build, and verification specification.
>
> **Status:** this document defines what this test suite is required to prove. It is not a claim that every scenario is currently implemented or that the suite has been built or executed. Distinguish source inspection, implementation, integration, build, execution, and verified behavior in every report.

## 1. Purpose and ownership

`WindowsEditorHostEntryPointTests.cpp` is the integration-test boundary for the Windows GUI process entry point owned by Level 10. Its job is to exercise the **real production entry-point translation unit** while controlling the host hand-off so that process bootstrap behavior can be tested deterministically without creating the complete Studio UI.

Canonical source under test:

```text
Levels/Level_10_Studio_Interface_and_User_Experience/
  WindowsEditorHost/
    src/WinMain.cpp
    include/GPlatform/Editor/WindowsEditorHost.hpp
    tests/Integration/
      CMakeLists.txt
      WindowsEditorHostEntryPointTests.cpp
      README.md
```

The production entry point is `wWinMain` in `WindowsEditorHost/src/WinMain.cpp`. It initializes the GUI thread's COM apartment as STA, calls `GPlatform::Editor::RunWindowsEditorHost`, contains exceptions escaping that call, balances successful COM initialization, and returns the host result.

The test must validate that boundary—not reimplement it, not test a second copy of its logic, and not claim to validate the entire editor host.

### 1.1 What this test owns

- The observable contract of the production `wWinMain` implementation.
- The order and count of the hand-off to `RunWindowsEditorHost`.
- Exact forwarding of the process instance and show-command values.
- The COM apartment state visible to the host at hand-off.
- Propagation of the host's return value.
- Restoration of the calling test thread's COM initialization state after return.
- Failure and exception behavior at the process boundary, when the relevant test seams are available.

### 1.2 What this test does not own

- Window class registration, HWND creation/destruction, menus, accelerators, focus, or message dispatch.
- The Windows message loop and its quit-message semantics.
- ApplicationComposition stage registration, startup ordering, rollback, or service shutdown.
- Project, asset, scene, runtime, rendering, audio, timeline, video, capture, theme, or command implementations.
- End-to-end usability of the Studio or correctness of individual editor panels.
- COM behavior on arbitrary worker threads.

Those behaviors require tests at their owning host, composition, or domain boundaries. A passing entry-point test is not evidence for them.

## 2. Architectural position and dependency direction

The intended process boundary is:

```text
Windows GUI process
  |
  v
wWinMain (WinMain.cpp)
  |  initialize COM STA
  |  preserve process arguments
  v
RunWindowsEditorHost(instance, showCommand)
  |
  +--> ApplicationCompositionRoot
  |      initialize application services in dependency order
  |      roll back completed stages on startup failure
  |      shut down in reverse order
  |
  +--> native host windows and message loop
  |
  v
host result
  |
  v
CoUninitialize
  |
  v
return process result to Windows
```

The test replaces only the host hand-off implementation with a controlled test definition of `GPlatform::Editor::RunWindowsEditorHost`. It must still link and execute the production `WinMain.cpp` implementation through `GPlatform::WindowsEditorHostEntryPoint`.

The test must not:
- compile a copied or rewritten version of `wWinMain`;
- link the full `WindowsEditorHost.cpp` implementation just to test process bootstrap;
- initialize the complete editor composition root;
- create real application windows as a prerequisite for verifying argument forwarding;
- modify production behavior through test-only macros unless the seam is narrowly scoped, explicit, and separately reviewed;
- introduce a second production owner for the process entry point.

The test executable and production executable must each have exactly one intended process-entry implementation for their respective link model. The test executable calls `wWinMain` directly from its own test driver; it does not become a second Windows GUI application.

## 3. Production behavior that must be proven

### 3.1 COM STA initialization precedes host invocation

Before the host callback is entered, the calling GUI/test thread must have a COM apartment of type `APTTYPE_STA`.

The test must inspect COM state from inside the host stub, not merely before or after `wWinMain`. This establishes ordering: the host observes the required apartment at the exact hand-off boundary.

The production implementation uses:

```cpp
CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)
```

The result must be interpreted using HRESULT semantics:

| Result | Meaning | Required action |
|---|---|---|
| `S_OK` | COM initialized successfully | Invoke host; later balance with one `CoUninitialize` |
| `S_FALSE` | COM was already initialized compatibly; this call still succeeded | Invoke host; later balance this successful call with one `CoUninitialize` |
| Failed HRESULT | Required apartment was not established | Do not invoke host; do not call `CoUninitialize` for this failed call |

A nonzero HRESULT is not automatically a failure: `S_FALSE` is successful. Tests must not encode the incorrect assumption that only `S_OK` is success.

### 3.2 Exactly-once host hand-off

After successful COM initialization, `RunWindowsEditorHost` must be invoked exactly once.

The test must count calls and assert:
- one call on the normal path;
- no call when COM initialization fails;
- no retry after a host failure or exception;
- no duplicate call caused by cleanup or notification logic.

The host callback is synchronous in this contract. `wWinMain` must not return while the host call is still active.

### 3.3 Exact process argument forwarding

The `HINSTANCE` and `showCommand` values received by `wWinMain` must be forwarded unchanged to `RunWindowsEditorHost`.

Use deliberately distinctive test values so accidental substitution with `nullptr`, a global instance, a default show state, or a transformed value is detectable. A synthetic opaque handle may be used only as a value that the stub records and compares; it must never be dereferenced or passed to an operating-system API.

The legacy previous-instance and command-line parameters remain part of the Win32 ABI. If they acquire product behavior later, their contract must be specified and tested separately rather than silently broadening this suite.

### 3.4 Exact host-result propagation

If the host returns normally, `wWinMain` must return the exact integer supplied by the host. It must preserve:
- success values;
- nonzero application failure values;
- any documented host exit code without normalization or accidental truncation.

The test must include more than one representative result, including a nonzero value and a zero value. The host result must not be replaced by a generic success/failure constant on a normal return.

### 3.5 Balanced COM lifetime

The COM apartment must remain active throughout the synchronous host call and until the host has completed its own teardown.

After `wWinMain` returns, the test thread must be in the same COM initialization state it had before the call. For a test process/thread that began uninitialized, `CoGetApartmentType` should report `CO_E_NOTINITIALIZED` after return.

The invariant is one matching `CoUninitialize` for every successful `CoInitializeEx` call made by this entry-point invocation, including `S_FALSE`; there must be no uninitialization for a failed call.

Tests that begin with COM already initialized must account for COM's per-thread initialization count and must not mistake a still-active outer apartment for a leak from the entry point. Such cases should be isolated in dedicated test cases or child processes with explicit setup/teardown.

### 3.6 Exception containment

No C++ exception may escape the Windows process-entry boundary.

If the host throws:
- the exception must be contained by `wWinMain`;
- the process result must remain nonzero;
- the COM apartment must still be balanced;
- the host must not be invoked again;
- a best-effort error notification must not prevent cleanup or change failure into success.

Test both a standard exception and a non-standard exception. The test must not depend on the exact localized text of a message box. A narrow notification seam or a subprocess-based observation strategy is preferable to blocking interactive UI in automated tests.

### 3.7 COM initialization failure

A deterministic failure test must prove that a failed `CoInitializeEx` result prevents the host call and does not trigger a matching `CoUninitialize` for the failed call.

Do not rely on an uncontrolled machine state to produce this failure. Use a narrowly scoped COM initialization seam or an isolated process/thread setup that deterministically produces the required HRESULT. Retain at least one test against real Windows COM behavior so the seam does not become the only evidence.

An incompatible pre-existing apartment (for example, `RPC_E_CHANGED_MODE`) must be handled as a failed initialization for this STA contract.

## 4. Test harness and isolation requirements

### 4.1 Host stub

The test supplies a controlled definition of:

```cpp
namespace GPlatform::Editor
{
    int RunWindowsEditorHost(HINSTANCE instance, int showCommand);
}
```

The stub records:
- invocation count;
- received instance;
- received show command;
- COM apartment type observed during the call;
- configured return value or configured exception;
- optionally, an ordered event trace for setup, host entry, host exit, and post-entry-point assertions.

The stub must be deterministic and must not open windows, start background threads, initialize the editor, or depend on project files.

The production entry-point library remains the code under test. The stub is only the dependency at the public hand-off boundary.

### 4.2 Test state isolation

Any state used to record calls or configure outcomes must be reset before each test case. Assertions must not depend on test execution order.

Prefer a fixture or a small scoped test-state object over unrelated mutable globals. If the test framework or link arrangement requires namespace-scope state, document why it is safe and reset every field before each invocation.

Tests must be serial unless each case runs in an isolated process/thread and owns its COM apartment independently. Do not run multiple cases concurrently against shared counters or shared COM state.

### 4.3 Calling convention and symbol identity

The declaration of `wWinMain` in the test driver must match the production Windows ABI exactly:
- `WINAPI`;
- `HINSTANCE` parameter types;
- `PWSTR` command-line type;
- integer show command;
- Unicode GUI entry-point spelling.

Avoid duplicate declarations with subtly different calling conventions or parameter types. Keep the declaration close to the test invocation and explain that the test calls the production symbol directly.

### 4.4 Avoiding false positives

The suite must fail if:
- the host stub is never reached on a path that should reach it;
- the host is reached before STA initialization;
- the host is reached more than once;
- an argument is changed;
- the return value is changed;
- COM remains initialized after a previously uninitialized caller returns;
- COM is uninitialized before host completion;
- an exception escapes;
- a failure path invokes the host or reports success.

Do not treat process exit code zero as the only assertion. Every important invariant should have a direct observable assertion.

## 5. Required test matrix

The suite should grow to cover the following matrix. A case is complete only when it has an executable assertion and has actually been run in the declared environment.

| Area | Scenario | Required observation |
|---|---|---|
| Normal startup | COM initialization returns `S_OK` | Host called once; STA visible inside stub |
| Compatible existing apartment | COM initialization returns `S_FALSE` | Host called once; this invocation is balanced once |
| Argument forwarding | Distinct instance and show-command values | Exact values received by stub |
| Return propagation | Host returns zero | Entry point returns zero |
| Return propagation | Host returns a distinctive nonzero value | Exact value returned unchanged |
| Invocation | Successful startup | Exactly one host call |
| COM teardown | Caller began uninitialized | COM uninitialized after entry point returns |
| COM ownership | Caller began with a compatible outer initialization | Outer apartment remains valid after entry point balances its own initialization |
| COM failure | Initialization returns a failing HRESULT | Host not called; no uninitialization for failed call |
| Apartment mismatch | Existing incompatible apartment | Host not called; failure result returned |
| Host exception | Standard exception | Exception contained; nonzero result; COM balanced |
| Host exception | Non-standard exception | Exception contained; nonzero result; COM balanced |
| Cleanup ordering | Host blocks until test releases it | COM remains initialized while host is active |
| Notification | Error UI is suppressed or unavailable in test mode | Cleanup still occurs; failure remains failure |
| Repeatability | Independent sequential invocations | No stale counters or leaked apartment state |
| Linkage | Test links the production entry-point target | Real `WinMain.cpp` is exercised; no duplicate implementation |

The first seven normal-path observations are the minimum baseline. The remaining cases are required for a mature process-boundary suite. Do not describe planned cases as currently covered.

## 6. Relationship to adjacent production components

### 6.1 `WinMain.cpp`

This is the implementation under test. It owns:
- the GUI-thread STA initialization;
- the single call to `RunWindowsEditorHost`;
- process-boundary exception containment;
- the matching COM teardown;
- return of the host result.

Changes to the COM policy, entry-point signature, host function signature, exception behavior, or cleanup structure require corresponding updates to this test and this document.

### 6.2 `WindowsEditorHost.hpp`

This header declares the public hand-off:

```cpp
GPlatform::Editor::RunWindowsEditorHost(HINSTANCE instance, int showCommand)
```

The test stub must match this contract exactly. The header is the source of truth for the host function declaration; do not create a competing public API in the test directory.

### 6.3 `WindowsEditorHost.cpp`

This is the real native host implementation. It owns windows, dispatch, commands, and the message loop. The entry-point test intentionally substitutes only the host function so that it does not need to start the full UI.

A separate host integration suite must test the native host itself. This entry-point suite must never claim that it validates window creation, message-loop behavior, editor commands, rendering, or workspace lifecycle.

### 6.4 `ApplicationComposition`

ApplicationComposition owns ordered application-service initialization, rollback, and reverse-order shutdown. The entry-point test does not exercise those callbacks because it uses a host stub.

The full host integration suite should independently prove that composition is initialized before the message loop and shut down before COM teardown. That is a separate integration boundary.

### 6.5 CMake ownership

The owning integration CMake file is:

```text
WindowsEditorHost/tests/Integration/CMakeLists.txt
```

It defines:
- executable: `GPlatformWindowsEditorHostEntryPointTests`;
- source: `WindowsEditorHostEntryPointTests.cpp`;
- link dependency: `GPlatform::WindowsEditorHostEntryPoint`;
- CTest name: `GPlatform.WindowsEditorHost.EntryPoint`.

The test target must link the real production entry-point target. It must not compile `WinMain.cpp` a second time or compile a test-only copy of its implementation.

The owning `WindowsEditorHost/CMakeLists.txt` includes this integration directory only when `GPLATFORM_BUILD_TESTS` is enabled. Keep that opt-in boundary intact.

## 7. Build and execution contract

The supported editor build is Windows with the repository's declared MSVC/Windows SDK toolchain. The test must use the same compatible MSVC runtime policy as the production entry-point library.

Illustrative PowerShell commands from the repository root:

```powershell
cmake -S . -B build/windows-editor -A x64 -DGPLATFORM_BUILD_TESTS=ON
cmake --build build/windows-editor --config Debug --target GPlatformWindowsEditorHostEntryPointTests
ctest --test-dir build/windows-editor -C Debug -R "GPlatform.WindowsEditorHost.EntryPoint" --output-on-failure
```

These commands describe the intended local verification path; they are not evidence that a build or test has been run.

Build-system requirements:
- test creation remains gated by `GPLATFORM_BUILD_TESTS`;
- the CTest name remains unique and stable;
- the production entry-point library is the linked implementation;
- Unicode and Windows header definitions match the source contract;
- MSVC conformance and warning options are applied consistently;
- the test target uses the canonical MSVC runtime setting;
- generated files remain in the binary tree, not the source tree;
- unsupported non-Windows editor configurations fail at the owning product boundary;
- no test execution is triggered automatically by a source push.

Do not add a test framework dependency solely for one small executable if direct assertions remain clear and maintainable. If a framework is introduced later, it must be an existing approved project dependency or a deliberately declared dependency with reproducible acquisition and licensing.

## 8. Reliability, security, and maintainability

### 8.1 Determinism

- No sleeps or timing guesses for normal-path tests.
- Use synchronization primitives only when testing lifetime/order under a deliberately blocked host stub.
- No network, filesystem, registry, GPU, audio device, or user-profile dependency.
- No dependence on the developer's current desktop session beyond the required Windows COM runtime.
- Every test controls its own setup and cleanup.

### 8.2 Resource safety

- Every successful COM initialization made by a test case must be balanced.
- A test must not leave the calling thread in an unexpected apartment state.
- A test must not leave worker threads running.
- A failed assertion must not bypass fixture cleanup.
- Subprocess-based cases must have bounded execution time and reliable termination.
- The host stub must not retain borrowed handles or pointers beyond the invocation.

### 8.3 Security and privacy

- Use synthetic handles and values; do not include real user project paths or credentials.
- Do not log command-line contents or environment secrets.
- Do not expose raw exception text to automated logs without sanitization.
- Do not launch shell commands or external processes from the entry-point test.
- Do not weaken production exception or COM behavior merely to simplify a test.
- Keep any failure-notification seam internal to the test boundary.

### 8.4 Maintainability

- Keep each test focused on one contract.
- Use descriptive test names that identify the observable behavior.
- Centralize repeated COM setup/inspection only when doing so makes ownership clearer.
- Avoid a generic test framework or service container for this narrow boundary.
- Keep the host stub visibly separate from production implementation.
- Update this document when the entry-point signature, COM contract, build target, or actual test matrix changes.
- Never leave disabled assertions, placeholder tests, or fake passing outcomes.

## 9. Evidence and reporting rules

Use these terms precisely:

| Term | Meaning |
|---|---|
| Specified | A requirement is documented here |
| Implemented | The corresponding behavior exists in source |
| Integrated | The test executable links the production entry-point target |
| Configured | CMake generated the named target and CTest registration |
| Built | The named target compiled successfully in a stated toolchain/configuration |
| Executed | The test process actually ran |
| Passed | The executed assertions completed successfully |
| Verified | The observed result supports the exact claim being made |
| Not run | No execution occurred |
| Blocked | A concrete prerequisite prevented execution |
| Planned | The case is a requirement but is not yet implemented |

A source file, target declaration, or CTest registration does not prove a passing test. A passing test does not prove the full Windows editor works. Record the exact configuration, command, test name, and observed result for every execution claim.

## 10. Current source baseline — observations, not acceptance

The current `WindowsEditorHostEntryPointTests.cpp` source was inspected as a baseline. It:
- defines a test host stub returning a distinctive constant result (`37`);
- records the received `HINSTANCE` and show command;
- counts host invocations;
- checks from inside the stub that the current apartment is STA;
- calls the production `wWinMain` symbol with a synthetic instance and `SW_SHOW`;
- asserts one invocation, exact argument forwarding, the expected return value, and STA visibility;
- checks that the calling thread is no longer initialized with COM after the entry point returns.

This is useful normal-path coverage of the real entry-point translation unit. It is not, by itself, coverage of all cases in the matrix above.

In particular, the current single-path test does not establish:
- behavior when `CoInitializeEx` fails;
- the `S_FALSE` initialization path;
- preservation of a pre-existing compatible COM initialization count;
- a host return value of zero;
- multiple distinct host result values;
- standard or non-standard host exceptions;
- notification failure behavior;
- an incompatible pre-existing apartment;
- repeated independent test invocations;
- behavior while the host is still active and teardown has not begun.

These are coverage boundaries, not claims that the production implementation necessarily fails those scenarios. Add tests only with deterministic seams or isolated process/thread arrangements that preserve the real production entry-point code.

## 11. Acceptance checklist

### Production contract
- [ ] The test invokes the real production `wWinMain` implementation.
- [ ] STA is established before host invocation.
- [ ] `S_OK` and `S_FALSE` are both treated as successful COM initialization.
- [ ] Failed COM initialization prevents host invocation.
- [ ] The host is called exactly once on a successful initialization path.
- [ ] Instance and show-command arguments are forwarded unchanged.
- [ ] Host return values are propagated unchanged.
- [ ] Exceptions cannot escape the process-entry boundary.
- [ ] Every successful COM initialization is balanced exactly once.
- [ ] No uninitialization is performed for a failed COM initialization.
- [ ] COM remains active until the host returns.

### Test quality
- [ ] Test state is reset and cases are order-independent.
- [ ] COM tests account for pre-existing apartment state.
- [ ] Failure cases are deterministic and do not depend on machine accidents.
- [ ] Assertions directly observe each required invariant.
- [ ] No real editor window or domain service is required.
- [ ] No placeholder, disabled, or fabricated test result remains.
- [ ] Test execution is bounded and leaves no worker or COM state behind.

### Build and evidence
- [ ] Test target links `GPlatform::WindowsEditorHostEntryPoint`.
- [ ] CTest registration is opt-in and uniquely named.
- [ ] Production entry-point source is not duplicated in the test target.
- [ ] Windows/MSVC configuration and CRT are compatible.
- [ ] The named target has been built in the declared configuration.
- [ ] The CTest has actually been executed.
- [ ] Results are reported with exact evidence and no broader claims.

## 12. Canonical references

- Production entry point: `../src/WinMain.cpp`
- Public host declaration: `../include/GPlatform/Editor/WindowsEditorHost.hpp`
- Native host implementation: `../src/WindowsEditorHost.cpp`
- Host architecture: `../README.md`
- Host build contract: `../CMakeLists.README.md`
- Integration test build: `CMakeLists.txt`
- Process entry-point contract: `../src/WinMain.cpp.README.md`
- Application lifecycle contract: `../../ApplicationComposition/README.md`
- Level 10 architecture: `../../README.md`

---

**Normative conclusion:** this suite must provide repeatable, observable evidence that the Windows process entry point establishes and releases its COM apartment correctly, delegates exactly once, preserves the operating-system inputs and host result, and contains failures safely. It is deliberately a narrow process-boundary integration test—not a substitute for native host, application-composition, or editor end-to-end testing.
