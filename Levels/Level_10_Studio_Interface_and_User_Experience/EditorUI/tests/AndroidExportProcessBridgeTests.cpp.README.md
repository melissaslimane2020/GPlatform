# AndroidExportProcessBridgeTests.cpp — Production Test Contract

> **Document status:** normative target-state specification for the test translation unit. This document defines what the test file and its supporting test infrastructure must prove when the Android export process bridge is production-ready. It is not a claim that the current implementation, tests, Windows build, Android exporter, or generated artifacts already satisfy these requirements.
>
> **Scope:** `Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/AndroidExportProcessBridgeTests.cpp`

## 1. Mission

This test translation unit is the executable verification boundary for the Level 10 Windows EditorUI adapter that launches and supervises Level 2 Android-export processes.

It must prove, with observable behavior and deterministic assertions, that:

1. A valid operation is translated into the exact intended child-process invocation.
2. Invalid, ambiguous, stale, or unsafe requests are rejected before process creation.
3. The editor-facing observation path is non-blocking and reports truthful states.
4. Cancellation, timeout, child failure, process loss, and cleanup are distinct outcomes.
5. Native process resources are owned exactly once and released on every path.
6. A process belonging to one export cannot corrupt, cancel, or publish results into another export or project context.
7. Logs and diagnostics are useful, bounded, correctly associated with the operation, and free of secrets.
8. The bridge delegates export semantics to Level 2 and never pretends that process launch or exit code zero proves a valid Android deliverable.

The test must exercise the public contract in `GPlatform/Editor/AndroidExportProcessBridge.hpp`. It must not reimplement the bridge's private algorithms in test code and then test only the duplicate implementation.

## 2. Architectural ownership and boundaries

### 2.1 Level 10: what this test owns

The test verifies the Windows process adapter and its contract with EditorUI:

- typed operation inputs and validation at the bridge boundary;
- safe Windows command-line construction;
- process creation and process-tree ownership;
- asynchronous observation and state transitions;
- cancellation and bounded shutdown;
- log routing and operation correlation;
- isolation between process instances, workspaces, and editor sessions;
- deterministic error reporting and resource cleanup.

The test does not own widgets, dialogs, project serialization, asset cooking, Android build policy, Gradle project generation, signing, APK/AAB validation, deployment, or device execution.

### 2.2 Level 2: authoritative Android export owner

The bridge delegates to the Android exporter under:

`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/`

The important command-line entry points are:

- `python/compose_android_export_manifest.py`
- `python/gplatform_android_exporter.py`

Level 2 also owns the Android profile schema, composed export-manifest schema, toolchain policy, native/shader artifact contracts, and generated Android project semantics.

The composer consumes the generic Level 2 project-export manifest, the selected Android profile, and the extracted project asset root. Its output is the versioned `gplatform.android-export.v1` manifest. The generator validates that manifest and generates the Android Studio project. The bridge tests must preserve this separation.

### 2.3 Explicitly out of scope

This test must not claim to prove:

- that the Android SDK, NDK, JDK, Gradle, Vulkan/GLES toolchains, or Android Studio are installed;
- that a device or emulator is available;
- that native libraries or shader artifacts are correct;
- that the generated Gradle project compiles;
- that an APK/AAB is signed, installable, launchable, performant, or compliant;
- that Android runtime behavior is correct;
- that a UI workflow is accessible or visually correct.

Those claims require their own Level 2, platform, host-integration, device, or artifact-validation tests.

A successful bridge process test proves only the bridge behavior and the deliberately simulated child-process behavior.

## 3. Test design principles

### 3.1 Real behavior, not success-shaped mocks

Tests must execute the real bridge implementation. A controlled child-process fixture may simulate external tool behavior, but it must be a real process with a real process identifier, exit status, standard handles, wait state, and termination behavior.

Do not replace `CreateProcessW`, `WaitForSingleObject`, `GetExitCodeProcess`, or handle ownership with a fake that simply returns success for every call. If a narrow injectable platform seam is introduced to make deterministic failure injection possible, retain a smaller set of real Win32 integration tests that exercise the actual OS path.

### 3.2 Determinism

- No test may depend on the developer's current working directory.
- No test may depend on a globally installed Android SDK/NDK/JDK, Android Studio, device, emulator, network, or signing credentials.
- Use a unique temporary root per test case and clean it through RAII.
- Use explicit deadlines rather than arbitrary long sleeps.
- Use synchronization events, pipes, or fixture-created marker files to coordinate child behavior.
- Avoid timing assertions that depend on machine speed except for generous upper bounds that detect UI-thread blocking.
- Tests must be repeatable in Debug and Release configurations.
- Every test failure must identify the case, operation, expected state/result, and observed value.

### 3.3 Assertions remain active

Use a test assertion mechanism that is active in every supported configuration. Do not rely on `assert` if Release configuration can compile assertions out. A failed assertion must cause a non-zero test exit code.

The test runner must report the number of executed, passed, and failed cases. A final “all passed” line may be printed only if every registered case actually ran and passed.

### 3.4 Test isolation

Each case owns its own:

- temporary directory;
- process instance;
- child fixture configuration;
- log file;
- operation identifier;
- synchronization resources;
- expected output set.

Tests must not share mutable global counters, process handles, logs, or workspace state. Parallel test execution must not cause collisions.

## 4. Public contract and expected state model

The production bridge contract should distinguish the following lifecycle states, whether represented directly by the public enum or by a stable result type:

| State | Meaning |
|---|---|
| NotStarted | No process has been created for this operation. |
| Starting | Request validation and process creation are in progress. |
| Running | The child process exists and has not reached a confirmed terminal state. |
| Cancelling | Cancellation has been requested but process termination is not yet confirmed. |
| Succeeded | The child terminated and the operation-specific process-level success criteria passed. |
| Failed | The child failed or a required process operation failed. |
| Cancelled | Cancellation was requested and termination was confirmed under the documented policy. |
| TimedOut | The operation exceeded its deadline and timeout handling reached a confirmed result. |
| Lost / Indeterminate | The bridge cannot establish a trustworthy terminal result. |

A terminal result must be stable and repeatable. Repeated observation after completion must not erase the exit code, operation identity, failure category, or log path.

A successful `Start...` call means only that process creation was accepted. It is not evidence that the child completed, that the manifest was composed, or that an Android project was generated.

If the existing public API cannot represent these distinctions, tests should expose the missing contract rather than inventing false expectations or silently mapping every non-success state to `Failed`.

## 5. Required test suites

The test translation unit should be organized into named cases or small suites. The following matrix is the minimum target, not a claim about current coverage.

### 5.1 Construction, initial state, and ownership

1. A new process object reports `NotStarted`.
2. Its process ID is zero and no log/result from an earlier operation is visible.
3. Polling before start is safe, repeatable, and does not create a process.
4. Destruction of an idle object is safe and idempotent.
5. Copy construction and copy assignment remain prohibited if the API owns unique native handles.
6. A second start while an operation is active is rejected with a stable busy error.
7. A new operation cannot begin until the previous operation is terminal and its resources have been released or explicitly transferred.
8. Repeated `Close` calls are safe and do not double-close a handle.
9. Closing a completed operation preserves a retrievable terminal result according to the public contract.
10. The process identifier is not reported as a live child after the OS process handle has been released.

### 5.2 Windows argument quoting and command construction

Test `QuoteWindowsArgument` against a table of independently specified expected values:

- empty argument;
- plain ASCII token;
- spaces and tabs;
- embedded double quote;
- one backslash before a quote;
- multiple consecutive backslashes before a quote;
- trailing backslashes in an unquoted token;
- trailing backslashes inside a quoted argument;
- newline and vertical-tab characters if accepted by the contract;
- non-ASCII Unicode, including characters outside the basic multilingual plane;
- long but valid arguments;
- explicit rejection of arguments or total command lines exceeding supported Windows limits.

Test the complete command line, not just isolated quoting. Include executable path, script path, option/value pairs, repeated options, and arguments that resemble shell syntax:

- `&`, `|`, `<`, `>`, `^`, `%`, `!`, `(`, `)`, semicolons, quotes, and leading dashes;
- strings that look like `..` traversal;
- strings beginning with `--output` or containing spaces;
- Unicode project and workspace paths.

The test must prove that these values arrive as the intended argument vector in the child fixture. A string-equality test of the quoting helper alone is insufficient.

The implementation must use a separate executable/application-name parameter and a mutable command-line buffer for `CreateProcessW`. It must not launch `cmd.exe`, PowerShell, or another shell to interpret the arguments.

### 5.3 Request validation and path containment

For every operation entry point, test both valid and invalid cases:

- empty GPlatform root;
- missing or non-regular Python executable;
- missing composer or generator script;
- directory supplied where a regular file is required;
- missing project-export manifest;
- malformed or unreadable manifest input;
- missing Android profile;
- malformed profile JSON;
- missing extracted project root;
- workspace does not exist;
- workspace is not writable;
- generated-project path is empty;
- generated-project path is an existing non-empty directory;
- generated-project path is an existing regular file;
- path contains traversal components;
- canonical path escapes the approved exporter root;
- symlink/reparse-point escape where supported by the filesystem;
- case-only path differences on case-insensitive Windows volumes;
- paths with spaces and Unicode;
- path changes between initial validation and process creation.

Validation must be performed at the point of use, not only when a UI field is first selected. A path's type as `std::filesystem::path` does not establish that it is trusted.

The bridge must not infer the repository root from the current directory, silently choose another Python executable, repair a profile, or fall back to another script version.

### 5.4 Operation-specific preconditions

**Manifest composition**

- Accept only the approved Level 2 composer entry point.
- Require the generic project export manifest, Android profile, extracted asset root, and workspace.
- Require the output manifest to be inside the operation workspace.
- Verify that the profile/workspace relationship matches the actual Level 2 contract; do not rely on a superficial string comparison of uncanonicalized paths.
- Ensure the child receives the exact `--asset-root` and `--output` values.
- Ensure the output path is unique to the operation or protected by an explicit workspace lock.

**Project generation**

- Require the composed manifest generated for the same operation and project revision.
- Require the destination policy to be satisfied before launch.
- Pass the exact output destination to Level 2.
- Reject a destination that would overwrite unrelated non-empty user data.
- Do not infer successful generation from the presence of a directory alone.

**Open existing project**

- Require an explicit caller/user action.
- Require an existing generated project directory.
- Never run automatically as a side effect of manifest composition or project generation.
- Do not start if the generated project belongs to another workspace or stale operation.
- Preserve a distinct operation kind and log identity.

**Generic script command**

- Restrict the API to approved Level 2 Android exporter scripts and typed argument vectors.
- Reject arbitrary scripts outside the exporter root.
- Reject shell fragments as executable instructions; shell-looking text is merely an argument.
- Keep script allowlisting and path canonicalization separate from argument quoting.

### 5.5 Process launch and standard handles

Use a real controlled child process fixture to prove:

1. The expected executable is started.
2. The expected working directory is applied.
3. The child receives the expected argument vector.
4. stdin is closed or connected to the documented non-interactive input.
5. stdout and stderr reach the intended log destination.
6. The child does not inherit unrelated editor handles.
7. Parent copies of inheritable handles are closed after process creation.
8. Process and thread handles are closed on all successful and failed launch paths.
9. A failed `CreateProcessW` call reports the captured Win32 error, not a later overwritten `GetLastError`.
10. Failure while creating the log, null input, process attribute list, or handle list leaves no child and no leaked handles.
11. A partially initialized process-creation request is cleaned up in reverse acquisition order.
12. A failed launch does not leave a stale process ID or falsely active state.

The child fixture must support deterministic modes such as immediate success, non-zero exit, delayed exit, large output, malformed progress, and waiting for a cancellation signal. It must not run Android tools.

### 5.6 Polling and UI responsiveness

- Poll while the child is running and verify `Running`.
- Poll repeatedly before completion without blocking.
- Poll after completion and verify a stable terminal result.
- Verify exact exit code retrieval, including zero and representative non-zero values.
- Verify that a wait API used by the UI path is non-blocking.
- Verify that a slow child cannot stall the caller's UI/control thread.
- Verify that a wait failure is not silently interpreted as success.
- Verify that a failed exit-code query preserves an explicit indeterminate/failure result and does not discard the only diagnostic handle/result prematurely.
- Verify that repeated polling cannot overwrite the original failure reason.
- Verify that an already terminated child is not incorrectly reported as running because a handle was closed or reset too early.

If a blocking wait is offered for background orchestration, it must be a separate API with an explicit deadline and must not be called by the UI-facing polling path.

### 5.7 Exit outcomes and truthfulness

Test at least:

- child exits with code zero;
- child exits with a non-zero code;
- child terminates before the first poll;
- child terminates between two polls;
- child cannot be queried for its exit code;
- process handle becomes invalid or wait reports an unexpected result;
- child exits zero but expected output is missing;
- child exits zero but expected output is malformed;
- child exits zero but output belongs to a different operation;
- child exits non-zero after writing partial output.

A zero exit code may establish process-level success only. Artifact validity must be verified by the owning Level 2 output-validation contract. The bridge must never report “APK built”, “signed”, “installable”, or “ready on device” based only on exit code zero.

### 5.8 Cancellation and termination

Cancellation is a lifecycle transition, not a boolean shortcut.

Required cases:

1. Cancel before start follows the documented idempotent behavior and does not claim a process was cancelled.
2. Cancel while running requests termination of the correct operation.
3. Repeated cancel requests are safe.
4. Cancel after natural process exit preserves the natural exit result.
5. Cancel after completion does not rewrite success/failure as cancellation.
6. A child that exits during the cancellation race is observed correctly.
7. A child that ignores graceful cancellation is terminated after the configured grace period.
8. Cancellation is bounded by a documented deadline.
9. Cancellation returns success only when the process-tree termination policy has been confirmed.
10. A timeout while waiting for termination is reported as indeterminate/failed cleanup, not successful cancellation.
11. The final exit code and cancellation reason are preserved.
12. The bridge does not close the only process handle while the process may still be running.
13. Cancellation of one instance cannot terminate another instance's child.
14. Cancellation must not block the UI thread.

The target implementation should use a Windows Job Object or an equivalently proven process-tree ownership mechanism. Terminating only the immediate Python process is insufficient if it can spawn Gradle, Java, CMake, or other descendants.

### 5.9 Destructor, Close, and resource cleanup

Test destruction under all lifecycle points:

- idle;
- launch rejected;
- process starting, if the API exposes that state;
- running;
- cancelling;
- succeeded;
- failed;
- timed out;
- lost/indeterminate.

Prove that:

- destruction never waits indefinitely;
- no child or descendant is orphaned;
- all owned handles are closed exactly once;
- no handle is closed while another thread is using it;
- the final result is not falsely upgraded to success;
- cleanup failure remains observable through a result/diagnostic channel;
- repeated cleanup is safe;
- no global process state is required to release an instance.

A destructor must not silently hide a failed termination attempt. If a bounded shutdown cannot be confirmed, the contract must define how that failure is reported and who retains responsibility for the child.

### 5.10 Logs and diagnostics

- Log file creation failure prevents launch and returns a useful error.
- Each operation uses a unique log path.
- Concurrent operations never truncate or append to each other's logs.
- Existing logs are not silently destroyed unless an explicit replacement policy allows it.
- stdout and stderr are captured as documented.
- Large output does not exhaust process memory.
- Log path remains available after completion.
- Failure diagnostics include operation kind, operation ID, process ID when available, stage, exit code when available, and Win32 error code when relevant.
- Diagnostic text is stable enough for tests but does not depend on localized OS prose.
- Sensitive values (signing passwords, access tokens, private-key material, secret environment variables) never appear in logs or test failure output.
- A missing log is distinguished from an empty log.
- Disk-full, permission-denied, path-too-long, and sharing-violation errors are tested.

If structured progress is introduced, test its version, parsing, malformed records, unknown fields, monotonic sequence, operation identity, and stale-message rejection. Do not infer progress percentage from elapsed time or ordinary log text.

### 5.11 Timeouts and hung children

- A child exceeding the operation deadline enters the timeout path.
- Timeout uses a monotonic clock.
- Timeout does not depend on wall-clock changes or local timezone.
- A timed-out child is cancelled/terminated according to the bounded shutdown policy.
- A child that exits exactly at the timeout boundary has deterministic race semantics.
- A timeout does not report a successful export.
- Timeout diagnostics identify the stage and configured duration.
- A child that never emits output is still monitored.
- A child that continuously emits output cannot evade its deadline.
- Cleanup after timeout releases all resources or reports what could not be released.

### 5.12 Concurrency and operation isolation

Use multiple real child processes and multiple bridge instances:

- two exports run concurrently in distinct workspaces;
- each process receives only its own paths and arguments;
- logs remain separate;
- cancelling operation A does not affect operation B;
- failure in A does not alter B's state;
- operation IDs are unique;
- repeated operations do not reuse stale process IDs, logs, exit codes, or errors;
- two attempts to use the same locked workspace are rejected or serialized according to the contract;
- one project switching in the EditorUI does not allow an older operation to publish into the new project context;
- late completion from an old project revision is rejected by the caller's operation/generation token;
- concurrent Poll/Cancel/Close calls are either thread-safe by contract or explicitly rejected as unsupported;
- no data race exists around native handles, state, process ID, log path, or result storage.

ThreadSanitizer-equivalent tooling where available, Windows Application Verifier, and stress repetition should complement deterministic assertions. A passing single-run concurrency test is not proof of race freedom.

### 5.13 Security and adversarial inputs

Test:

- shell metacharacters passed as literal arguments;
- command-line injection attempts;
- executable path substitution;
- script path outside the approved Level 2 exporter root;
- `..` traversal and alternate separators;
- symlink/reparse-point escape;
- malicious or malformed manifest/profile path values;
- untrusted environment variables;
- unexpected inherited handles;
- log path traversal;
- pre-existing destination directory with unrelated files;
- a child that creates unexpected files outside its workspace;
- oversized argument and log payloads;
- Unicode normalization and case-collision edge cases.

Security assertions must verify actual effects, not merely that a validation helper returned false. For example, an injection string must be observed as one literal child argument and must not start an additional process.

### 5.14 Failure injection and recovery

Inject failures at every acquisition and transition boundary:

- canonicalization;
- input file inspection;
- workspace inspection;
- log directory/file creation;
- null stdin creation;
- process attribute-list sizing/allocation/initialization;
- handle-list configuration;
- process creation;
- initial state publication;
- polling/wait;
- exit-code retrieval;
- graceful cancellation;
- forced termination;
- termination wait;
- handle closure;
- result publication.

For every injected failure, verify:

1. The correct failure category is returned.
2. The original OS error code is captured before cleanup can overwrite it.
3. No resource acquired earlier is leaked.
4. No child is left unowned.
5. The operation does not remain falsely active.
6. The instance can be safely reused only if the documented reset rules permit it.
7. A subsequent valid operation is not poisoned by stale error/result state.

A test that only checks a non-empty error string is not sufficient.

## 6. Test fixture architecture

### 6.1 Controlled child executable

Use a small, deterministic test-only child executable (or a clearly isolated equivalent fixture) with modes such as:

- `--report-argv`: write a structured record of received arguments and current directory;
- `--exit-code N`: exit with a selected code;
- `--sleep-ms N`: remain alive for a bounded interval;
- `--wait-for-marker PATH`: wait for a test-controlled marker;
- `--write-stdout` / `--write-stderr`: emit known output;
- `--write-large-output`: exercise log growth limits;
- `--spawn-child`: create a descendant for process-tree tests;
- `--ignore-graceful-cancel`: exercise forced termination;
- `--write-marker PATH`: establish a precise synchronization point.

The fixture must not require Python, Android SDK/NDK/JDK, Gradle, network access, credentials, or a physical device.

If the public API currently requires a Python executable plus script path, introduce a narrowly scoped process-launch abstraction or test seam rather than pretending that an arbitrary test executable is a Python interpreter. Keep the production allowlist intact; do not weaken production security merely to make a test easy.

### 6.2 Temporary filesystem fixture

Provide RAII helpers for:

- unique temporary root creation;
- test workspace creation;
- synthetic manifest/profile files;
- dummy approved exporter scripts where a path-only validation case requires them;
- generated-project destinations;
- log inspection;
- recursive cleanup with error reporting.

The helper must not delete a path outside its own unique temporary root. Cleanup failure must be reported rather than silently ignored.

### 6.3 Clock and synchronization control

Prefer an injectable monotonic clock and synchronization primitives for deadline/race tests. The real Win32 integration suite must still verify actual process waiting and termination.

Do not make tests pass by adding arbitrary sleeps to production code. Test synchronization belongs in fixtures and test seams.

### 6.4 Native handle accounting

Where practical, use process handle-count snapshots, Application Verifier, or a narrowly scoped handle tracker to detect leaks across repeated start/poll/cancel/destroy cycles. A stable process handle count after cleanup is supporting evidence, not a substitute for checking each acquisition failure path.

## 7. Test organization and naming

Keep one discoverable test executable, but separate cases internally into clear suites:

- `ArgumentQuoting`
- `RequestValidation`
- `OperationArguments`
- `ProcessLaunch`
- `PollingAndExit`
- `Cancellation`
- `Timeouts`
- `CleanupAndOwnership`
- `LogsAndDiagnostics`
- `ConcurrencyAndIsolation`
- `Security`
- `FailureRecovery`
- `LongRunningStability`

Test names must describe the behavior proven. Do not use names such as `FullAndroidExportWorks` unless the test genuinely drives and validates the entire Android export pipeline. The bridge test should remain honest about its layer boundary.

## 8. CMake and CTest integration

The owning build file is:

`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/CMakeLists.txt`

The current intended target identity is `GPlatformAndroidExportProcessBridgeTests`, registered as `GPlatform.AndroidExportProcessBridge` under `GPLATFORM_BUILD_TESTS`.

The build contract must ensure:

1. The test executable is created only when `GPLATFORM_BUILD_TESTS` is enabled.
2. It links the real `GPlatformEditorUI` target.
3. It uses C++20 and the same compatible Windows/CRT configuration as the library.
4. Assertions remain active in all supported configurations.
5. The controlled child fixture is built as a test-only target and is not shipped as production code.
6. CTest registration is stable and has accurate labels, including `editor`, `android`, `export`, `process`, `integration`, `concurrency`, and `security` where separate test registrations exist.
7. Timeouts are declared for tests that intentionally exercise hung or delayed children.
8. Tests do not invoke Python, Android SDK/NDK, Gradle, Android Studio, network services, or devices during CMake configure.
9. No `file(GLOB)` is used to discover test sources.
10. The test does not change global compiler flags, global CRT selection, or unrelated targets.
11. Build/test outputs are placed under the configured build directory, never inside source directories.
12. A test target's existence is not reported as proof that it compiled or passed.

If suites are registered separately, retain the stable aggregate test name or provide a clear CTest grouping so existing developer workflows remain usable.

## 9. Required test execution and evidence

On a supported Windows/MSVC environment, the reference commands are:

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON
cmake --build build --config Debug --target GPlatformAndroidExportProcessBridgeTests
ctest --test-dir build -C Debug --output-on-failure -R GPlatform.AndroidExportProcessBridge
```

For a wider EditorUI regression pass:

```powershell
cmake --build build --config Debug --target GPlatformEditorUI
ctest --test-dir build -C Debug --output-on-failure -L editor
```

These are reference commands, not recorded results. A report must state exactly which command was executed, on which supported environment, and whether it passed. If the assistant has not run the Windows/MSVC build, it must say so. A source review, CMake registration, or successful Git commit is not a test result.

The test report should include:

- compiler and Windows version;
- build configuration;
- exact target built;
- exact CTest filter and command;
- number of cases executed/passed/failed;
- whether real child-process integration cases ran;
- whether process-tree tests ran;
- whether failure injection ran;
- known skipped cases and the reason for each skip.

## 10. Relationship to neighboring tests and modules

This test is intentionally narrow. It complements, but does not replace:

- `ConfigurationEditorAdapterTests.cpp`: configuration adapter and policy integration;
- `EditTransactionTests.cpp`: edit transaction and revision conflict behavior;
- `EditorEditIsolationTests.cpp`: editor data isolation and sandbox behavior;
- Level 2 Android exporter tests: manifest composition, schema validation, generation, toolchain, artifact integrity, and Android-specific semantics;
- WindowsEditorHost integration tests: application composition, UI lifecycle, project switching, and delivery of asynchronous results to the correct editor context.

The Android performance and shader windows may call related Level 2 tools, but their UI state and test coverage must remain separate. This test must not couple the Android export process bridge to those windows or merge their workspaces.

## 11. Current baseline observations (not acceptance criteria)

At the inspected `main` revision, the existing test translation unit is a small standalone smoke test. It checks several quoting examples, the initial `NotStarted` state, cancellation before start, and rejection of two invalid request shapes. It does not currently establish real process launch, child argument delivery, process-tree containment, cancellation races, timeout behavior, concurrent isolation, handle leak freedom, or artifact validity.

The current public state enum exposes `NotStarted`, `Running`, `Succeeded`, and `Failed`. The target-state test contract above requires more precise distinctions for cancellation, timeout, and indeterminate cleanup. Tests must not simulate those states until the production API can report them truthfully.

The current source starts a Windows child process and redirects stdout/stderr to a log file. The current lifecycle code uses direct process termination and a bounded wait, but the target contract requires process-tree ownership, explicit timeout semantics, durable terminal results, and proof that termination was confirmed before reporting cancellation. The current generic script entry point also needs a strict approved-script boundary and canonical path checks.

The existing CMake target is conditionally registered under `GPLATFORM_BUILD_TESTS` and links `GPlatformEditorUI`. The test infrastructure described above is the desired expansion; it must not be described as present until the relevant fixture, test cases, and CMake targets actually exist.

## 12. Production acceptance gates

The test file and its supporting fixture are production-grade only when all applicable gates below are proven:

- [ ] Real bridge implementation is exercised; tests do not duplicate its logic.
- [ ] Argument quoting is tested end-to-end against the child-observed argv.
- [ ] All four operation paths have precondition and argument-delivery coverage.
- [ ] Executable/script allowlisting and canonical path containment are enforced.
- [ ] Launch and every partial-initialization failure path are covered.
- [ ] Polling is non-blocking and terminal results are stable.
- [ ] Exit code, timeout, cancellation, and indeterminate outcomes remain distinct.
- [ ] Cancellation and destruction cannot orphan child processes or descendants.
- [ ] Handle ownership and cleanup are verified across failure paths.
- [ ] Logs are unique, bounded, correlated, and secret-safe.
- [ ] Concurrent operations are isolated and race-tested.
- [ ] Security tests verify actual process effects, not just helper return values.
- [ ] Failure injection proves recovery and cleanup.
- [ ] No test requires external Android tooling, network access, or private credentials.
- [ ] CMake/CTest registration is accurate and gated by `GPLATFORM_BUILD_TESTS`.
- [ ] Windows/MSVC execution evidence is recorded without overclaiming.
- [ ] Level 2 remains the sole owner of Android export semantics and artifact validation.

**Definition of done:** this test suite is complete when it can repeatedly demonstrate that the EditorUI bridge safely launches, observes, cancels, isolates, and cleans up real child processes under normal, adversarial, concurrent, and failure conditions—while reporting only what the bridge itself has actually proven.
