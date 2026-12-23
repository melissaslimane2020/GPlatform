# AndroidPerformanceWindow.hpp — Production Contract

> **Normative architecture and API contract.** This document specifies what the public header and the window it declares must guarantee when the Android device, deployment, profiling, and performance-analysis experience is production-ready. It is not an inventory of current implementation details and the presence of a control, source file, process invocation, or JSON document is not evidence that a capability is complete.

## 1. Purpose and product role

`AndroidPerformanceWindow.hpp` declares the Level 10 Studio entry point for a modeless Windows editor window dedicated to Android device workflows and performance investigation.

The window is an orchestration and presentation surface. It gives an editor user a coherent place to:

- discover and inspect explicitly connected Android devices;
- select a generated Android project and the exact application/build identity to investigate;
- deploy only a verified, eligible Profile build through the Level 2 Android deployment contract;
- prepare and complete operator-guided Android Performance Analyzer (APA) sessions;
- prepare and complete Android Studio Profiler sessions using exported Perfetto/System Trace evidence;
- compare normalized performance measurements with provenance-aware baselines;
- capture and compare device screenshots as visual regression evidence;
- inspect Vulkan validation-layer provisioning sessions without confusing provisioning with renderer activation;
- open the separate Android shader compiler workflow where appropriate;
- inspect operation outcomes, diagnostics, logs, and recovery guidance.

The window must make the distinction between *requesting an operation*, *starting a host process*, *completing a tool operation*, *validating its output*, *deploying an application*, *running the application*, and *collecting trustworthy performance evidence* explicit to the user.

It is not an Android build system, an ADB implementation, a profiler, a metrics database, a GPU driver interface, a deployment authority, or a runtime-readiness oracle.

## 2. Header scope and public API

The public declaration is intentionally small:

```cpp
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <filesystem>

namespace GPlatform::Editor
{
    void ShowAndroidPerformanceWindow(
        HWND owner,
        const std::filesystem::path& gplatformRoot,
        const std::filesystem::path& pythonExecutable);
}
```

The header contract is:

- expose only the window-opening function required by editor composition;
- keep implementation state, Win32 controls, process handles, operation enums, parsers, JSON handling, and tool-specific request structures out of the public header;
- use the existing Level 10 namespace and the existing Windows desktop platform boundary;
- include the standard and platform declarations required by the signature directly;
- avoid including Level 2 Python implementation details or exporting Level 2 internal types into Level 10;
- avoid adding a second public API for operations that belong to the Android exporter or runtime;
- remain safe to include from multiple translation units without duplicate definitions;
- document the meaning, ownership, lifetime, threading, and failure behavior of all three parameters and the function itself.

The function is an entry point, not a synchronous command. Calling it requests that the UI be shown; it must not perform device discovery, launch ADB, run Gradle, start a profiler, or block until an operation completes.

### 2.1 Parameter contract

| Parameter | Required meaning | Contract |
|---|---|---|
| `owner` | Parent/owner window for the modeless editor surface | May be null only if the application composition contract explicitly permits an unowned window. The implementation must validate an HWND before using it as a parent and must not destroy or take ownership of it. |
| `gplatformRoot` | Canonical root of the checked-out GPlatform source tree | Must resolve to the intended repository root. The window must not silently switch to a different checkout or guess a root from the process working directory. |
| `pythonExecutable` | Explicit Python interpreter selected by application composition/settings | Must identify an existing regular executable file suitable for the supported host. The window must not silently substitute another interpreter or use shell command resolution. |

The paths are input values, not mutable shared configuration. The window may retain validated copies for its lifetime, but it must not modify the caller's objects or assume that the caller's buffers remain alive.

### 2.2 Platform and build boundary

This is a Windows desktop EditorUI facility. The declaration must be exposed only to targets that support the Windows UI contract. It must not make Level 2 Android tooling depend on Win32 or on Level 10.

The owning EditorUI CMake target must compile the implementation exactly once, publish the intended include root to its consumers, and link the Win32 libraries required by the implementation privately wherever possible. Any new dependency must respect the level direction: Level 10 may call lower-level public contracts; lower levels must never include or link this window.

## 3. Ownership boundaries and source of truth

### 3.1 Level 10 owns

- the modeless window lifecycle and its visual composition;
- user input, field validation that is appropriate at the UI boundary, and explicit confirmation for consequential actions;
- presentation of device, project, build, deployment, session, trace, metrics, screenshot, and validation evidence;
- dispatching user intent to the correct Level 2 command;
- process-operation presentation, cancellation requests, status, diagnostics, and log access;
- UI-specific navigation, accessibility, focus, layout, and error recovery guidance.

### 3.2 Level 2 Android AssetCooking/Exporter owns

The Level 2 Android exporter is the authority for Android toolchain resolution, ADB command policy, device metadata acquisition, build-report validation, APK identity/hash verification, deployment, package installation and runtime probes, APA provider integration, session schemas, trace/metrics validation, comparison rules, screenshot provenance, visual comparison, shader cooking, Vulkan validation-layer package policy, and machine-readable operation reports.

The window must invoke the supported Level 2 command-line interfaces with typed argument vectors. It must not reimplement these semantics in C++, parse undocumented tool output as a substitute for a contract, or bypass the scripts to call arbitrary ADB commands.

### 3.3 Other owning levels

- Android application runtime and lifecycle behavior remain owned by the relevant runtime level.
- Renderer and graphics-device initialization remain owned by the renderer/runtime subsystem.
- Vulkan validation-layer activation is established only by the renderer's actual instance-creation and validation evidence, not by copying files to a device.
- Android shader compilation/cooking remains owned by the Level 2 shader pipeline.
- Android Studio and Android Performance Analyzer remain external desktop tools. GPlatform may prepare evidence and launch them, but must not claim to control or observe undocumented UI state inside them.

The EditorUI window may combine these workflows into one discoverable workspace, but it must preserve their separate operation identities, session formats, validation rules, and evidence provenance.

## 4. User journeys and workflow state

Every workflow must be discoverable, understandable, cancellable where safe, and recoverable. The UI must guide the user through preconditions instead of accepting arbitrary combinations of paths and identifiers.

### 4.1 Device discovery and inspection

1. Resolve the configured Android SDK Platform-Tools through the Level 2 toolchain resolver.
2. Request a bounded device list.
3. Present each device with stable display metadata and an explicit authorization/connection state.
4. Require the user to select one eligible device before any device-targeted operation.
5. Allow an explicit inspection request and display only metadata actually returned by the tool.
6. Refreshing the list must not silently change the selected device to a different physical device.

No device is selected automatically. An unauthorized, offline, ambiguous, or disconnected device must not be treated as eligible for deployment or capture. The UI should display a privacy-conscious device label; raw serials must not be unnecessarily persisted in session documents or shown in exported reports.

### 4.2 Verified Profile deployment

Deployment is permitted only when the user has selected:

- one explicit authorized device;
- the intended generated Android project;
- the exact application ID;
- a Level 2 build report whose status, variant, artifact type, manifest policy, build identity, source revision, artifact path, and SHA-256 have been verified;
- a destination for a deployment report.

The Level 2 deployment tool owns installation, launch, readiness probes, log capture, and deployment report creation. The UI must display the returned deployment identity and distinguish at least:

- deployment not requested;
- deployment request rejected;
- installation/deployment in progress;
- deployment failed;
- package installed;
- launch requested;
- runtime readiness verified;
- runtime readiness not verified.

A successful ADB command or successful APK installation is not proof that the application reached a usable runtime state. The window must not infer runtime readiness from a process exit code or a visible device connection.

### 4.3 APA preflight and session lifecycle

APA is an independent desktop application with a documented GUI workflow. The GPlatform provider must not invent unsupported APA command-line switches or imply automated capture where the provider contract requires operator action.

The expected workflow is:

1. Run preflight against the explicit device, package, and selected APA executable.
2. Verify the selected Profile build and its report identity.
3. Verify the deployment report binds the same build, package, device reference, and successful runtime readiness.
4. Create a versioned APA session with a unique session identity and the selected scenario, graphics API, and resolution.
5. Launch APA using only the supported provider launch behavior.
6. Let the operator perform the documented capture/export workflow in APA.
7. Import the operator-exported Perfetto trace and normalized metrics through the Level 2 completion command.
8. Validate session state, trace format, metric schema, provenance, sample sufficiency, and identity consistency before showing the session as completed.

A prepared session is not a captured session. Launching APA is not capture completion. A trace file existing on disk is not proof that it belongs to the selected build or device. A completed session must retain the exact source build, deployment, device reference, scenario, capture identity, trace hash, metrics hash, and validation result required by the Level 2 schema.

### 4.4 Android Studio Profiler workflow

The Android Studio Profiler flow is distinct from the APA flow and uses its own versioned session contract.

Preparation must validate a verified Profile APK build report, exact package identity, source revision, APK hash, native symbol manifest and symbol identity, target device identity, supported API level, and a known scenario from the versioned scenario catalog.

The operator performs the capture in Android Studio and exports a supported Perfetto/System Trace artifact. Completion imports that trace and optional normalized metrics, validates the prepared session and evidence, and updates the session through the Level 2 provider.

The UI must not state that CPU, memory, GPU, power, or energy capture is available merely because a preparation step succeeded. Capability states must distinguish unavailable, unsupported, not verified, available, and captured evidence. Device-level power telemetry must never be presented as app-exclusive energy attribution unless the underlying tool explicitly proves that attribution.

### 4.5 Metrics baseline comparison

A comparison must use validated normalized metrics documents and must preserve provenance for both baseline and candidate. Before presenting a regression or improvement, the UI must show whether the compared samples are compatible in terms of:

- device model and Android API level;
- GPU and driver identity;
- build identity and source revision;
- application/package identity;
- scenario and repeat protocol;
- graphics API and resolution;
- metric schema and sample count.

The Level 2 comparison command owns thresholds, normalization, compatibility rules, and the machine-readable report. The UI must not calculate its own competing pass/fail result or hide incompatible inputs. Missing metrics are “not available”, not zero. A performance delta must not be called a regression unless the comparison contract classifies it as one.

### 4.6 Visual baseline capture and comparison

A screenshot is evidence only when it includes the required capture provenance: selected device identity reference, scenario, display size/density, rotation, capture metadata, image dimensions, and content hash as defined by Level 2.

Baseline and candidate must be distinct files and independently validated. The UI must display comparison thresholds and the generated report, and must not treat raw pixel difference as a semantic visual judgment. A capture must not overwrite an approved baseline without an explicit replacement action and confirmation.

### 4.7 Vulkan validation-layer session

Beginning a validation session may provision a pinned, licensed validation-layer package on a debuggable device under the Level 2 policy. Ending the session must restore the prior device state according to the recorded session contract.

The UI must distinguish:
- package/lock/archive validation;
- layer provisioning;
- device property configuration;
- validation session active on the device;
- renderer-created Vulkan instance;
- validation callback/messages actually observed;
- cleanup/restoration completed.

Provisioning alone never proves that the target renderer loaded or activated the layer. Runtime activation must be obtained from the renderer's owning subsystem and reported as separate evidence. The window must not claim successful validation merely because a session-begin command returned zero.

### 4.8 Shader compiler navigation

Opening the Android shader compiler is a navigation action into its own Level 10 window. Shader compilation, artifact generation, toolchain lock validation, and target runtime readiness remain separate. This window must not absorb shader editor state or duplicate shader pipeline logic.

## 5. Session identity, provenance, and data integrity

All long-running or evidence-producing workflows must use unique operation and session identities. A result is accepted only for the operation that requested it.

The UI must preserve immutable snapshots of:

- selected project root and project identity;
- application/package ID;
- selected device reference;
- build ID, export ID, source revision, build variant, artifact kind, artifact SHA-256;
- deployment session ID and deployment report SHA-256;
- scenario ID and versioned scenario definition;
- graphics API, resolution, and relevant device/driver metadata;
- session ID and schema version;
- trace/metrics/screenshot paths, hashes, sizes, and validation outcomes;
- tool/provider identity and version status where available;
- timestamps and operation result/error codes.

The UI must not use the current contents of editable text fields to reinterpret a completed operation. If the user changes the project, device, package, or workspace while an operation is running, the running operation retains its original immutable request snapshot. Its eventual result must never be applied to the newly selected context.

Raw device serials, private paths, user identifiers, heap dumps, traces, and other potentially sensitive material must be handled under an explicit privacy policy. The default must be local-only evidence handling, no automatic upload, no automatic trace sharing, and no unnecessary storage of raw serials or sensitive device paths. Any external sharing requires an explicit informed user action.

## 6. UI state model and truthful status

Each operation must have an explicit state model. At minimum:

- `Idle`
- `ValidatingRequest`
- `Ready`
- `Starting`
- `Running`
- `CancellationRequested`
- `Succeeded`
- `Failed`
- `Cancelled`
- `TimedOut`
- `OutputValidationFailed`
- `Unknown`

The exact internal enum may remain private, but the public behavior must distinguish these states. Terminal states are immutable for a given operation identity. A new attempt receives a new identity.

The UI must distinguish process state from domain state. A child process exit code of zero means only that the child reported success; the UI may show domain success only after validating the expected report/session/artifacts and confirming their identity and schema. A missing report, malformed JSON, wrong schema version, mismatched build/device/session, invalid hash, missing trace, or failed evidence validation must not be displayed as successful completion.

Progress is displayed only when supplied by a documented machine-readable progress contract. Do not synthesize percentages from elapsed time, log volume, or guessed phases. If no progress contract exists, display an honest indeterminate running state.

All user-visible errors must include a concise explanation, a stable error code when supplied, the affected operation/session identity, and an actionable recovery step. The detailed log must remain accessible without copying secrets into the UI.

## 7. Threading, process lifetime, and window lifecycle

- Creating/showing the window and updating Win32 controls occur on the owning UI thread.
- ADB, Python, file hashing, schema validation, trace inspection, screenshot comparison, and other potentially blocking work must not execute on the UI thread.
- The UI consumes immutable operation snapshots through a documented dispatch mechanism.
- No worker may call a destroyed HWND or mutate controls after the window's generation/lifetime has ended.
- No lock may be held while invoking UI callbacks, sending notifications, waiting for a process, or performing blocking filesystem operations.
- Polling must be bounded and must not stall message dispatch.
- Concurrent operations must either be explicitly supported with independent state/workspaces/logs or be serialized with a clear explanation. The UI must never silently conflate two operations.
- Closing the window while work is active must follow a documented policy: request cancellation and wait for confirmed termination, transfer ownership to an application-level job service, or refuse closure until a safe state is reached. It must never orphan a child or discard the only result record.
- A cancellation request is not cancellation completion. Keep observing until the process has terminated and its final state/log are captured.
- Reopening the window must not create duplicate workers, duplicate timers, duplicate windows, or duplicate ownership of a live process.
- The owner HWND is not owned by the window and must never be destroyed by it.

A modeless singleton is acceptable if that is the intended application UX, but singleton state must be tied to a real window lifetime and must not outlive the object it references. If multiple editor projects or workspaces are supported, their operation state must be isolated rather than hidden in one process-global mutable record.

## 8. Process invocation and filesystem safety

The window must call only approved Level 2 scripts beneath the canonical Android exporter root. Script selection must be operation-specific and allowlisted. It must reject path traversal, symlink/reparse-point escapes, directories where files are required, and fallback to an unrelated legacy path unless that fallback is explicitly part of a versioned migration contract.

Python must be launched directly through the process bridge with a discrete argument vector; no shell, command concatenation, shell operators, PowerShell, or implicit executable search is permitted. The bridge owns Windows argument quoting and process/handle safety.

Each operation must use a unique workspace or an explicit lock. Each operation must use a unique log path; it must not truncate or overwrite another running or retained operation's diagnostics. Output destinations must be validated before start. Existing non-empty destinations must not be recursively deleted or silently replaced. Temporary output must be staged and validated before promotion when the Level 2 tool supports that contract.

The UI must not implement its own Android SDK/NDK/JDK discovery. It displays the resolved toolchain report and actionable missing-component diagnostics returned by Level 2.

## 9. Window presentation and interaction design

The window must be a production-quality editor tool, not a fixed-size form whose controls become unreachable on common desktop configurations.

Required presentation behavior:

- resizable layout with minimum dimensions and scrollable/sectioned content;
- clear grouping for Project/Build, Device/Deployment, APA, Android Studio Profiler, Metrics Comparison, Visual Comparison, Vulkan Validation, and operation diagnostics;
- explicit labels, units, input formats, defaults, and validation messages;
- device selection that shows authorization state and never auto-selects a device;
- separate controls for prepare, launch/open, capture/import, complete, compare, cancel, and restore;
- disable or gate actions whose preconditions are not satisfied, with a discoverable reason;
- preserve user-entered values across refreshes and non-destructive operations;
- confirm destructive or externally consequential actions;
- keyboard navigation, visible focus, logical tab order, access keys where useful, and high-contrast-compatible rendering;
- DPI-aware sizing, text scaling, and multi-monitor placement/recovery;
- localization-ready strings rather than embedded assumptions about text width;
- clear empty, loading, unavailable, unsupported, failed, and completed states;
- status and diagnostics that can be copied without exposing secrets;
- no modal dialog for continuous monitoring or long-running operations.

The UI must not use a single undifferentiated status string as the only source of truth. Each workflow should expose structured status, relevant artifacts, and errors, while a concise summary remains visible.

## 10. Validation and input policy

The UI may perform fast local checks for usability, but Level 2 remains authoritative. Every input must be revalidated by the owning tool before use.

At the UI boundary:

- normalize paths for display and reject empty or malformed values;
- distinguish file paths from directory paths;
- verify that required inputs are selected before enabling an action;
- validate package-name and scenario-ID syntax for immediate feedback without replacing Level 2 validation;
- restrict graphics API and enumerated choices to values supported by the active workflow;
- validate resolution syntax and reasonable dimensions;
- require distinct baseline/candidate paths;
- prevent accidental selection of a session from a different project/build/device;
- never trust an editable path merely because it was previously valid;
- show when a value is inferred, selected, returned by a tool, or verified.

Do not silently rewrite user paths, substitute scenarios, change graphics APIs, select another device, or repair malformed evidence without telling the user.

## 11. Logging, diagnostics, and privacy

Each operation must have a durable, uniquely named log and a structured result document where the Level 2 contract provides one.

Logs must:

- identify operation/session IDs and operation type;
- record start/end timestamps and terminal status;
- preserve the exact non-secret tool/script identity and effective toolchain identity;
- include stable error codes, exit status, and validation failures;
- bound size and avoid unbounded in-memory buffering;
- redact secrets, tokens, credentials, email addresses, signing data, and sensitive device values according to policy;
- remain available after success, failure, timeout, cancellation, and window closure;
- be opened using a safe path/URL mechanism after verifying the file exists.

The visible log preview may be bounded, but the complete diagnostic artifact must remain accessible. The UI must not interpret arbitrary log text as trusted JSON or machine protocol. Structured reports must be parsed with a real JSON parser and validated against the declared schema.

## 12. Failure handling and recovery

At minimum, the user must receive distinct handling for:

| Failure class | Required response |
|---|---|
| Invalid project/root/interpreter | Reject before launch and explain which input must be corrected. |
| Missing Android SDK/ADB/toolchain | Show the Level 2 resolver's exact missing component and configuration guidance. |
| Unauthorized/offline device | Do not retry against another device; request explicit user remediation and refresh. |
| Build/deployment report mismatch | Reject the operation; show which build, package, device, or hash identity differs. |
| APA unavailable or incompatible | Keep the session unstarted and explain provider executable/version requirements. |
| Unsupported device capability | Mark that capability unsupported; do not represent it as zero or captured. |
| Process launch failure | Preserve native error and release partially acquired handles. |
| Child failure/crash | Preserve exit code or unknown termination, operation log, and partial output. |
| Timeout | Request bounded cancellation, then report confirmed termination or unknown state. |
| User cancellation | Keep observing until termination is confirmed; preserve partial diagnostics. |
| Invalid/missing output | Report output validation failure even if the child exit code is zero. |
| Schema/provenance/hash mismatch | Reject the evidence and identify the mismatched identity or artifact. |
| Disk full/permission denied | Preserve the primary failure and report log/output/cleanup failures separately. |
| Window destroyed during work | Transfer or cancel operation ownership safely; never deliver stale UI callbacks. |
| Cleanup/restore failure | Report incomplete cleanup explicitly and provide a safe recovery action. |

Retries must be explicit and idempotent where possible. A retry creates a new operation identity and must revalidate every input. A partial trace, deployment, or validation-layer session must never be treated as a valid completed artifact merely because a prior attempt reached a late stage.

## 13. Security requirements

Treat all project paths, session JSON, build/deployment reports, traces, metrics, screenshots, device responses, logs, and tool output as untrusted input.

Required protections include:

- canonical root containment for scripts and workspace paths;
- operation-specific script allowlisting;
- direct process invocation with a validated executable and discrete arguments;
- no shell interpretation;
- bounded process execution, output, log size, and concurrency;
- controlled environment and handle inheritance through the process bridge;
- no credentials in command lines, logs, or session metadata;
- strict JSON parsing and versioned schema validation;
- cryptographic hash verification for artifacts where the Level 2 contract requires it;
- safe file creation/replacement and no implicit recursive deletion;
- privacy-preserving device/session identifiers;
- explicit consent before external trace, screenshot, or diagnostic sharing;
- no automatic upload or telemetry transmission;
- no trust in filenames, extensions, UI labels, or user-editable status text as proof of artifact type.

The window must not expose arbitrary command execution, arbitrary ADB shell access, arbitrary Python script selection, or arbitrary environment-variable injection.

## 14. API evolution and compatibility

The function signature should remain minimal. New workflows should be integrated through application composition and lower-level public service contracts, not by adding a growing list of low-level process parameters to this header.

If a future API change is required:

- preserve the modeless entry-point semantics unless a deliberate product-level change is approved;
- document any new ownership/lifetime/threading guarantees;
- avoid exposing HWND-owned control handles or implementation state;
- avoid raw process handles and Level 2 internal data structures;
- use versioned, typed request/result abstractions only when multiple consumers genuinely need them;
- maintain a deliberate source/ABI compatibility policy;
- ensure all new dependencies point downward in the level architecture;
- keep platform-specific declarations behind the correct build boundary.

No header-only implementation, global inline mutable state, or hidden process launch should be introduced.

## 15. Required verification strategy

The header's correctness and the window's production readiness require separate evidence. A successful compile of the declaration does not prove device workflows; Python tests do not prove Win32 window lifecycle; a successful process exit does not prove valid performance evidence.

### 15.1 Header and compile verification

- include the header from multiple independent translation units;
- compile with the supported MSVC toolchain and strict warning settings;
- verify the function declaration has the intended namespace and exact signature;
- verify no accidental macro pollution beyond the documented Windows macro guard;
- verify the header does not pull Level 2 implementation headers into public consumers;
- verify the target's public include and private link dependencies are correct;
- verify Windows-only compilation boundaries.

### 15.2 UI/window lifecycle tests

- opening the window creates one valid modeless instance;
- repeated open requests focus the existing instance rather than duplicating it;
- invalid owner/root/interpreter inputs fail safely;
- window creation failure releases all allocated state;
- close/reopen does not leave stale HWNDs, timers, callbacks, or process ownership;
- resize, minimum-size, DPI, keyboard navigation, focus, and multi-monitor recovery work;
- long operation status updates never block message dispatch;
- changing project/device fields during a run cannot rebind the in-flight operation;
- closing during work follows the documented cancellation/transfer policy.

### 15.3 Operation orchestration tests

Use deterministic fake child processes and Level 2 test fixtures to prove:

- exact executable, script, arguments, working directory, and environment;
- no shell execution and correct Unicode/space/quote argument handling;
- unique workspace and log generation under repeated and concurrent requests;
- correct process start, poll, cancellation, timeout, exit-code, and abnormal-termination handling;
- stale completion messages are ignored;
- output validation is required after process completion;
- log preview limits do not truncate the retained diagnostic artifact;
- invalid/malformed/oversized JSON and wrong schema versions are rejected;
- failure at every launch, output, and cleanup boundary is recoverable.

### 15.4 Device and deployment integration tests

- no device is auto-selected;
- unauthorized/offline devices are rejected;
- selected serial remains bound to the operation;
- build report, APK hash, package, source revision, and deployment report identity are cross-checked;
- installation success and runtime readiness are reported separately;
- disconnect/reconnect and device replacement do not silently retarget an operation;
- device data is redacted/minimized in persisted artifacts.

### 15.5 APA and Android Studio Profiler evidence tests

- APA preflight validates executable identity and provider compatibility;
- APA session preparation binds exact build, deployment, device reference, scenario, graphics API, and resolution;
- APA launch does not claim capture completion;
- trace and metrics import reject wrong format, malformed documents, insufficient samples, mismatched identity, and invalid hashes;
- APA and Android Studio Profiler session schemas cannot be interchanged;
- Android Studio Profiler preparation rejects non-Profile, debuggable, package-mismatched, hash-mismatched, or symbol-incomplete builds;
- unsupported CPU/memory/system-trace/power capabilities remain explicitly unsupported/not verified;
- device-level power data is never presented as app-exclusive energy;
- trace and metrics privacy rules are enforced.

### 15.6 Baseline, screenshot, and Vulkan tests

- metrics comparison rejects incompatible environments and preserves provenance;
- missing metric values are not converted to zero;
- screenshot capture validates PNG structure, dimensions, and device/display provenance;
- baseline replacement requires explicit confirmation;
- visual comparison uses the Level 2 report and declared thresholds;
- Vulkan layer provisioning and restoration are tested on supported devices;
- provisioning status is never equated with renderer activation;
- actual validation callbacks/messages are attributed to renderer-owned evidence.

### 15.7 Stress, failure-recovery, and security tests

- repeated open/close and operation cycles do not leak handles, memory, timers, or processes;
- concurrent independent operations do not collide in logs, workspaces, or session files;
- large output, disk-full, permission loss, device disconnect, tool termination, and malformed reports are handled;
- cancellation races with natural completion are deterministic;
- stale callbacks after window destruction are harmless;
- malicious paths, reparse points, malformed JSON, oversized files, and log injection are rejected or safely rendered;
- no secret or raw credential appears in logs, command lines, status text, or persisted metadata;
- no operation can escape the approved exporter root or invoke an unapproved script.

### 15.8 Evidence reporting

Report separately and only when actually run:

1. header/API compile;
2. EditorUI window/unit tests;
3. process bridge integration tests;
4. Level 2 Android Python unit/contract tests;
5. generated Android project and Gradle/native build;
6. device deployment and runtime readiness;
7. APA capture/import validation;
8. Android Studio Profiler trace validation;
9. emulator/device visual and performance comparison;
10. real renderer Vulkan validation activation.

Do not infer a later level from an earlier passing test. Do not claim that an Android device, APA, Android Studio, SDK, GPU, power rail, or runtime was exercised unless that exact evidence exists.

## 16. CMake, test ownership, and repository integration

The owning build definition is:

`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/CMakeLists.txt`

The implementation counterpart is:

`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/AndroidPerformanceWindow.cpp`

The process boundary is:

`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/include/GPlatform/Editor/AndroidExportProcessBridge.hpp`

`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/AndroidExportProcessBridge.cpp`

The Level 2 Android authority is under:

`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/`

Relevant Level 2 contracts include:

- `python/gplatform_android_adb.py` for device discovery, inspection, deployment, screenshots, and device-side evidence;
- `python/gplatform_android_apa_provider.py` for APA preflight, session preparation, launch, completion, and metrics comparison;
- `python/gplatform_android_studio_profiler.py` for Android Studio Profiler preparation and trace completion;
- `python/gplatform_android_schema.py` for versioned schema validation;
- `schema/gplatform-android-apa-session.v1.schema.json` and `schema/gplatform-android-apa-metrics.v1.schema.json` for APA evidence;
- `profiles/android-studio-profiler-scenarios.v1.json` for repeatable operator-guided scenarios;
- the corresponding Level 2 tests for provider, ADB, profiler, schema, screenshot, and comparison behavior.

These paths define integration boundaries, not permission for Level 10 to duplicate their logic. Any schema or CLI evolution must be coordinated with the owning Level 2 contract and covered by compatibility tests.

The EditorUI target should have focused tests for window lifecycle, operation dispatch, state isolation, stale-result rejection, status semantics, and privacy. Tests that require a physical Android device or external desktop profiler must be clearly marked as hardware/tool integration tests and must not be silently counted as ordinary unit tests.

## 17. Acceptance criteria

The header/window contract is production-ready only when all applicable criteria are proven:

- [ ] The public header remains a minimal, stable, Windows-only modeless entry point.
- [ ] The window has explicit ownership, lifetime, threading, and close/reopen semantics.
- [ ] Level 10 owns presentation/orchestration only; Level 2 remains authoritative for Android operations and evidence.
- [ ] Device selection is explicit and cannot silently retarget.
- [ ] Deployment requires a verified Profile build and records the exact deployment identity.
- [ ] Installation and runtime readiness are distinct states.
- [ ] APA and Android Studio Profiler workflows remain separate and schema-safe.
- [ ] Operator-guided capture is never described as automated capture.
- [ ] Trace, metrics, screenshots, and reports are validated for schema, identity, provenance, and hashes as required.
- [ ] Baseline comparison exposes compatibility and does not invent missing values.
- [ ] Vulkan provisioning is distinct from renderer validation-layer activation.
- [ ] All blocking work is off the UI thread and all callbacks are lifetime-safe.
- [ ] Process invocation is shell-free, allowlisted, bounded, and securely logged.
- [ ] Cancellation is not reported as complete until termination is confirmed.
- [ ] Every operation has a unique identity, workspace/log policy, and recoverable terminal result.
- [ ] Privacy, redaction, and explicit sharing consent are enforced.
- [ ] UI is resizable, DPI-aware, accessible, keyboard-operable, and usable at constrained window sizes.
- [ ] CMake ownership and focused test registration are correct.
- [ ] Unit, UI lifecycle, process integration, device contract, failure-recovery, stress, and security evidence is reported independently.
- [ ] No build, test, profiler, device, GPU, power, or runtime capability is claimed without direct evidence.

## 18. Final architectural rule

`AndroidPerformanceWindow.hpp` must remain a small declaration for a trustworthy Level 10 Android performance workspace. The quality of the feature is measured by correct ownership boundaries, explicit device/build/session provenance, truthful evidence states, safe asynchronous operation, recoverable failures, privacy, and verifiable integration with Level 2—not by the number of controls in the window or the number of Android tools it can launch.

The window must never confuse **device discovered** with **device authorized**, **APK installed** with **runtime ready**, **profiler opened** with **capture completed**, **trace imported** with **trace validated**, **layer provisioned** with **layer activated**, or **process exited successfully** with **performance evidence proven**.
