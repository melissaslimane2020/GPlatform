# AndroidExportProcessBridge.hpp — Production Contract and Engineering Specification

> **Document type:** normative target-state specification for the public header. This document defines what the header and the process bridge must guarantee when production-ready. It is not a statement that every requirement is implemented or verified in the current source tree. A declaration, test name, generated file, or successful process launch is not proof of a complete Android export.

## 1. Purpose

`AndroidExportProcessBridge.hpp` defines the Level 10 EditorUI boundary for starting, observing, cancelling, and releasing the lifetime of external Android export tools owned by Level 2.

The bridge exists to let the editor coordinate long-running project-export work without embedding Python exporter logic, filesystem packaging rules, Android SDK/Gradle logic, signing policy, native compilation, or project-content ownership inside the UI layer.

Its responsibility is deliberately narrow:

1. Accept a fully specified export operation and its validated inputs.
2. Resolve and validate the intended Level 2 tool entry point and execution context.
3. Launch the process without invoking a command shell.
4. retain the operating-system process/job handles safely.
5. expose non-blocking progress/state observation and a truthful terminal result.
6. support bounded, explicit cancellation and deterministic resource cleanup.
7. provide enough structured diagnostics for EditorUI to explain failure and recovery.

It is a process-lifecycle adapter, not an Android exporter, project serializer, package builder, signing service, Gradle wrapper, or Android Studio implementation.

## 2. Architectural ownership

### 2.1 Level 10 ownership

Level 10 owns the user-facing workflow and presentation:

- collecting user intent and presenting the export configuration;
- associating an operation with the active project/workspace;
- showing queued/running/cancelling/succeeded/failed/cancelled/timed-out states;
- displaying progress only when backed by real progress data;
- presenting logs and actionable diagnostics;
- asking for explicit confirmation before destructive or externally visible actions;
- keeping the UI responsive while a child process runs;
- preventing a result from an old project/window/session from being applied to a new context.

The bridge must not own EditorUI widgets, windows, dialogs, selection state, project model state, or layout state.

### 2.2 Level 2 ownership

Level 2 remains the sole owner of Android export semantics and generated artifacts. The bridge delegates to the Android exporter tools under:

`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/`

The relevant tool chain includes the manifest composer, the project generator, versioned JSON schemas, Android profiles, native/shader artifact inputs, toolchain metadata, and Level 2 exporter tests.

The composer consumes the generic Level 2 project export manifest, an Android profile, and the extracted project asset root, then produces the versioned Android export manifest. The generator consumes that composed manifest and creates the Android project. The bridge must preserve this separation and must not duplicate validation or generation rules in C++.

### 2.3 Forbidden dependencies and behavior

The bridge must not:

- implement project/asset cooking or dependency-closure calculation;
- invent or silently repair Android profile values;
- rewrite manifests or generated Gradle files itself;
- decide renderer, ABI, SDK, NDK, signing, privacy, ads, or native-library policy;
- report an APK/AAB as built, installable, signed, or playable merely because a child process exited with code zero;
- open Android Studio automatically after generation;
- run a shell command, interpolate untrusted text into shell syntax, or rely on the current process directory;
- block the editor/UI thread waiting for a build;
- share mutable process state between Creator Studio, Audio Mixer, or unrelated editor workspaces.

The EditorUI and Audio Mixer remain separate workspaces. The bridge is an EditorUI service and must not create shared visual state with the Audio Mixer.

## 3. Public-header design requirements

The header should remain a small, stable, self-contained public contract.

### 3.1 Includes and platform boundary

- Include only the standard-library headers and the minimal Windows declarations required by the public API.
- Keep Windows-specific implementation details out of the public surface where practical; prefer an opaque/private implementation or a narrowly scoped native-handle abstraction.
- Do not define or overwrite process-wide SDK macros such as `NOMINMAX`, `WIN32_LEAN_AND_MEAN`, `WINVER`, or `_WIN32_WINNT` from a public header. Platform configuration belongs to the build target or a dedicated platform configuration header.
- Guard Windows-only declarations clearly. Unsupported platforms must fail at compile/configuration time with a deliberate, understandable contract rather than accidentally exposing an unusable API.
- Use C++20-compatible declarations, explicit ownership, `[[nodiscard]]` for operations whose result must be handled, and `noexcept` only where the implementation can genuinely guarantee it.
- Avoid exposing raw mutable command-line strings, implementation buffers, or borrowed pointers whose lifetime is unclear.

### 3.2 Request model

The request type should describe all inputs required for one operation and no hidden global state. Its fields should have documented semantics, validation rules, and ownership/lifetime expectations.

The conceptual request must cover:

| Input | Contract |
|---|---|
| GPlatform root | Canonical repository/install root from which the Level 2 exporter is resolved. Must not be guessed from the process current directory. |
| Python executable | Explicit, validated interpreter path selected by the toolchain/environment policy. |
| Project export manifest | Completed Level 2 generic export manifest; must be a regular file and must belong to the intended export workspace/project operation. |
| Android profile | Versioned profile selected by the user or project policy; must be validated by the Level 2 composer. |
| Workspace root | Dedicated per-operation workspace with controlled permissions and sufficient free space. |
| Extracted project root | Canonical extracted/cooked project root inside the allowed workspace boundary. |
| Generated project | Explicit destination for the generated Android Studio project; must not overwrite unrelated user data. |

The contract should additionally carry or derive a stable operation identifier, project identity/revision, request generation token, operation kind, and cancellation/deadline policy. These values prevent stale results and make diagnostics traceable.

Paths must be represented as `std::filesystem::path`, but path type alone does not make a path trusted. All paths must be canonicalized and checked at the point of use, with clear rules for paths that do not yet exist.

### 3.3 Operation model

Expose named operations for the supported workflows rather than requiring callers to assemble undocumented argument strings:

1. **Compose manifest:** call the Level 2 composer with the generic project export manifest, Android profile, extracted project root, and output manifest inside the operation workspace.
2. **Generate project:** call the Level 2 generator using the composed manifest and an explicit generated-project destination.
3. **Open existing project:** perform only after an explicit user action; invoke the documented Level 2 open-existing workflow or the configured Android Studio integration. It must never be an implicit side effect of generation.
4. **Run validated script command:** if a generic script entry point is retained, constrain it to approved Level 2 exporter scripts and typed argument lists. It must not become an unrestricted arbitrary-command execution API.

Each operation must define its preconditions, expected outputs, working directory, log destination, timeout policy, and success criteria.

### 3.4 State model

The public state model should distinguish at least:

- `NotStarted`
- `Starting`
- `Running`
- `Cancelling`
- `Succeeded`
- `Failed`
- `Cancelled`
- `TimedOut`
- `Lost` or an equivalent state when the operating-system result cannot be determined.

A terminal state is immutable for that operation. A subsequent operation must receive a new operation identity and reset state explicitly; it must not silently reuse stale exit codes, errors, log paths, or process identifiers.

A boolean return from `Start` means only that process creation was accepted by the operating system. It does not mean manifest composition or project generation succeeded. Success is reported only after observing process termination, obtaining its exit code, and applying the operation's result-validation rules.

### 3.5 Result and diagnostic model

The API should expose a structured result containing, at minimum:

- operation ID and operation kind;
- terminal state;
- process ID when available;
- exact exit code when available;
- start/end timestamps and elapsed duration;
- log path;
- primary failure category and human-readable message;
- native Win32 error code where applicable;
- whether cancellation was requested and whether it was confirmed;
- whether expected output validation succeeded;
- any warnings that do not invalidate the operation.

Error output parameters may remain as a compatibility layer, but the preferred contract is a typed result/error object. Error messages must not contain secrets, signing passwords, access tokens, or unredacted environment values.

## 4. Process lifecycle and resource ownership

### 4.1 Single-operation ownership

An instance owns at most one active process operation. Starting a second operation while one is active must fail deterministically with a specific busy/already-running error. Parallel exports require separate operation instances and separate workspaces.

The bridge owns every native handle it creates. Ownership must be explicit and singular:

- process handle;
- job-object handle (or equivalent process-tree ownership mechanism);
- any temporary pipe, event, or log handles;
- process attribute-list storage;
- any cancellation/wait synchronization objects.

Every failure path must release all resources already acquired. Partial initialization must not leak handles or leave an untracked child process.

### 4.2 Process-tree containment

Production operation should use a Windows Job Object configured for process-tree lifetime management. The child must be assigned to the job before it can escape supervision, with a documented policy for breakaway and nested jobs.

The required shutdown policy is:

1. request graceful cancellation through a supported child-process protocol when available;
2. wait only for a bounded grace period on a worker/control thread;
3. terminate the owned job/process tree if graceful cancellation expires;
4. observe termination within a bounded deadline;
5. preserve the final exit/cancellation result and close all handles.

The destructor must not perform an unbounded wait or unexpectedly stall the UI thread. Destruction of an active bridge must follow a documented, bounded policy and must not orphan a process tree. If termination cannot be confirmed, report that condition through diagnostics rather than claiming successful cancellation.

### 4.3 Polling and waiting

UI-facing observation must be non-blocking. Polling must use a zero-timeout readiness check or consume an asynchronously published result. It must never call an indefinite wait.

If a blocking wait API is required for tests or background orchestration, it must be a separate explicitly named method, accept a deadline/cancellation token, and reject calls from the UI thread where thread identity can be established.

Repeated polling after a terminal result must return the same terminal result and must not accidentally erase it. Polling before start must return `NotStarted`, not fabricate a failure or success.

### 4.4 Close and reset semantics

Separate these concepts:

- **Cancel:** request that the child stop.
- **Poll/Observe:** retrieve current or final state.
- **Close/Release:** release native resources after the operation has terminated or ownership has been safely transferred.
- **Reset:** prepare the instance for a new operation only after the previous operation is terminal and all old result data has been captured.

A method named `Close` must not ambiguously mean “terminate now”, “forget the result”, and “close a handle” at once.

## 5. Command construction and injection resistance

### 5.1 No shell

Launch the configured executable directly with `CreateProcessW` (or the platform-equivalent process API). Do not use `cmd.exe`, PowerShell, `ShellExecute`, shell operators, or a concatenated command interpreted by a shell.

Pass the executable path separately as the application name. Build the mutable Windows command-line buffer according to the Windows C-runtime argument parsing rules. The quoting routine must correctly handle:

- empty arguments;
- spaces and tabs;
- embedded quotes;
- runs of backslashes before quotes;
- trailing backslashes before a closing quote;
- Unicode paths and arguments;
- maximum command-line length and explicit rejection when exceeded.

The argument vector is the source of truth. Callers must not provide a pre-quoted free-form command string.

### 5.2 Executable and script allowlisting

The Python interpreter must be an explicitly selected, validated executable. The script must resolve beneath the approved Level 2 Android exporter root and match an operation-specific allowlist. Canonicalization must reject traversal, unexpected reparse-point/symlink escapes, directories where files are required, and paths outside approved roots.

The bridge must not silently fall back to a different Python interpreter, script, exporter version, or current directory.

### 5.3 Environment and working directory

Set the working directory explicitly to the operation workspace or another documented Level 2 directory. Never inherit an accidental working directory from the editor.

Use a controlled child environment. Preserve only required environment values, apply explicit Android SDK/NDK/JDK/toolchain configuration, and avoid leaking unrelated editor credentials or secrets. Record the effective non-secret toolchain identity for diagnostics.

## 6. Standard streams, logs, and observability

- Redirect stdout and stderr to a controlled log destination, or to separate streams if severity/source distinction is required.
- Keep stdin closed or connected to a controlled non-interactive input source unless an explicit protocol requires otherwise.
- Restrict inherited handles to the exact handles required by the child.
- Ensure all inheritable handles are closed in the parent after process creation.
- Create log directories safely and report failures before attempting process creation.
- Use per-operation unique log files; do not silently truncate a log from another active or previous export.
- Apply access-control permissions appropriate for project/build output.
- Redact secrets and sensitive paths where policy requires; never log signing passwords or private-key material.
- Bound log growth or provide rotation/streaming so a noisy child cannot exhaust disk or memory.
- Make the log path available before the operation starts where possible, and preserve it after terminal completion.
- If progress is required, use a versioned machine-readable progress protocol on a dedicated pipe/file. Do not infer percentage from log text or elapsed time.

The bridge must distinguish “no progress information available” from “0% complete”.

## 7. Filesystem and output safety

Every operation must use a unique workspace or a safely locked workspace. Validate that required inputs exist and have the expected file/directory type. Validate destination policy before starting.

For generated output:

- refuse to overwrite a non-empty destination unless the user explicitly selected a safe replacement workflow;
- never recursively delete an arbitrary destination as implicit cleanup;
- stage output in a temporary sibling/workspace location when the Level 2 tool supports it;
- validate the completed output before promoting it to its final location;
- preserve or quarantine failed partial output for diagnosis according to policy;
- report cleanup failures separately from the primary export failure;
- defend against path traversal and symlink/reparse-point escape;
- account for concurrent exports and name collisions.

The bridge performs only boundary checks and result validation. The Level 2 exporter remains responsible for manifest schema validation, asset closure, content-document hashing, native-library metadata, shader artifact validation, generated project structure, and Android toolchain semantics.

## 8. Operation workflows and success semantics

### 8.1 Manifest composition

Preconditions:

- the generic Level 2 project export manifest exists and is complete;
- the Android profile exists and is versioned;
- the extracted project root is valid and belongs to the same export operation;
- the workspace exists and is writable;
- the Python interpreter and composer script are approved.

The composer must validate its inputs and emit the versioned `gplatform.android-export.v1` manifest. The bridge may report composition success only when the child exits successfully and the expected output exists, is a regular file, can be parsed, and passes the agreed schema/identity checks.

### 8.2 Project generation

Preconditions:

- composition succeeded for the same operation/project revision;
- the composed manifest is the expected version and is inside the workspace;
- the generated-project destination satisfies overwrite policy;
- toolchain/profile inputs are still consistent with the manifest.

The generator remains responsible for Android project generation. A zero exit code alone is insufficient if the expected generated project or required metadata is missing. The bridge must not report a native library, APK, AAB, signing result, emulator launch, or playable runtime unless Level 2 produces and validates explicit evidence for that artifact/capability.

### 8.3 Open existing project

Opening an existing generated project is a separate user-initiated action. Validate the project directory and configured Android Studio/tool integration. Report only that the open request was launched when that is all the operating system confirms; do not claim that Android Studio loaded or built the project without a separate observable acknowledgement.

## 9. Threading and EditorUI integration

- Process creation and all potentially blocking filesystem/process work must run off the UI thread.
- The UI thread may request start/cancel and consume immutable snapshots of state/results.
- Shared state must be protected by a clear synchronization strategy; do not hold a mutex while invoking UI callbacks or performing blocking OS operations.
- Publish state transitions in a monotonic order and associate them with an operation generation token.
- Ignore late notifications/results for a closed project, replaced operation, or destroyed editor window.
- Do not call back into EditorUI while holding internal locks.
- The bridge must be safe against concurrent Poll/Cancel/Close only if the public contract explicitly promises that safety; otherwise document and enforce a single-owner-thread rule.
- The editor must remain responsive during long Gradle, CMake, Python, SDK, or packaging operations.
- A window closing must not silently convert an unfinished export into success or discard the only diagnostic record.

## 10. Failure taxonomy and recovery

The contract should classify at least:

| Category | Examples | Required behavior |
|---|---|---|
| Invalid request | missing path, wrong path type, unsupported operation | reject before process creation |
| Policy violation | script outside allowlist, destination overwrite denied | reject and explain the policy |
| Toolchain unavailable | Python missing, SDK/NDK/JDK not resolved | fail with actionable configuration detail |
| Launch failure | process creation, handle inheritance, job assignment failure | release partial resources and retain native error |
| Child failure | non-zero exit, Python exception, schema rejection | preserve exit code and log location |
| Timeout | operation deadline exceeded | request cancellation, enforce bounded termination, report timeout |
| User cancellation | explicit cancel request | distinguish requested from confirmed termination |
| Output invalid | missing/empty/corrupt/unexpected output | fail validation even if child exit code is zero |
| Process lost | wait/query failure or external termination | report unknown/abnormal termination without fabricating exit code |
| Cleanup failure | temporary files or handles cannot be released | preserve primary result and report cleanup warning/error |

Recovery must be explicit and idempotent. Retrying must create a new operation identity and must not reuse a partial manifest/project as trusted input without revalidation.

## 11. Security and trust boundaries

Treat project manifests, profile JSON, asset paths, exporter output, environment variables, and child-process logs as untrusted inputs.

Required protections:

- canonical path validation and root containment checks;
- script/executable allowlisting;
- shell-free argument passing and tested Windows quoting;
- controlled handle inheritance;
- process-tree containment and bounded cancellation;
- least-privilege child execution;
- explicit output overwrite policy;
- no secrets in command-line arguments or logs;
- redaction of signing credentials and sensitive values;
- resource limits for time, disk, log growth, and concurrent jobs;
- clear distinction between trusted toolchain binaries and project-controlled files.

The bridge must not claim that path validation alone makes a project safe. Level 2 remains responsible for parsing and validating the content formats it owns.

## 12. API evolution and compatibility

The public header should evolve deliberately:

- document ownership, thread-safety, lifetime, and error semantics for every public method;
- avoid ABI-sensitive public native-handle fields;
- use enums with explicit underlying types only when their representation is part of a real ABI contract;
- add versioned request/result fields with safe defaults or a deliberate breaking change;
- keep operation-specific options typed instead of adding unbounded string maps;
- preserve source compatibility only when doing so does not retain unsafe or ambiguous semantics;
- do not expose implementation-only helpers such as command-line buffer construction as a public API unless independently useful and exhaustively specified.

If a quoting helper remains public, it must be pure, deterministic, documented against the Windows argument parsing contract, and exhaustively tested. Otherwise keep it private and test it through the process-launch boundary.

## 13. Required verification strategy

A production claim requires evidence at several layers. The current small argument-quoting/unit test is not sufficient to establish process lifecycle, cancellation, output correctness, or Android export readiness.

### 13.1 Header/API compile tests

- include the header from multiple translation units;
- compile with strict MSVC warnings and C++20;
- verify no accidental global macro pollution;
- verify Windows-only declarations are correctly gated;
- verify copy/move/ownership semantics;
- verify no raw handle leaks through the public contract.

### 13.2 Unit tests

- all Windows argument-quoting edge cases, including empty strings, quote/backslash combinations, trailing slashes, tabs, Unicode, and command-line length limits;
- invalid request combinations and path types;
- canonical path containment and traversal/reparse-point rejection;
- state transitions and terminal-state immutability;
- repeated Poll, Poll-before-start, Cancel-before-start, duplicate Cancel, and Reset rules;
- error/result preservation and redaction;
- operation ID/generation handling.

### 13.3 Process integration tests on Windows

Use controlled test child programs/scripts, not the production Android toolchain, to prove:

- successful launch and exact argument receipt;
- working-directory and environment behavior;
- stdout/stderr redirection and log permissions;
- non-zero exit-code propagation;
- child crash/abnormal termination;
- process-handle and job-object ownership;
- child process spawning and process-tree termination;
- graceful cancellation, forced cancellation, and cancellation timeout;
- process completion racing with Cancel/Poll/Close;
- simultaneous independent bridge instances;
- parent/editor shutdown while a child is active;
- paths containing Unicode, spaces, quotes, and long components;
- failure injection at every handle/process creation step.

### 13.4 Level 2 exporter contract tests

Run the Level 2 Android Python test suite separately. These tests prove the exporter contract and generated project rules they actually exercise; they do not by themselves prove native C++ bridge lifecycle behavior, Android Java compilation, device behavior, or live SDK behavior.

The bridge integration test should invoke the real composer and generator with deterministic fixtures, then verify:

- manifest composition output and schema identity;
- generated project structure;
- expected files and hashes;
- non-zero child failure propagation;
- invalid profile/manifest rejection;
- preservation of logs and partial-output diagnostics;
- no overwrite of an existing non-empty destination;
- safe retry with a new operation workspace.

### 13.5 Editor integration tests

- UI remains responsive during a long-running child;
- state transitions are delivered on the correct UI dispatch mechanism;
- progress is not fabricated;
- cancel action updates the UI only after the cancellation result is known;
- stale operation results cannot mutate a different project/window;
- closing the window follows the documented background-job ownership policy;
- the user can open the log and understand failure/recovery steps.

### 13.6 Stress, failure-recovery, and security tests

- repeated start/finish/cancel cycles without handle growth;
- concurrent independent exports with unique workspaces/logs;
- large log output and disk-full conditions;
- workspace deletion/rename while running;
- process termination during manifest composition and project generation;
- malformed and oversized child output;
- malicious path traversal and reparse-point escape attempts;
- executable/script substitution attempts;
- environment/argument secret leakage checks;
- cancellation races and process-tree escape attempts.

### 13.7 Evidence boundaries

Report each layer independently:

- header compile;
- bridge unit tests;
- Windows process integration;
- Level 2 Python exporter tests;
- generated Android Gradle/native build;
- emulator/device/instrumentation tests;
- live Android SDK/service behavior.

Passing one layer must never be described as passing a later layer. Do not run or trigger GitHub Actions as part of this work; workflow execution remains a manual user action.

## 14. CMake and packaging expectations

The owning EditorUI CMake target must:

- compile the implementation source exactly once;
- expose the public include root to intended consumers;
- link only the platform libraries and Level 2/Level 1 public contracts actually required;
- keep implementation-only Windows libraries private where possible;
- register focused tests only when the repository's test option is enabled;
- avoid duplicate target or test registration;
- install/export the header only if EditorUI is an installed public product component, and then include all required public dependencies in the package contract.

The header must not introduce a new reverse dependency from Level 2 to Level 10. Level 2 tools must remain runnable without EditorUI.

## 15. Acceptance criteria

The header and its implementation are ready for production only when all applicable statements are true:

- [ ] Public API has documented ownership, threading, lifetime, state, and error semantics.
- [ ] Request paths are validated against explicit roots and operation policy.
- [ ] Only approved Level 2 scripts and the configured interpreter can be launched.
- [ ] Process creation is shell-free and argument passing is exhaustively tested.
- [ ] Child handles are restricted and the process tree is owned.
- [ ] Start/Poll/Cancel/Close/Reset semantics are deterministic and race-safe under the documented threading model.
- [ ] No UI-thread blocking occurs.
- [ ] Logs are unique, bounded, accessible, and redacted.
- [ ] Output validation is separate from process exit status.
- [ ] Composer and generator remain the sole owners of export semantics.
- [ ] Open-existing is an explicit user action.
- [ ] Cancellation and editor shutdown cannot silently orphan or misreport child processes.
- [ ] Unit, process integration, failure-recovery, stress, security, and EditorUI integration tests pass on the supported Windows toolchain.
- [ ] Level 2 exporter tests and later Android build/device evidence are reported separately.
- [ ] No unverified build, test, generated artifact, or runtime capability is described as complete.

## 16. Relationship to neighboring source and test files

The principal implementation counterpart is:

`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/AndroidExportProcessBridge.cpp`

The focused test entry point is:

`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/AndroidExportProcessBridgeTests.cpp`

The owning build definition is:

`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/CMakeLists.txt`

The Level 2 implementation boundary is:

`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/compose_android_export_manifest.py`

`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_exporter.py`

The Level 2 schema and tests define the export contract. This header must call those tools and respect their outputs; it must not replace them.

## 17. Final contract

`AndroidExportProcessBridge.hpp` should be a small, reliable, Windows process-orchestration boundary between the Level 10 editor experience and Level 2's Android export pipeline. Its quality is measured by safe process ownership, truthful state, non-blocking interaction, secure argument/path handling, recoverable failure, and verified outputs—not by the number of methods or by the mere presence of a process handle.

The bridge must make it impossible for EditorUI to confuse “process started” with “export succeeded”, “process terminated” with “output validated”, or “project generated” with “Android application built and playable”. Those distinctions are central to the trustworthiness of GPlatform.
