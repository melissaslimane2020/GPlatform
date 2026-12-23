# WindowsEditorHost Integration Tests — CMake Contract

> **Document type:** normative architecture, CMake integration, test-ownership, reliability, and verification specification for `tests/Integration/CMakeLists.txt`.
>
> **Status semantics:** this document defines the required target state and the guarantees this test-registration file must preserve. It is not evidence that every described test exists, builds, runs, or passes. Report implementation, registration, build, execution, and verification as separate facts.

## 1. Purpose

This CMake file is the integration-test build boundary for the Level 10 Windows Editor Host. Its job is to turn real, independently meaningful host integration test sources into test executables, link them to the production host contracts they exercise, apply the repository's Windows/MSVC policy, and register deterministic tests with CTest.

It must remain a declarative test-registration file. It must not implement application behavior, contain test logic, construct editor services, duplicate production source files, or silently configure unrelated modules.

Canonical location:

```text
Levels/
  Level_10_Studio_Interface_and_User_Experience/
    WindowsEditorHost/
      CMakeLists.txt
      src/
        WinMain.cpp
        WindowsEditorHost.cpp
      tests/
        Integration/
          CMakeLists.txt
          WindowsEditorHostEntryPointTests.cpp
          CMakeLists.README.md
```

The owning module includes this directory only when `GPLATFORM_BUILD_TESTS` is enabled. The repository root owns the global opt-in and calls `enable_testing()`; this subdirectory registers its tests with `add_test()` and must not independently override the repository-wide test policy.

## 2. Architectural position

The test boundary verifies the real contracts between the Windows process entry point, the native editor host, and (in separately scoped suites) application composition. It does not replace those owners.

| Concern | Production owner | What this integration suite may verify |
|---|---|---|
| GUI process entry point and COM bootstrap | `WindowsEditorHost/src/WinMain.cpp` and `GPlatformWindowsEditorHostEntryPoint` | STA initialization, exactly-once host hand-off, argument forwarding, exit-result propagation, exception containment, balanced COM lifetime |
| Native windows, HWND ownership, message dispatch and message loop | `WindowsEditorHost/src/WindowsEditorHost.cpp` | Host startup/teardown and observable Win32 lifecycle behavior through a controlled Windows test harness |
| Application service composition | Level 10 `ApplicationComposition` | Composition hand-off only where a real host integration path is exercised; detailed stage lifecycle remains owned by its own tests |
| Project, assets, scenes, runtime, rendering, audio, video and capture | Their owning levels | Only the host-facing integration boundary; never re-test or duplicate their internal implementations here |
| Menus, commands, editor panels and workspace presentation | Owning Level 10 modules and Level 11 command contracts | Native host routing and forwarding to the appropriate owner, not domain implementation |
| CMake test registration | This file | Target existence, production linkage, CTest discovery, configuration gating and test labels/properties |

The dependency direction is from the test executable to the production target. Production targets must never depend on this test directory, its mocks, or its test-only compile definitions.

Creator Studio/video editing and Audio Editor/Audio Mixer remain distinct workspaces. Host tests may verify independent activation and routing when a dedicated scenario exists, but must not introduce a merged test fixture that accidentally shares their mutable editor state.

## 3. Current integration boundary and target identity

The production module exposes the isolated process-entry library:

- Build target: `GPlatformWindowsEditorHostEntryPoint`
- Public alias: `GPlatform::WindowsEditorHostEntryPoint`
- Production source: `WindowsEditorHost/src/WinMain.cpp`

The integration executable currently registered for this boundary is:

- Build target: `GPlatformWindowsEditorHostEntryPointTests`
- CTest name: `GPlatform.WindowsEditorHost.EntryPoint`
- Test source: `WindowsEditorHost/tests/Integration/WindowsEditorHostEntryPointTests.cpp`

The test must link the real `GPlatform::WindowsEditorHostEntryPoint` target. A test double may replace the host function at the declared hand-off seam, but the real `WinMain.cpp` implementation must remain the code under test. Do not compile a copied or rewritten version of the entry point into the test executable.

The existing entry-point scenario observes the COM apartment from inside the host hand-off, checks that the instance and show-command arguments are forwarded, checks exactly one invocation and the returned result, then verifies that the test thread is no longer initialized in COM after the entry point returns. These are narrow entry-point assertions; they do not prove that a real editor window, message loop, command route, or complete application startup works.

## 4. Test suite taxonomy and ownership

Integration tests should be split by externally observable contract, not accumulated into one oversized executable. Add a target only when its source implements a real, deterministic scenario and has a clear production owner.

### 4.1 Process entry-point integration

The entry-point suite must verify:

- the real Unicode GUI entry-point implementation is linked;
- COM STA is established before the host callback is entered;
- the host callback is invoked exactly once after successful COM initialization;
- the original `HINSTANCE` and show-command values are forwarded unchanged;
- the host's exact integer return value is propagated, including zero and nonzero values;
- successful COM initialization is balanced before control returns to the caller;
- a host exception is contained at the process boundary and cannot escape through the Windows entry-point ABI;
- a failed COM initialization prevents host invocation and does not cause an unmatched `CoUninitialize`;
- successful `S_FALSE` initialization is treated as success and balanced just like `S_OK`;
- repeated test invocations do not leave the calling thread in an unexpected apartment state.

COM failure injection must be deterministic. Use a narrow, explicit seam or a dedicated child-process harness for incompatible-apartment and initialization-failure cases. Do not rely on machine-specific ambient COM state or nondeterministic global interference.

### 4.2 Native host lifecycle integration

A separately owned host lifecycle suite should exercise the real host implementation with controlled Win32 dependencies where practical:

- window-class registration and unregistration;
- main-window creation, initialization and destruction;
- partial startup failure and rollback of resources already acquired;
- close requests, cancellation, quit messages and normal shutdown;
- message-loop termination and exit-code mapping;
- prevention of duplicate host startup where the product contract forbids it;
- child-window ownership and deterministic destruction order;
- callbacks, timers, posted messages and asynchronous completions after a window begins closing;
- cleanup when window creation, registration, or a required platform service fails.

A test seam may substitute external services, but it must not bypass the host lifecycle code that the scenario claims to verify.

### 4.3 Message dispatch and command-routing integration

Where these contracts are implemented by the host, tests should verify:

- dispatch of relevant Win32 messages to the correct host/window owner;
- menu, accelerator, toolbar and keyboard command routing convergence on the canonical command contract;
- focus and active-window context selection;
- disabled/unavailable command behavior;
- command forwarding to the owning service without duplicating domain behavior;
- close, cancel and confirmation paths for destructive actions;
- no command execution after the owning window or application context has been invalidated.

Do not make tests depend on arbitrary sleeps, screen coordinates, localized captions, or timing assumptions. Prefer message-driven synchronization, explicit barriers, stable command identifiers and observable state.

### 4.4 Application-composition boundary

ApplicationComposition owns stage registration, dependency-ordered initialization, rollback and reverse-order shutdown. Its detailed lifecycle tests belong in that module.

WindowsEditorHost integration tests may verify that the host delegates to the composition root at the correct lifecycle point and that a composition failure prevents the UI from entering a falsely ready state. They must not copy composition stage logic or create a second composition registry.

### 4.5 Platform and desktop interaction tests

Tests requiring a real desktop session, display server, interactive window station, GPU, audio device, shell, or user profile must be explicitly categorized and gated by their real prerequisites. They must not be mixed into a fast, deterministic entry-point test.

A headless or service-level test must not be reported as proof of visible UI correctness. A UI automation test must record the Windows version, display/session prerequisites, resolution and scale where relevant, and whether a real interactive desktop was used.

## 5. CMake target contract

### 5.1 Target naming and uniqueness

Every test executable must have a unique, stable target name prefixed with the owning module, for example:

- `GPlatformWindowsEditorHostEntryPointTests`
- `GPlatformWindowsEditorHostLifecycleTests`
- `GPlatformWindowsEditorHostMessageLoopTests`
- `GPlatformWindowsEditorHostCommandRoutingTests`

CTest names should be stable, namespaced and descriptive, for example:

- `GPlatform.WindowsEditorHost.EntryPoint`
- `GPlatform.WindowsEditorHost.Lifecycle`
- `GPlatform.WindowsEditorHost.MessageLoop`
- `GPlatform.WindowsEditorHost.CommandRouting`

A target or CTest name must be defined once in the configured build graph. Do not reuse another module's target name or register the same executable under multiple names merely to inflate the apparent test count.

### 5.2 Source ownership

Use explicit source lists. Each source must exist and be owned by this suite or be a deliberately shared test-support source with a clear owner.

- Do not use broad source globs.
- Do not compile `WinMain.cpp` directly into a test if the test is intended to exercise the entry-point library.
- Do not copy production source into a test target.
- Do not compile Level 1–9 implementation sources directly into a Level 10 test executable to bypass their targets.
- Do not add empty test files, placeholder targets, no-op tests, or tests that return success without checking an observable contract.
- Keep test support code small and scoped; promote genuinely reusable infrastructure to an explicitly owned test-support target rather than copying it across suites.

### 5.3 Linkage

Each executable must link the narrowest real production target that supplies the behavior under test.

For the entry-point suite, link `GPlatform::WindowsEditorHostEntryPoint`. Do not manually reproduce its include directories, source list, COM libraries, or compile definitions when those are already part of the production target's usage requirements.

For host-level suites, link the host-facing production target(s) exposed by WindowsEditorHost and only the service contracts needed for the scenario. Avoid linking the full application executable as a shortcut for obtaining symbols.

Keep test-only mocks and fixtures private to the test executable. A mock must not replace the production target itself.

### 5.4 Compile policy

The test targets must use the same language standard, Unicode policy, Windows header policy and compatible MSVC runtime as the production targets they link.

For the current Windows/MSVC contract:

- define `UNICODE` and `_UNICODE` where required;
- define `WIN32_LEAN_AND_MEAN` and `NOMINMAX` consistently with the production headers;
- use the repository's canonical `GPLATFORM_MSVC_RUNTIME_LIBRARY`;
- use the repository's supported warning level and conformance options;
- apply `GPLATFORM_ENABLE_WARNINGS_AS_ERRORS` consistently when enabled;
- avoid target-local settings that silently conflict with linked static libraries.

Compiler flags belong on the target compiling the source. Do not mutate global `CMAKE_CXX_FLAGS`, directory-wide definitions, or unrelated targets from this file.

### 5.5 Windows-only configuration

This suite exercises Win32/COM behavior and is Windows-only. It must be reached only from the WindowsEditorHost owner in a supported Windows desktop configuration.

Unsupported operating systems or toolchains must fail at the owning product boundary with an actionable message; this test file must not add misleading cross-platform stubs or silently skip required tests while reporting a complete suite.

If a future platform-neutral host contract is extracted, test it in its owning platform-neutral module. Keep Win32-specific scenarios here.

## 6. CTest registration and execution policy

The repository root owns the global test switch:

- `GPLATFORM_BUILD_TESTS` is opt-in and defaults OFF;
- the root enables CTest when tests are requested;
- WindowsEditorHost adds this subdirectory only under the global test option.

This file must register executable tests with `add_test(NAME ... COMMAND ...)`. It must not force `GPLATFORM_BUILD_TESTS` ON, change `BUILD_TESTING` globally, or call `enable_testing()` in a way that changes repository-wide policy.

CTest registrations should:

- use target-based commands (for example, `COMMAND GPlatformWindowsEditorHostEntryPointTests`) so CMake resolves the correct executable for multi-configuration generators;
- set an explicit working directory only when the test requires one;
- set meaningful labels such as `Integration;Windows;WindowsEditorHost` where the repository's reporting convention uses labels;
- set timeouts for tests that can block on OS resources or message loops;
- use serial execution only when a real shared OS resource makes parallel execution unsafe;
- define skip return codes only for documented optional prerequisites, never to hide a product defect;
- provide deterministic setup and cleanup for temporary files, registry state, windows, processes and other external resources;
- avoid network access and external services unless a test explicitly owns and documents that dependency.

A passing CTest registration is not evidence that the executable was built or run. Test reports must distinguish configuration, compilation, discovery and execution.

## 7. Reliability, isolation and determinism

Every test executable must leave the process and machine in a known state.

Required properties:

- Each test controls its own fixtures and does not rely on execution order.
- Each test cleans up COM initialization, windows, handles, registered classes, temporary resources, threads and callbacks.
- No test leaves a background thread or message loop running after completion.
- No test uses an unbounded wait.
- Timeouts and cancellation paths are explicit.
- Test doubles are deterministic and expose the failure being tested.
- Global mutable state is reset between scenarios or isolated in a child process.
- Parallel execution is safe by default; any exception is justified and scoped.
- Failure output identifies the failed contract without exposing secrets or private project data.
- A failed assertion returns a nonzero process result and a useful diagnostic.

Tests must not depend on the user's installed theme, current project, audio hardware, network connection, desktop coordinates or machine-specific paths unless the scenario explicitly validates that integration and declares the prerequisite.

## 8. Security and privacy

Integration tests must not weaken production security to make a scenario pass.

- Do not store real credentials, access tokens, user profile data or project secrets in fixtures.
- Use synthetic projects, synthetic paths and disposable test identities.
- Validate that untrusted command-line or project input is not executed as shell content.
- Do not create privileged registry or filesystem changes outside a disposable test scope.
- Avoid broad cleanup commands that could delete user data.
- Do not export environment variables or diagnostic payloads containing secrets into CTest logs.
- Keep crash dumps and artifacts opt-in, bounded and scrubbed.
- Verify that failure dialogs and diagnostics do not disclose sensitive paths or contents.

## 9. Test matrix and evidence

A mature Windows host integration suite should be validated against a declared matrix rather than one developer machine.

| Dimension | Required coverage policy |
|---|---|
| Configuration | Debug and Release; instrumented configuration where supported |
| Toolchain | Supported Visual Studio/MSVC and Windows SDK versions |
| Architecture | Each architecture explicitly declared as supported |
| Test option | Tests OFF and ON |
| Startup | Normal startup, COM failure, host failure, exception |
| Lifetime | Normal close, partial startup rollback, repeated startup/shutdown where supported |
| Message loop | Normal quit, error exit, close/cancel and posted completion |
| Display | Resize, DPI/scale and multi-monitor cases when the host claims support |
| Concurrency | Delayed callbacks, worker completion during shutdown and cancellation |
| Failure recovery | Failed window creation, service startup failure and cleanup |
| Security | Untrusted input boundaries, path handling and diagnostic redaction |

The suite should include focused Unit tests for pure logic in the owning modules, Integration tests for real target boundaries, and dedicated Stress/FailureRecovery/Security suites only where the corresponding behavior exists. Do not place a label on an executable as a substitute for implementing the relevant test.

### Evidence vocabulary

| Term | Meaning |
|---|---|
| Implemented | The behavior exists in production or test source |
| Registered | CMake exposes the test to CTest |
| Configured | CMake successfully generated the requested build graph |
| Built | The named executable compiled and linked in the stated toolchain/configuration |
| Discovered | CTest listed the registered test |
| Executed | The test process actually ran |
| Passed | The process completed successfully and all assertions passed |
| Verified | The specific observable contract is supported by captured evidence |
| Not run | No execution occurred |
| Blocked | A concrete prerequisite prevented execution |
| Planned | The requirement is a target state, not an implemented test |

A single passing entry-point test does not prove the entire Windows Editor Host, the full Level 10 interface, application composition, rendering, audio, video, project workflows or production deployment.

## 10. Build and test workflow

Run these commands from the repository root in a supported Windows/MSVC developer environment. The generator, architecture and SDK must match the machine's installed toolchain.

Configure with tests enabled:

```powershell
cmake -S . -B build/windows-editor-tests -A x64 -DGPLATFORM_BUILD_TESTS=ON
```

Build the entry-point integration target:

```powershell
cmake --build build/windows-editor-tests --config Debug --target GPlatformWindowsEditorHostEntryPointTests
```

Discover and execute the registered host integration tests:

```powershell
ctest --test-dir build/windows-editor-tests -C Debug -R "GPlatform\\.WindowsEditorHost\\." --output-on-failure
```

Run the full configured test suite when appropriate:

```powershell
ctest --test-dir build/windows-editor-tests -C Debug --output-on-failure
```

Also configure a production graph with tests disabled to prove that test sources and test-only dependencies do not leak into the production build:

```powershell
cmake -S . -B build/windows-editor-production -A x64 -DGPLATFORM_BUILD_TESTS=OFF
cmake --build build/windows-editor-production --config Release --target GPlatform
```

These commands are verification instructions, not results. Record the exact generator, compiler, Windows SDK, configuration, command, exit code and relevant output for every claimed build or test result.

Do not trigger GitHub Actions, dispatch workflows, or rerun CI as a side effect of pushing documentation or source changes. Workflow execution remains a deliberate manual action by the repository owner.

## 11. CMake maintenance rules

Keep this file small enough that a reviewer can see the complete test target graph.

- Prefer explicit `add_executable`, `target_link_libraries`, `target_compile_definitions`, `target_compile_options`, `set_property` and `add_test` declarations.
- Use target names, not raw paths to generated executables, in CTest commands.
- Do not use source globs.
- Do not modify production target properties from the test directory.
- Do not repeat include roots or compile definitions already exported by the linked production target.
- Do not add libraries speculatively; link only dependencies required by the test source and its real production target.
- Keep warning-as-error and CRT behavior consistent with repository policy.
- Avoid hidden configure-time side effects, downloads, generated source-tree files and network access.
- Keep CMake comments synchronized with the target graph.
- If repeated test policy becomes substantial, extract a narrowly scoped helper owned by the repository's CMake infrastructure; do not introduce a generic framework for one or two targets.
- Preserve clear configuration failures when a required production target is absent.

## 12. Intended growth path

The integration directory may grow as real host contracts become independently testable:

```text
tests/Integration/
  CMakeLists.txt
  WindowsEditorHostEntryPointTests.cpp
  WindowsEditorHostLifecycleTests.cpp
  WindowsEditorHostMessageLoopTests.cpp
  WindowsEditorHostCommandRoutingTests.cpp
  WindowsEditorHostWindowLifetimeTests.cpp
  WindowsEditorHostCompositionBoundaryTests.cpp
```

This is a possible ownership map, not a requirement to create empty files or placeholder executables. Add each test source only when it has a meaningful scenario, deterministic setup/teardown, a production target to exercise and an executable assertion.

If a suite grows beyond a coherent integration boundary, split it into a dedicated directory with a clear CMake owner (for example, `tests/FailureRecovery` or `tests/Security`) and include it deliberately from the owning module. Do not turn this Integration CMake file into a repository-wide test registry.

## 13. Change acceptance checklist

- [ ] The directory is added only when `GPLATFORM_BUILD_TESTS` is enabled by the owning module.
- [ ] The root remains the owner of global CTest enablement and test options.
- [ ] Every test executable has one owner and a unique target name.
- [ ] Every CTest name is stable, descriptive and unique.
- [ ] The real production target is linked for the behavior under test.
- [ ] The real entry-point source is tested without copying its implementation.
- [ ] Test sources contain executable assertions, not placeholders.
- [ ] Test dependencies are private and do not leak into production.
- [ ] Windows definitions, compiler policy and CRT are compatible with production.
- [ ] COM, HWND, message-loop and asynchronous lifetimes are cleaned up deterministically.
- [ ] Failure paths are tested without nondeterministic machine-wide manipulation.
- [ ] CTest commands work with multi-configuration generators.
- [ ] Tests are absent from the production-only graph.
- [ ] CMake configure, build, discovery and execution evidence is recorded separately.
- [ ] No test claims coverage beyond the behavior it actually exercises.
- [ ] No workflow is triggered automatically by a repository push.

## 14. Non-goals

This file does not implement:

- the Windows process entry point or COM lifecycle;
- native window creation, procedures or message-loop behavior;
- application service composition or domain services;
- editor panels, workspace state, theme rendering or widget behavior;
- project/asset/scene/runtime/rendering/audio/video/capture algorithms;
- a mock application that substitutes for the real host;
- a CI workflow or automatic workflow trigger;
- a claim that a target is built or a test has passed merely because it is registered.

Those responsibilities remain with their production owners and their dedicated test suites.

## 15. Related contracts

- `../CMakeLists.txt` — production host, entry-point target and conditional test-subdirectory inclusion.
- `../README.md` — Windows Editor Host responsibility and integration boundary.
- `../src/WinMain.cpp.README.md` — process entry, COM STA, exception containment and exit-result contract.
- `../include/GPlatform/Editor/WindowsEditorHost.hpp.md` — public host hand-off API.
- `../../ApplicationComposition/README.md` — application service initialization, rollback and reverse shutdown.
- Repository root `CMakeLists.txt` — global test option and CTest enablement.
- `.gplatform-agent/03_ARCHITECTURE_AND_ENGINEERING_STANDARDS.md` — repository-wide ownership and evidence standards.

---

**Normative conclusion:** this CMake file must make the Windows Editor Host integration tests discoverable, reproducible, isolated and linked to the real production contracts. It must never confuse test registration with implementation, successful compilation with runtime correctness, or one narrow entry-point test with proof of the complete Windows editor.
