# AndroidExportProcessBridge.cpp — Production Architecture and Implementation Contract

> **Document status:** Normative target-state specification. This document defines what the implementation must guarantee when production-ready. It is not a claim that the current source already satisfies these requirements. A declared API, an existing test executable, a successful process creation, or a zero exit code alone is not proof that a complete Android export has been produced or validated.

## 1. Purpose and scope

`AndroidExportProcessBridge.cpp` implements the Windows process-lifecycle adapter used by Level 10 EditorUI to invoke Android export tools owned by Level 2. Its job is to translate a typed editor request into a safely supervised child-process operation, observe that operation without blocking the UI thread, and report a truthful result with actionable diagnostics.

The implementation is deliberately not an Android exporter. It must not become a second owner of project serialization, asset cooking, dependency closure, Android profile semantics, Gradle generation, native compilation, signing, APK/AAB packaging, installation, runtime validation, or Android Studio project semantics.

The implementation must provide these guarantees:

1. **Correct ownership:** Level 10 owns user interaction and orchestration; Level 2 owns Android export semantics and generated artifacts.
2. **Safe execution:** child processes are launched directly, with validated executable/script paths, explicit working directory, controlled environment, and no shell interpretation.
3. **Bounded lifecycle:** start, observe, cancel, terminate, and release operations have explicit deadlines and deterministic ownership.
4. **UI responsiveness:** no build, wait, filesystem scan, or log-drain operation may block the editor UI thread.
5. **Truthful results:** process creation is not export success; exit status is not artifact validity; each claim requires its own evidence.
6. **Recoverability:** cancellation, timeout, process loss, malformed output, and partial failure remain distinguishable and diagnosable.
7. **Isolation:** each operation has its own identity, workspace, logs, process ownership, and result; stale results cannot affect a different project or editor session.

## 2. Architectural ownership and dependency direction

### 2.1 Level 10 — EditorUI responsibility

EditorUI owns the workflow presented to the user: collecting export intent, selecting a project/profile, associating the operation with a project revision, displaying status, progress and diagnostics, requesting cancellation, and deciding whether to offer a subsequent action such as opening a generated project.

The bridge is an implementation detail behind that workflow. It must not own widgets, windows, dialogs, selection, editor layout, workspace presentation, or an authoritative project model. It must not call UI code from process callbacks or worker threads.

### 2.2 Level 2 — Android exporter responsibility

Level 2 is the authoritative owner of Android export behavior under:

`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/`

The bridge delegates to the Level 2 composer and generator. The composer validates and composes the generic project export manifest, Android profile, and extracted asset root into the versioned Android export manifest. The generator consumes that manifest and creates the Android Studio project. Schemas, profile policy, toolchain policy, generated project layout, and export validation remain Level 2 concerns.

The bridge may validate that required paths exist and have the expected filesystem type before launch. It must not duplicate the domain validation rules implemented by Level 2 or silently rewrite invalid inputs.

### 2.3 Forbidden ownership transfers

The bridge must not:

- calculate asset dependency closure or cook assets;
- infer, invent, normalize, or silently repair Android profile settings;
- construct Gradle project contents or modify generated project files;
- choose SDK, NDK, JDK, ABI, renderer, signing, privacy, advertising, or native-library policy;
- claim that an APK/AAB is built, signed, installable, or playable solely because a generator process returned zero;
- automatically open Android Studio after generation;
- share mutable process state with Audio Mixer or another editor workspace;
- introduce a second project, asset, runtime, or build state model.

Creator Studio and Audio Mixer remain separate workspaces and state domains. This bridge belongs to EditorUI's Android workflow and must not merge their visual interfaces or mutable state.

## 3. Public API and implementation alignment

The implementation must remain consistent with the public contract in:

`include/GPlatform/Editor/AndroidExportProcessBridge.hpp`

The public API should describe operations, not expose implementation accidents. The implementation must not depend on callers constructing an opaque pre-quoted command string or relying on undocumented global state.

### 3.1 Request semantics

The request must identify, explicitly and unambiguously:

| Field | Required contract |
|---|---|
| GPlatform root | Canonical repository or installed-tool root. Never infer it from the process current directory. |
| Python executable | Explicit interpreter selected by the configured toolchain policy. Validate it as a regular executable file. |
| Project export manifest | Completed Level 2 input manifest belonging to the requested project/revision. |
| Android profile | Selected versioned profile. Level 2 remains responsible for semantic schema validation. |
| Workspace root | Dedicated, writable, per-operation workspace with adequate free space and controlled access. |
| Extracted project root | Canonical input directory constrained to the expected project/workspace boundary. |
| Generated project | Explicit output destination with a documented no-overwrite/replacement policy. |

A production operation should also carry or be associated with a stable operation ID, project identity and revision, request generation, operation kind, creation time, deadline, and cancellation policy. If these are maintained by a higher-level coordinator, the bridge must accept an immutable correlation context and return it unchanged.

All path checks must define how existing and not-yet-existing paths are canonicalized. Lexical normalization alone is not a security boundary. The implementation must consider symlinks/reparse points, traversal, path aliases, case behavior, UNC paths, drive roots, and time-of-check/time-of-use races. Revalidate sensitive destinations immediately before use.

### 3.2 Operation entry points

Each operation must have explicit preconditions, arguments, expected outputs, working directory, log destination, timeout, and result-validation policy.

- **Manifest composition:** invoke only the approved Level 2 composer with the generic export manifest, Android profile, extracted asset root, and a per-operation output manifest.
- **Project generation:** invoke only the approved Level 2 generator using the composed manifest and a destination that satisfies the overwrite policy.
- **Open existing project:** allow only after a direct, explicit user action. It must not be an automatic side effect of successful generation. The implementation must use the documented Level 2 open-existing workflow or an explicitly configured Android Studio integration.
- **Generic script command:** if retained, constrain it to approved exporter scripts and typed argument vectors. It must not become an arbitrary executable or arbitrary-script execution facility.

A script path must resolve beneath the approved Level 2 exporter root after canonicalization. An operation-specific allowlist is required. A path that merely contains the expected filename is not sufficient proof that it is the approved script.

## 4. Process creation contract

### 4.1 Direct launch; no shell

Use `CreateProcessW` with the intended executable supplied separately as `lpApplicationName`. Do not invoke `cmd.exe`, PowerShell, `ShellExecute`, shell operators, or shell parsing. Do not treat a concatenated command string as a shell command.

The source of truth must be an argument vector. Each argument is encoded exactly once using Windows command-line quoting rules appropriate to the child runtime. The quoting implementation must correctly handle:

- empty strings;
- spaces, tabs, and other whitespace;
- embedded quotation marks;
- runs of backslashes before a quotation mark;
- trailing backslashes before a closing quotation mark;
- Unicode paths and arguments;
- arguments containing shell metacharacters (which must remain ordinary argument data);
- the Windows command-line length limit, with deterministic rejection rather than truncation.

Do not accept arbitrary pre-quoted fragments from higher-level callers. A raw-string compatibility entry point, if retained, must be narrowly scoped, documented, and prevented from becoming a general command-injection surface.

### 4.2 Executable and script validation

Before launch:

1. Confirm the interpreter is a regular file and is the configured interpreter.
2. Resolve the script against the canonical Level 2 exporter root.
3. Reject traversal and canonical paths outside the approved root.
4. Reject unexpected reparse-point/symlink escapes according to the repository's trust policy.
5. Confirm the script is a regular file and matches the operation allowlist.
6. Confirm the working directory exists and is the intended workspace.
7. Validate required input files and output destination policy.
8. Capture the exact resolved tool/script identity for diagnostics.

Do not silently fall back to another interpreter, script, Python installation, exporter version, or current directory.

### 4.3 Controlled environment

The child must receive a deliberate environment policy. Inherit only what is required by the configured toolchain and platform. Android SDK/NDK/JDK paths and other toolchain settings must come from the authoritative configuration, not be guessed by this bridge.

Do not leak unrelated editor credentials, signing secrets, access tokens, or arbitrary environment values. Never include secret values in logs or error messages. Record only non-secret toolchain identity/version information needed to reproduce a failure.

### 4.4 Startup resource acquisition

Process startup is a transaction over native resources. Every acquired handle and initialized attribute list must have exactly one owner and be released on every exit path.

The implementation must:

- validate the log parent directory and create it only under an explicit policy;
- create a unique per-operation log file rather than truncating another operation's log;
- use secure, appropriate file access and sharing flags;
- make only the required child handles inheritable;
- use an explicit handle allowlist when supported;
- initialize and destroy process-thread attribute storage correctly;
- capture `GetLastError()` immediately after a failed Win32 operation;
- close all parent copies of child-only handles after process creation;
- close the thread handle returned by process creation;
- retain the process/job handles only after successful ownership transfer;
- clean up all partially initialized state on every failure path.

The implementation must not assume that a failed initialization call has no side effects. It must follow the documented initialization and cleanup contract for each Win32 API.

## 5. Process-tree supervision and handle ownership

A production implementation must supervise the complete process tree, not only the first Python process. Android tooling may launch Gradle, Java, compiler, linker, or helper processes.

Use a Windows Job Object or an equivalently reliable process-tree ownership mechanism. Configure and assign the child according to a documented policy before the child can escape supervision. Define behavior for nested jobs, breakaway flags, assignment failure, and systems where the required job policy is unavailable.

The bridge owns every native resource it creates, including:

- primary process handle;
- process/job ownership handle;
- primary thread handle until closed;
- log and standard-stream handles;
- process attribute-list storage;
- cancellation/event/pipe handles, if introduced.

No handle may be closed twice, leaked, or accessed after release. Handle ownership must remain correct when startup fails halfway through.

### 5.1 Destructor behavior

The destructor must not perform an unbounded wait or stall the UI thread. It must not silently abandon a live child or process tree. Destruction policy must be explicit and bounded:

1. stop accepting new work;
2. request cancellation using the supported child protocol, if available;
3. wait only for a bounded grace period on a non-UI control/worker thread;
4. terminate the owned process tree if the grace period expires;
5. observe termination up to a defined deadline;
6. preserve the final outcome for the operation coordinator;
7. release handles only when ownership and termination semantics are safe.

If termination cannot be confirmed, surface an indeterminate/lost-supervision diagnostic. Never convert an unconfirmed termination into a successful cancellation.

## 6. Lifecycle state machine

A production state model should distinguish at least:

`NotStarted → Starting → Running → Cancelling → Cancelled`

and terminal outcomes:

- `Succeeded`
- `Failed`
- `Cancelled`
- `TimedOut`
- `Lost` (or a similarly explicit state when the OS result cannot be determined)

Not every transition is legal. The implementation must define and enforce a transition table. Terminal states are immutable. A new operation requires a new operation identity and explicit reset/new-instance semantics; it must not reuse stale process IDs, exit codes, errors, or log paths.

A successful return from a start method means only that the operating system accepted process creation. It does not mean the child completed successfully or that its output is valid.

### 6.1 Poll/observe

UI-facing polling must be non-blocking. It may perform a zero-timeout readiness check or consume an asynchronously published result. It must not wait for process completion.

Polling before start returns `NotStarted`. Polling while active returns `Running` or the relevant transitional state. Polling after termination returns the same terminal result consistently; it must not erase the result or make a second poll appear as `NotStarted`.

If a blocking wait is required for tests or background orchestration, it must be a separate explicitly named operation with a deadline and cancellation semantics. It must never be used by the UI thread.

### 6.2 Cancel

Cancellation is a request, not proof of termination. The implementation must distinguish:

- cancellation requested;
- graceful cancellation acknowledged;
- forced process-tree termination requested;
- process-tree termination observed;
- cancellation outcome indeterminate.

If termination fails, capture the native error and retain enough ownership to continue supervision. Do not close the only process handle merely because a wait deadline expired.

### 6.3 Close and reset

Keep these meanings separate:

- **Cancel:** request work to stop.
- **Observe/Poll:** obtain current or final state.
- **Close/Release:** release OS resources after termination or safe ownership transfer.
- **Reset/New operation:** start a new identity after the prior result has been captured.

A method named `Close` must not ambiguously terminate a process, discard its result, and close handles as one undocumented action.

## 7. Standard streams, logs, and progress

The bridge must define standard input/output/error behavior for every operation.

- Standard input should be closed or connected to a controlled non-interactive source unless a documented protocol requires input.
- Standard output and error may share a log only if loss of stream distinction is acceptable; otherwise capture them separately.
- Inherited handles must be restricted to the exact child handles required.
- Parent copies of child handles must be closed immediately after successful process creation.
- Log directories and files must be created safely and failures reported before launch.
- Log files must be unique per operation and retained after completion according to the project's retention policy.
- Log growth must be bounded or managed by streaming/rotation so a noisy tool cannot exhaust disk or memory.
- Logs must not contain signing passwords, private keys, access tokens, or unrelated environment secrets.
- Diagnostic paths and project names must be redacted where required by privacy policy.

If progress is exposed, it must come from a versioned machine-readable protocol owned by Level 2, such as a dedicated pipe or structured progress file. Never infer a percentage from elapsed time, line count, or matching arbitrary log text. “No progress information” is different from “0% complete”.

The bridge must preserve raw logs or a bounded diagnostic tail as evidence, but log parsing must not become a second exporter implementation.

## 8. Workspace and output safety

Each concurrent operation requires a unique workspace or an explicit lock that prevents conflicting writers. Inputs and outputs must be associated with the operation ID and project revision.

Before launch:

- validate all required inputs and their file/directory types;
- verify workspace ownership and writability;
- verify the generated-project destination;
- reject non-empty destinations unless the user selected a separately defined safe replacement workflow;
- reject paths that escape the allowed project/workspace roots;
- ensure logs and temporary outputs cannot collide with another operation.

Do not recursively delete arbitrary paths as implicit cleanup. If Level 2 supports staging, generate into a unique temporary destination, validate the result, then promote it using a documented atomic/rollback strategy. The bridge must not implement project generation or output repair itself.

A child failure may leave partial output. The result must report that possibility and identify the workspace for safe inspection or cleanup. Never label partial output as a completed project.

## 9. Result validation and truthful success

A child exit code is one piece of evidence, not the entire acceptance contract.

The result should distinguish at least:

1. process creation accepted;
2. child process completed;
3. exit code observed;
4. expected output exists;
5. output has the expected type and is readable;
6. Level 2 schema/semantic validation passed;
7. generated project integrity checks passed;
8. downstream Android build, signing, installation, or runtime checks passed, if those are part of a separate workflow.

The bridge should validate only the output invariants assigned to it by the Level 2 contract. Domain-specific manifest and project validation remains Level 2's responsibility. A successful generation process must not be described as a successful APK/AAB build or successful device deployment unless those separate operations actually ran and passed.

When the result is uncertain—for example, the process handle becomes invalid or the parent loses supervision—report an indeterminate/lost outcome. Do not guess success or failure.

## 10. Error and diagnostic model

Every failure should retain:

- operation ID and operation kind;
- phase (validation, workspace preparation, process creation, running, cancellation, observation, output validation, cleanup);
- stable error category;
- human-readable explanation;
- native Win32 error code when relevant;
- child exit code when observed;
- resolved executable and approved script identity;
- working directory and log location, subject to redaction policy;
- timestamps and elapsed duration;
- whether a process may still be running;
- whether partial output may exist;
- a safe next action.

Capture Win32 error values immediately after the failing call. Do not call another API before capturing the original error. Error formatting must not overwrite the original diagnostic.

Avoid generic messages that collapse distinct causes into “export failed”. Do not return success with a stale error string, and clear or replace output parameters consistently on each public call. Error reporting must be safe when optional output pointers are null.

## 11. Threading and concurrency

The implementation must document its threading contract. Unless explicitly synchronized, one instance must be controlled by one coordinator thread. Concurrent calls to Start, Poll, Cancel, Close, and destruction must either be serialized internally or rejected safely; data races on process handles, process IDs, log paths, and state are forbidden.

Long-running work and waits belong on worker/control threads. The UI thread may submit requests and read immutable snapshots only. No callbacks into UI objects may outlive their owner.

Parallel exports require separate bridge instances, operation IDs, workspaces, log files, and process-tree ownership. A busy instance must reject a second start deterministically. Results must be correlated to the originating project revision and editor session so delayed completion cannot update a newly selected project.

## 12. Security and trust boundaries

Treat paths, project manifests, profile files, script arguments, environment values, log contents, and child output as untrusted inputs unless validated by their owning domain.

Required defenses include:

- executable/script allowlisting and canonical-root enforcement;
- traversal and reparse-point escape checks;
- no shell interpretation;
- argument-vector construction and command-line length checks;
- controlled environment and explicit working directory;
- restricted inherited handles;
- least-privilege child execution;
- safe log permissions and secret redaction;
- safe output destination and overwrite policy;
- process-tree containment and bounded termination;
- no arbitrary script execution through a generic helper;
- no trust in child-reported success without the required Level 2 validation.

The bridge must not hold signing secrets or private keys. If downstream signing is supported, it belongs to the designated secure signing/toolchain component and must never expose secret material through command-line arguments or logs.

## 13. Observability and operational evidence

For every operation, provide enough non-sensitive evidence to reconstruct what happened:

- operation identity and type;
- resolved tool identity/version;
- sanitized argument metadata (never secret values);
- workspace and log references;
- start and finish timestamps;
- state transitions;
- process ID and exit code where observed;
- cancellation/timeout events;
- output-validation outcome;
- cleanup outcome.

Do not invent percentage progress or success messages. A UI-facing progress model should explicitly support indeterminate progress. The bridge should expose stable structured diagnostics so EditorUI can present concise user messages and a detailed diagnostic view without parsing arbitrary English error strings.

## 14. Testing and verification contract

The existence of a test file or CMake target is not evidence that tests have run or passed. Tests must assert externally observable behavior and clean up all child processes and temporary directories.

### 14.1 Unit tests

- Windows argument quoting: empty, whitespace, quotes, backslashes before quotes, trailing backslashes, Unicode, and maximum-length rejection.
- Path validation: missing files, directories in place of files, traversal, canonical-root escape, reparse points, and invalid workspace.
- State transitions: every legal transition and rejection of illegal transitions.
- Optional diagnostic outputs: null pointers, stale error clearing, and stable error categories.
- Result semantics: start acceptance must not be confused with process success.

### 14.2 Process integration tests

- launch a known benign test child and observe its exit code;
- successful and failing child exit codes;
- missing executable and missing script;
- invalid working directory and unwritable log destination;
- stdout/stderr capture and log retention;
- exact argument round-trip through a test child;
- Unicode executable, script, workspace, and arguments;
- no shell interpretation of metacharacters;
- inherited-handle allowlist verification;
- process handle and thread handle cleanup.

### 14.3 Cancellation and failure-recovery tests

- cancel a running child;
- cancel a child that exits concurrently;
- graceful cancellation timeout followed by forced termination;
- child that spawns a descendant, proving process-tree termination;
- termination API failure and continued supervision;
- destructor invoked while active, verifying bounded behavior and no orphan;
- repeated Poll after terminal completion;
- Close after success, failure, and cancellation;
- partial startup failure after each acquired resource;
- process loss/invalid handle and indeterminate result;
- timeout while child is still active;
- partial output retained and never reported as valid completion.

### 14.4 Concurrency and stress tests

- simultaneous independent operations with unique workspaces/logs;
- repeated start/poll/cancel cycles;
- concurrent calls against one instance according to the documented thread-safety contract;
- rapid project/session changes while operations complete;
- high-volume child output and log growth limits;
- repeated process creation/destruction to detect handle leaks;
- child-process storms constrained by configured concurrency limits.

### 14.5 Security tests

- path traversal and symlink/reparse-point escape attempts;
- executable/script outside the allowlist;
- hostile argument values and shell metacharacters;
- environment-secret non-inheritance and log redaction;
- unexpected inherited handles;
- non-empty output destination overwrite attempts;
- child process attempting to outlive its owning job;
- malformed progress/result messages;
- untrusted child output containing terminal/control characters.

Tests must be deterministic, use dedicated test fixtures, and verify process and filesystem cleanup. A test must not launch a real Android build or depend on a developer's personal SDK installation unless it is explicitly classified as an environment-dependent integration test.

## 15. Build integration and platform boundary

The implementation is compiled as part of `GPlatformEditorUI` through the EditorUI CMake target. Its Windows dependencies and compile definitions must be explicit and target-scoped.

Do not let a public header silently redefine process-wide Windows SDK macros. Prefer build-target configuration for `WIN32_LEAN_AND_MEAN`, `NOMINMAX`, `WINVER`, and `_WIN32_WINNT`. Keep Windows-specific implementation details out of unrelated consumers where practical.

The CMake contract must:

- compile the bridge only on supported platforms or provide an explicit unsupported-platform boundary;
- link only the Windows system libraries actually required;
- expose only the intended public include root;
- keep the bridge tests registered with the test suite;
- avoid accidental dependence on unrelated EditorUI implementation files;
- preserve the repository's canonical owner-level dependency direction.

Build success must be reported only when the actual target has been built in a declared environment. This document does not claim that a build has been run.

## 16. Integration sequence with the Level 2 exporter

The intended workflow is:

1. EditorUI captures the active project identity/revision and explicit Android export intent.
2. Level 2 project/asset services produce the generic export manifest and extracted/cooked asset root.
3. The bridge validates the operation envelope and launches the Level 2 manifest composer.
4. The bridge observes completion and reports the process result without blocking the UI.
5. Level 2 validates the composed Android manifest against its versioned schema and semantic rules.
6. The bridge launches the Level 2 project generator using that validated manifest.
7. The bridge observes completion and reports output-validation evidence.
8. EditorUI presents the generated project and diagnostics. Opening Android Studio requires a separate explicit user action.
9. Any subsequent Gradle build, APK/AAB packaging, signing, installation, emulator execution, or device validation is a separate operation with its own owner, state, and evidence.

A failure at any stage must stop dependent stages. A later stage must never run against a stale or partially written artifact.

## 17. Production acceptance criteria

The implementation is production-ready only when all applicable criteria are proven:

1. It delegates Android semantics exclusively to the Level 2 exporter.
2. It resolves only approved scripts beneath the canonical exporter root.
3. It launches without a shell and passes arguments without corruption or injection.
4. It uses an explicit working directory and controlled child environment.
5. It supervises the full process tree and does not orphan descendants.
6. It has bounded, truthful cancellation and destruction behavior.
7. Polling is non-blocking and terminal results remain stable.
8. All native handles and partial initialization paths are leak-free.
9. Each operation has isolated identity, workspace, logs, and output policy.
10. It cannot overwrite unrelated generated-project data implicitly.
11. It distinguishes process exit from manifest/project/artifact validation.
12. It reports structured, actionable, secret-safe diagnostics.
13. It prevents stale completion from mutating another project/session.
14. Its concurrency contract is explicit and race-free.
15. Unit, process integration, cancellation, recovery, concurrency, stress, and security tests pass in a declared Windows environment.
16. The CMake target builds and links in the supported configuration.
17. Documentation, tests, and implementation agree on all public lifecycle semantics.

## 18. Evidence and non-claims

This document specifies the required end state. It does not certify that the current implementation has process-tree supervision, graceful cancellation, controlled environment construction, canonical path enforcement, stable structured results, race-free concurrent access, output validation, or complete failure-injection coverage.

A successful call to `CreateProcessW` proves only that a process was created. A zero exit code proves only that the child reported a zero exit status. Neither alone proves that the Android project is valid, that Gradle can build it, that an APK/AAB is signed, or that the application runs on a device.

The implementation, tests, build output, and downstream Level 2 reports must supply the evidence for each claim independently.

## 19. Definition of done

The file is complete when its implementation is a small, auditable, well-tested process supervisor at the Level 10/Level 2 boundary: it safely starts the approved tool, supervises its complete lifetime, returns a stable and truthful result, preserves useful diagnostics, and never takes ownership of Android export semantics. Anything beyond that belongs in the domain owner that was designed to provide it.
