# WindowsEditorHost — CMake Build Contract

> **Document type:** normative architecture and build-system specification for
> WindowsEditorHost/CMakeLists.txt.
>
> This document defines the intended target state. It is not a claim that every
> requirement below is already implemented, built, installed, or tested.
> Implementation status must be established from source and executable evidence.

## 1. Purpose and ownership

WindowsEditorHost/CMakeLists.txt is the Level 10 build-graph boundary for the
Windows Studio application. It assembles the process entry point, native host,
Level 10 presentation modules, and application composition into the supported
Windows desktop executable.

Its responsibility is to declare targets, interfaces, platform requirements,
and dependency relationships. It must not duplicate another system's
implementation, compile foreign source files as a shortcut around their owner,
or become a repository-wide dependency registry.

The intended production outputs are:

| Target | Contract |
|---|---|
| GPlatform | Windows GUI application executable |
| GPlatform::Editor | Canonical executable alias |
| GPlatformWindowsEditorHostEntryPoint | Isolated process-entry implementation |
| GPlatform::WindowsEditorHostEntryPoint | Canonical entry-point library alias |

The entry point is src/WinMain.cpp. The native host implementation is
src/WindowsEditorHost.cpp and exposes
GPlatform::Editor::RunWindowsEditorHost through the public host header.

The process entry point performs process/platform setup and delegates. The
host owns native window registration and lifetime, message dispatch, command
routing, and the Windows message loop. Application service lifecycle belongs
to ApplicationComposition.

## 2. Architectural position and ownership

Level 10 is the presentation and interaction layer over systems owned by
other levels. It composes those systems through public contracts; it does not
become their source of truth.

| Domain | Authoritative owner | Host responsibility |
|---|---|---|
| Runtime primitives, events, diagnostics | Level 1 | Consume public infrastructure contracts |
| Projects, assets, import and persistence | Level 2 | Present workflows and forward user intent |
| Scenes and world state | Level 3 | Present scene workflows through owning APIs |
| Rendering devices and backends | Level 5 | Coordinate viewport/presentation contracts |
| Runtime execution | Level 6 | Coordinate lifecycle, not reimplement runtime |
| Audio engine and workstation behavior | Level 7 | Open the separate Audio Editor and call audio services |
| Timeline, playback and video composition | Level 8 | Present video workflows through owning modules |
| Screen capture | Level 9 | Present capture workflows, not implement capture |
| Studio windows and application composition | Level 10 | Own host integration and presentation |
| Commands and automation | Level 11 | Route actions through authorized command contracts |

The dependency direction is one-way: the host may depend on public interfaces
from owning levels; those levels must not depend on the Windows host.

Creator Studio/video editing and Audio Editor/Audio Mixer are separate
workspaces. Linking their production targets into one executable does not
authorize a merged visual interface, shared mutable UI state, or coupled
workspace lifecycles. The host opens and coordinates them independently.

## 3. Required target graph

### 3.1 Process entry-point library

The entry-point library must:

- compile src/WinMain.cpp exactly once;
- publish the host header include root needed by its consumers;
- expose the GPlatform::WindowsEditorHostEntryPoint alias;
- link only the Windows system libraries actually required by that translation
  unit;
- carry the Unicode and Windows header policy required by its source;
- remain independently linkable for entry-point integration testing.

It must not absorb window classes, editor panels, project workflows, or
application service ownership.

The entry point must initialize the required COM apartment before invoking
the host, distinguish COM failure from success, invoke the host exactly once,
forward process arguments unchanged, contain exceptions at the process
boundary, balance successful COM initialization on every exit path, and
return the host result without fabricating success.

### 3.2 Windows editor executable

The production application must be a Windows GUI executable with the
GPlatform::Editor alias. It links the entry-point library, the application
composition target, and the Level 10 and lower-level production targets whose
public services it consumes.

The executable must not compile another level's implementation source
directly when that implementation belongs to an owning production target.
For example, scene command processing, diagnostics windows, rendering,
project/asset services, timeline services, and audio behavior must be consumed
through their owning targets and public headers.

Directly compiling a source file into the executable is acceptable only when
the source is genuinely owned by the host boundary, no owning target already
provides it, its lifetime and visibility are appropriate, and the reason is
documented and tested. If a foreign implementation lacks a target, establish
the target in its owner rather than making the host compile the foreign file.

### 3.3 Level 10 modules

The host build may add the Level 10 modules it directly assembles, including
WorldEditorWindow, ThemeSystem, ThemeDesigner, ThemeProfilesRepository,
EditorUI, ApplicationComposition, and AudioEditorWindow.

Each subdirectory owns its production target, sources, include interfaces,
compile features, and private implementation dependencies. The host links
those targets; it does not repeat their source lists or private include paths.

Every module must be added exactly once in the configured build graph.
Root-level and nested add_subdirectory responsibilities must be deliberate.
Duplicate inclusion and competing target definitions are configuration errors.

## 4. Dependency declaration rules

### 4.1 Target-based dependencies

Use target_link_libraries for link dependencies, target_include_directories
for include visibility, target_compile_features for language requirements,
target_compile_definitions for required macros, and target properties for
platform/runtime settings.

Avoid directory-wide include_directories, link_directories, add_definitions,
and global compiler flags. They conceal missing dependencies and cause
unrelated targets to inherit accidental configuration.

### 4.2 Public and private visibility

A dependency is PUBLIC only when consumers need it to compile or link against
the target's public interface. Use PRIVATE for implementation details and
INTERFACE only for intentional usage-requirement carrier targets.

Windows system libraries used only by the executable remain private to it.
Do not propagate Win32, COM, Direct3D, Media Foundation, shell, or common
controls dependencies through reusable platform-neutral libraries unless
their public API genuinely requires them.

### 4.3 Windows system libraries

Attach each Windows library to the smallest target that uses it. Typical
families include:

- user32, gdi32 and comctl32 for native windows and controls;
- comdlg32 and shell32 for dialogs and shell integration;
- ole32 and other COM libraries for the exact COM interfaces used;
- d3d11, dxgi and d3dcompiler for the relevant graphics implementation;
- windowscodecs, mfplat, mfreadwrite and mfuuid for media APIs;
- propsys and uuid only where their symbols or documented interfaces require
  them.

This is an ownership guide, not a mandate to link every library. Remove
unused dependencies and do not accumulate broad system-library lists.

### 4.4 Include interfaces

Consumers include public headers by stable include spelling, such as
GPlatform/Editor/WindowsEditorHost.hpp. Public include roots should flow
transitively from the owning targets. Add a direct include path only when the
host genuinely consumes a public header not exported by its owner.

Do not expose private implementation directories to make cross-module
includes compile. Prefer target-based include interfaces over manually
spelling repository-wide paths. Use BUILD_INTERFACE and INSTALL_INTERFACE
when install/export packaging is deliberately supported.

## 5. Platform and compiler contract

The editor is a Windows desktop product. Configuration must fail early with
actionable diagnostics when the selected environment cannot satisfy the
declared product contract.

The supported configuration must explicitly define and validate:

- Windows desktop SDK and minimum supported Windows version;
- supported architecture, such as the repository's declared x64/arm64 policy;
- supported Visual Studio/MSVC toolchain;
- required Windows SDK components;
- Unicode mode and consistent Windows header macros;
- a consistent C++ language mode;
- one compatible MSVC runtime policy across all linked static libraries;
- warning and conformance options on owned targets;
- opt-in warnings-as-errors policy;
- supported Debug, Release and instrumented configurations.

Do not claim support merely because CMake accepts a generator, compiler, SDK,
architecture, or configuration name. Support requires a working toolchain
and verified builds.

All linked static libraries must use a compatible CRT. The host consumes the
repository's canonical runtime setting rather than inventing a second one.
If AddressSanitizer or another instrumentation mode requires a different CRT,
select that policy before target creation and apply it consistently.

Compiler options such as /W4, /permissive-, /Zc:__cplusplus and /utf-8 belong
on the targets compiling the relevant sources. Warnings-as-errors must be
deliberate and consistent across production and test targets.

## 6. Runtime lifecycle boundary

The build graph must preserve these distinct responsibilities:

1. Process entry: OS entry point and platform initialization.
2. Host: native windows, message loop, user input, command routing and host
   window teardown.
3. Application composition: ordered initialization and reverse shutdown of
   application services.
4. Domain systems: project, asset, scene, runtime, rendering, audio, video and
   capture behavior in their authoritative owners.
5. Presentation modules: display state and forward user intent to services.

A CMake target dependency only makes code available for linking. It does not
mean the corresponding service has been initialized or is safe to call.
Runtime readiness must be established through the composition/lifecycle
contracts.

Initialization order follows actual service dependencies. Shutdown reverses
successful initialization. Startup failure prevents the message loop from
entering a partially initialized state and triggers cleanup of completed
stages. Windows, callbacks, subscriptions and workers must not outlive the
services they access.

## 7. Test build contract

Tests are opt-in under GPLATFORM_BUILD_TESTS. The production executable must
not acquire test-only sources, mocks, or behavior when tests are disabled.

### 7.1 Entry-point integration test

The entry-point test links the real
GPlatform::WindowsEditorHostEntryPoint target and verifies:

- COM STA is active before host invocation;
- process instance and show command are forwarded unchanged;
- host invocation occurs exactly once;
- host return value is propagated unchanged;
- COM apartment state is balanced after return;
- failure and exception paths do not leak COM initialization.

A test seam may replace the host function while retaining the real entry-point
translation unit. It must not replace the entry-point implementation.

### 7.2 Host integration tests

The full host needs coverage beyond the entry-point test. Depending on the
test environment, verify:

- window class registration and cleanup;
- window creation failure and partial-startup rollback;
- message-loop exit and quit-code propagation;
- command dispatch, menu/accelerator routing and focus behavior;
- close/cancel behavior and shutdown ordering;
- child-window ownership and destruction;
- callbacks not accessing destroyed services;
- project/scene failures surfaced without false success;
- unavailable capabilities and disabled commands;
- DPI, resize, multi-monitor and display-removal behavior;
- COM-dependent dialog and shell failure paths.

The entry-point test does not prove the message loop, every command handler,
the complete UI, rendering, or full application lifecycle.

### 7.3 Build-graph tests

CMake-level verification should establish that:

- each production target is defined exactly once;
- every linked target exists in each supported configuration;
- foreign implementation sources are not compiled into the host executable;
- public includes arrive through declared target interfaces;
- tests are absent when the test option is disabled;
- tests link production targets rather than duplicate implementations;
- unsupported platform/toolchain combinations fail clearly;
- optional modules do not become mandatory through accidental linkage.

A configured target or CTest registration is not proof of a passing test.
Report success only after the target has actually been built and the test
executed in a named toolchain/configuration. Record command and result.
Static inspection is not a substitute for a Windows build.

## 8. Build configurations and workflow

The repository should document a small supported configuration matrix:
production without tests, development with tests, optional instrumented builds,
and any intentionally reduced/headless profile.

The Windows editor must not be configured in a reduced profile that
explicitly excludes Level 10.

Illustrative PowerShell workflow (the generator and SDK must match the
developer machine):

```powershell
cmake -S . -B build/windows-editor -A x64 -DGPLATFORM_BUILD_TESTS=ON
cmake --build build/windows-editor --config Debug --target GPlatform
ctest --test-dir build/windows-editor -C Debug --output-on-failure
```

A production configuration may set GPLATFORM_BUILD_TESTS=OFF. Build the
specific target being validated and run the corresponding CTest suites.
Retain build and test output when reporting verification.

Do not trigger remote workflows or CI as a side effect of a source push.
Workflow execution policy is separate from this CMake file.

## 9. Installation, packaging and deployment

A mature product build should define executable output, runtime DLL
dependencies, redistributable policy, required assets/themes/fonts/locales,
plugin discovery and trust rules, Windows prerequisites, version metadata,
diagnostic artifact policy, and upgrade/rollback behavior.

When install/export support is introduced, provide correct install rules,
exported targets, install-interface include paths, package configuration,
and a consumer-side package test. Do not claim installation or deployment
support until the install tree and clean-machine launch have been verified.

## 10. CMake hygiene

Keep the file a readable declaration of the host target graph. It should:

- use canonical target names and aliases;
- keep each module's source list in its owning CMake file;
- avoid repeating include paths and definitions already exported by targets;
- attach system libraries to the smallest responsible target;
- prefer target properties over global mutable settings;
- validate required options and dependencies near their use;
- use unique target and test names;
- avoid generated files in the source tree;
- avoid source globs for production ownership;
- document non-obvious ordering constraints;
- keep comments synchronized with the real graph.

If the file grows, extract narrowly scoped CMake helpers for repeated policy.
Do not split it into fragments that obscure ownership or mutate unrelated
targets implicitly.

## 11. Intended module layout

```text
WindowsEditorHost/
  CMakeLists.txt
  CMakeLists.README.md
  README.md
  include/GPlatform/Editor/WindowsEditorHost.hpp
  src/WinMain.cpp
  src/WindowsEditorHost.cpp
  tests/Integration/
    CMakeLists.txt
    WindowsEditorHostEntryPointTests.cpp
    HostLifecycleTests.cpp
    HostMessageLoopTests.cpp
    HostCommandRoutingTests.cpp
    HostWindowLifetimeTests.cpp
```

This is a target layout, not a request to create empty files or placeholder
tests. Add files only when they have a defined owner and executable contract.
As responsibilities grow, move independently testable capabilities into
focused Level 10 modules with their own public contracts and build targets.
The host remains the platform/composition boundary, not an unbounded
collection of unrelated editor systems.

## 12. Change acceptance checklist

- [ ] Every target has one clear owner.
- [ ] Entry-point and host responsibilities remain separate.
- [ ] Every dependency is required and available in supported configurations.
- [ ] Cross-level implementations are consumed through owning targets.
- [ ] Public headers are exposed through declared target interfaces.
- [ ] PUBLIC/PRIVATE/INTERFACE visibility is correct.
- [ ] Windows system libraries are attached to the smallest responsible target.
- [ ] Platform, architecture, SDK and compiler requirements are validated.
- [ ] CRT and language settings are consistent.
- [ ] Tests are opt-in and link production targets.
- [ ] CMake configuration succeeds in the supported Windows toolchain.
- [ ] Relevant tests are actually built and executed.
- [ ] Startup failure and teardown remain deterministic.
- [ ] Creator Studio and Audio Editor remain separate workspaces.
- [ ] No workflow is triggered automatically by the source push.
- [ ] Documentation and verification claims match observed evidence.

## 13. Non-goals

This CMake file does not implement Win32 window behavior, the message loop,
COM business logic, application service initialization, project/asset/scene
systems, runtime, rendering, audio, video, capture, theme semantics, or
command authorization. It does not merge Creator Studio and Audio Editor,
replace root-level platform policy, or prove tests merely by registering them.

## 14. Canonical references

- Host implementation: src/WindowsEditorHost.cpp
- Process entry: src/WinMain.cpp
- Public host contract: include/GPlatform/Editor/WindowsEditorHost.hpp
- Entry-point test: tests/Integration/WindowsEditorHostEntryPointTests.cpp
- Entry-point test build: tests/Integration/CMakeLists.txt
- Application lifecycle: ../ApplicationComposition/README.md
- Level 10 architecture: ../README.md

**Canonical CMake file:** Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/CMakeLists.txt

**Canonical documentation file:** Levels/Level_10_Studio_Interface_and_User_Experience/WindowsEditorHost/CMakeLists.README.md
