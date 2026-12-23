# CommandSchedulingTests.cpp — Normative Test Contract

**Owner:** Level 11 — Control, Commands and Automation  
**System:** CommandScheduling  
**Test source:** `tests/CommandSchedulingTests.cpp`  
**Primary public contract:** `include/GPlatform/Scene/SceneCommandScheduler.hpp`  
**Runtime command owner:** Level 3 — SceneManager / `SceneCommandProcessor`  
**Language:** C++20  
**Status:** Normative specification for the required test quality and evidence. This document defines what the test suite must prove; it is not a claim that every capability described here is already implemented or currently passing.

---

## 1. Purpose

`CommandSchedulingTests.cpp` is the executable correctness contract for the scheduling boundary in GPlatform. It must prove that scheduled work becomes eligible at the correct time, is dispatched under the documented execution policy, follows legal lifecycle transitions, and reports the actual outcome of the command processor rather than merely reporting that a callback was invoked.

The test suite must protect the distinction between:

1. **Scheduled:** a valid request has been accepted and assigned a stable identity.
2. **Due:** its temporal eligibility condition has been reached.
3. **Dispatched:** the scheduler has handed the work to the designated execution path.
4. **Executing:** the execution path is actively processing the work.
5. **Completed:** the underlying operation returned a result that satisfies the success contract.
6. **Failed, cancelled, paused, deferred, or recovery-required:** a non-success outcome with an explicit and inspectable reason.

A due time is not proof of dispatch. Dispatch is not proof of execution. Callback return is not automatically proof of successful command application. The suite must assert these distinctions through observable state and real side effects.

The test file is not an alternative scheduler implementation, a mock command processor, a benchmark harness, or a place to encode assumptions about private data structures. It verifies the public behavior promised by CommandScheduling and the integration behavior owned by the Level 11 orchestration boundary.

## 2. Normative design principles

Every test in this file must follow these principles:

- **Determinism:** use an injected/fake clock or explicit time values for temporal behavior. Unit tests must not sleep for real durations to wait for a deadline.
- **Observable outcomes:** assert lifecycle state, execution counts, result details, and relevant domain state; do not assert only a return value from `Pump`.
- **Real integration:** where a test claims scene-command integration, it must invoke the actual Level 3 `SceneCommandProcessor` through the supported public interface.
- **Fail closed:** missing, expired, malformed, or untrusted authorization context must never be interpreted as permission.
- **No early execution:** an operation must not be dispatched before its effective due time and required preconditions.
- **No accidental duplication:** rescheduling, retry, repeating execution, cancellation races, and recovery must preserve the documented logical job identity and idempotency semantics.
- **Explicit ownership:** tests must respect the owner-thread rule for Scene/World mutation and the scheduler's declared threading contract.
- **Isolation:** every case owns its scheduler, scene, clock, temporary storage, and test data unless shared state is the explicit subject of a concurrency test.
- **No hidden timing assumptions:** boundary conditions must be tested at just-before, exactly-at, and just-after the deadline.
- **No false claims:** a test may cover only capabilities exposed by a real contract and implementation. Planned persistence, distributed dispatch, retry, or calendar scheduling must not be reported as tested merely because a test name or README mentions them.

## 3. Ownership and dependency boundaries

CommandScheduling owns the decision **when** a command becomes eligible for dispatch and the scheduling lifecycle around that decision. It does not own:

- parsing command text or defining the scene-command language;
- Scene, World, Entity, or component identity and mutation;
- the source of truth for authenticated identity, roles, or grants;
- the command dependency graph or transaction implementation;
- durable command history or the storage engine;
- a generic worker pool or the platform's event/message loop;
- UI state, editor widgets, or user-facing presentation.

The tests must respect these boundaries:

| Concern | Canonical owner | What this test may prove |
|---|---|---|
| Time eligibility, job identity and lifecycle | CommandScheduling (Level 11) | Correct scheduling and lifecycle behavior through its public API |
| Parsing and applying scene commands | SceneManager (Level 3) | Real dispatch and resulting Scene/World state |
| Identity and authorization policy | CommandPermissionSystem / trusted application identity service | Scheduler asks for current trusted context at the required boundary and denies when unavailable |
| Dependency planning | CommandDependencyGraph | Integration only through the declared owner contract; do not reproduce graph logic here |
| Transactional effects | TransactionalCommandExecution and domain owners | Verify only the scheduler's hand-off and the reported final outcome |
| Durable history | CommandHistoryStore | Verify integration when a real history contract is connected; do not emulate a store in this test |
| Test support for SceneCommandProcessor | SceneManager-owned test support target | Link the shared real implementation; do not compile a duplicate private copy in this test executable |

A Level 11 test may include Level 3 headers and link the owner-provided test-support target for integration. It must not move Level 3 behavior into Level 11 or create a second implementation to make the test pass.

## 4. Required test organization

The source may remain a single executable entry point if that is the repository's established target shape, but the cases must be clearly grouped and named by behavior. As the suite grows, cases should be factored into helper functions or fixtures without hiding assertions or coupling unrelated cases.

Recommended logical groups:

1. Input validation and job identity.
2. Deadline and clock semantics.
3. Pause, resume and reschedule.
4. One-shot and repeating execution.
5. Lifecycle transitions and terminal-state retention.
6. Cancellation and shutdown.
7. Callback result and exception handling.
8. Real SceneCommandProcessor integration.
9. Authorization at dispatch time.
10. Concurrency and reentrancy.
11. Resource lifetime and bounded growth.
12. Durable persistence and recovery, only when a real persistence contract exists.
13. Security and hostile-input boundaries.
14. Stress and performance, in a separate opt-in target when required.

The ordinary `GPlatform.CommandScheduling` test must remain fast, deterministic and suitable for routine CTest execution. Long-running stress, soak, benchmark, hardware, or multi-process recovery cases must be registered separately and must not silently lengthen the normal unit test.

## 5. Input validation and identity

The suite must establish that a scheduling request is either accepted as a valid job or rejected without leaving a partially registered job.

Required cases:

- valid callback and valid deadline are accepted;
- empty/null callback is rejected with a documented error;
- negative delay and negative repeat interval are rejected;
- zero repeat interval has a precisely documented one-shot meaning;
- unsupported or invalid time values are rejected before registration;
- duration conversion and deadline arithmetic do not silently overflow;
- job identifiers are unique within their documented scope;
- identifier exhaustion fails explicitly rather than wrapping to a live identifier;
- failed scheduling does not consume externally observable resources or leave a ghost job;
- unknown identifiers return the documented not-found result for Get, Cancel, Pause, Resume and Reschedule;
- identifiers remain associated with the same logical job through pause, resume, reschedule and repeat cycles.

Tests must not assume that identifiers are globally persistent across process restarts unless that is explicitly part of the public contract.

## 6. Clock and deadline semantics

Temporal correctness is a core responsibility and must be tested without wall-clock sleeps.

### 6.1 Monotonic time

For a monotonic clock, prove:

- work is not dispatched when `now < dueTime`;
- work becomes eligible at `now == dueTime`;
- work remains eligible when `now > dueTime`;
- an ineligible job has no callback side effect and no execution-count increment;
- a due job is not dispatched more than once for the same one-shot occurrence;
- multiple jobs with different deadlines are not dispatched prematurely;
- equal-deadline ordering follows a documented deterministic tie-break policy, or is explicitly unspecified and never relied upon by tests;
- large time jumps follow the declared missed-deadline policy;
- scheduler decisions use monotonic time for elapsed-time calculations and are not destabilized by wall-clock adjustments.

The test clock must allow exact boundary assertions. A test that sleeps and checks that a callback probably ran is not an acceptable substitute.

### 6.2 Wall-clock scheduling

When absolute wall-clock scheduling is supported, tests must prove:

- conversion from a wall-clock instant to a monotonic deadline uses a consistent captured pair of clock readings;
- a deadline already in the past follows the documented immediate-due policy;
- future deadlines are not dispatched early;
- wall-clock changes after conversion do not unexpectedly change an already accepted monotonic delay;
- invalid or unrepresentable conversions fail explicitly;
- UTC offsets, time zones, daylight-saving transitions, and ambiguous/nonexistent local times are handled by a documented calendar-time layer rather than guessed by the monotonic scheduler.

The scheduler core must not silently interpret a local date/time without an explicit time-zone policy. Calendar recurrence and daylight-saving policy belong in a clearly defined layer above the monotonic deadline mechanism.

## 7. Pause, resume and reschedule

Tests must verify both state and effective deadline.

### Pause

- only states allowed by the public contract can be paused;
- pausing preserves the documented remaining delay or absolute-time semantics;
- a paused job is not dispatched even when the former deadline passes;
- repeated pause requests have a deterministic documented result;
- pausing a terminal or unknown job is rejected without mutation;
- pause at, before, and after the deadline follows one consistent rule.

### Resume

- only a paused job can be resumed;
- the effective due time is reconstructed from the documented pause policy;
- resuming does not create a second job or duplicate callback;
- resume after shutdown or expiry follows the lifecycle contract;
- repeated resume requests do not extend or shorten the deadline accidentally.

### Reschedule

- a pending or paused job receives one new effective deadline;
- the old deadline can no longer dispatch the job;
- rescheduling does not duplicate the callback or change the job identity;
- rescheduling to a past deadline follows the immediate-due rule;
- invalid reschedule input leaves the previous valid schedule intact;
- concurrent reschedule and dispatch have a documented linearization point and exactly one winning outcome.

The test must inspect the public snapshot after each transition rather than inferring the deadline from callback timing alone.

## 8. Repeating jobs and missed occurrences

Repeating work must have an explicit recurrence policy. Tests must not assume a recurrence rule that is absent from the contract.

At minimum, prove:

- the first occurrence uses the requested initial due time;
- one Pump cycle cannot cause an unbounded catch-up burst;
- the number of executions after a large time jump matches the declared missed-occurrence policy;
- the next due time is derived from the documented recurrence anchor (previous scheduled time, completion time, or another explicit rule);
- callback execution duration does not accidentally drift the schedule unless fixed-delay semantics are intended;
- a failed occurrence follows the declared retry/stop/continue policy;
- cancellation stops future occurrences;
- pause and resume preserve the declared recurrence phase;
- rescheduling a repeating job changes the correct next occurrence without creating parallel recurrence chains;
- arithmetic near clock/duration limits fails safely;
- repeating work cannot monopolize the dispatch loop or starve other due work.

If the product supports both fixed-rate and fixed-delay recurrence, they must be separate explicit policies with separate tests. If only one is supported, the other must not be implied by vague wording such as “repeat every N seconds.”

## 9. Dispatch, execution and lifecycle state machine

The test suite must verify legal transitions, not merely the existence of enum values.

The lifecycle model must distinguish the accepted, due, dispatching, executing, paused, completed, failed, cancelled, deferred/retry-pending, and recovery-required states to the extent those states exist in the public contract.

For every supported transition, test:

- the valid source and destination states;
- rejection of illegal transitions;
- state visibility during execution;
- the point at which execution count increments;
- the final state after success, rejection, exception, cancellation, or retry;
- whether terminal states are immutable;
- whether a terminal job can be queried until explicit retention/pruning removes it;
- whether pruning removes only eligible terminal jobs;
- whether pruning during active execution is safe;
- whether snapshots remain internally consistent while state changes.

A scheduler must never report Completed solely because a callback was entered or because a deadline elapsed. Completion must be derived from the actual result contract.

### Execution count semantics

The public contract must define whether the count represents attempts, callback invocations, successfully applied occurrences, or committed operations. Tests must use that exact definition and distinguish attempts from successful applications. A retry must not be mistaken for a new logical schedule.

## 10. Callback and result handling

Callbacks are external code from the scheduler's perspective. The scheduler must define exception and result handling and protect its own invariants.

Required cases:

- successful report with one or more applied operations;
- report with rejected operations;
- report with zero applied operations where that is not a valid success;
- mixed applied and rejected operations, with explicit partial-result semantics;
- diagnostics present with success and failure;
- empty summary/error fields;
- standard exception;
- non-standard exception;
- callback that requests cancellation;
- callback that queries its own job;
- callback that schedules another job;
- callback that pauses/reschedules/cancels another job;
- callback failure does not prevent independent due jobs from being processed according to the dispatch policy;
- error conversion preserves useful diagnostic context without leaking sensitive data or corrupting text encoding.

The scheduler must not collapse a partial application into an unqualified success. Where the underlying command processor supports transactions, tests must assert the resulting world state and the transaction's actual outcome.

## 11. Cancellation and shutdown

Cancellation is a lifecycle operation, not merely removal from a vector.

Tests must cover:

- cancellation before due time;
- cancellation after due time but before dispatch;
- cancellation racing with the transition to dispatching;
- cancellation while a callback is executing;
- cancellation requested from inside the callback;
- repeated cancellation;
- cancellation of paused and repeating jobs;
- CancelAll with a mixture of pending, paused, executing and terminal jobs;
- accurate count returned by CancelAll;
- no callback after cancellation has won the documented race;
- cancellation requested during execution is observed at the documented safe point;
- shutdown prevents new work from being accepted after the shutdown boundary;
- orderly shutdown waits for, cancels, or reports in-flight callbacks according to the declared policy;
- destruction cannot leave callbacks holding dangling references to scheduler-owned or domain-owned objects.

The test must avoid undefined behavior and data races in its own fixtures. A concurrency test must coordinate threads with barriers/latches/promises or equivalent deterministic synchronization rather than timing guesses.

## 12. Threading, reentrancy and race behavior

The public API must state which operations are thread-safe and which thread owns execution and Scene/World mutation. Tests must enforce that exact contract.

At minimum, when cross-thread scheduling is supported, cover:

- concurrent Schedule calls and unique IDs;
- concurrent Get and Snapshot while jobs transition;
- concurrent Cancel/Pause/Resume/Reschedule requests;
- Cancel versus dispatch;
- Reschedule versus dispatch;
- Pause versus dispatch;
- CancelAll versus dispatch and shutdown;
- simultaneous Pump calls if and only if concurrent Pump is part of the supported contract;
- callback reentrancy into scheduler APIs;
- scheduler destruction/shutdown while producers are active;
- no callback runs while an internal scheduler mutex is held if callbacks are permitted to call scheduler APIs;
- no data races on snapshots, callbacks, cancellation flags, job state, or ID allocation;
- no deadlock or starvation under sustained contention.

The scheduler's documented owner-thread dispatcher model must be respected: a test must not mutate a Scene from an arbitrary worker merely because scheduling itself is thread-safe. Scene integration must execute on the designated owner thread or through the approved owner-thread dispatcher.

Concurrency coverage must be separate from deterministic unit cases when it requires thread orchestration. Run under an available race detector or sanitizer where supported and record when such tooling is unavailable.

## 13. Real SceneCommandProcessor integration

At least one integration path must use the actual Level 3 implementation and verify real domain effects.

Required integration scenarios:

1. A valid scheduled scene command does not mutate the scene before its due time.
2. At the due boundary it is dispatched through the real `SceneCommandProcessor`.
3. The resulting entity/component/transform/name state matches the command's intended effect.
4. Scene dirty/version/revision signals follow the SceneManager contract.
5. An invalid or rejected command produces a failed/rejected scheduled outcome and no false success.
6. A processor exception or domain failure is surfaced through the scheduler's result contract.
7. The selected entity/target is still valid at execution time; stale or missing targets fail safely.
8. Multiple commands preserve the processor's ordering and transaction semantics.
9. Cancellation before dispatch prevents domain mutation.
10. The scheduler does not parse or reinterpret command text itself.

These tests must assert both the scheduler snapshot and the actual Scene/World state. A mocked callback may be used for isolated scheduler behavior, but it cannot satisfy the real integration requirement.

The shared `SceneCommandProcessor.cpp` implementation must be supplied through the SceneManager-owned `GPlatformSceneCommandProcessorTestSupport` target (or its current canonical replacement). The same implementation must not be compiled independently into multiple test executables. This follows `Levels/TEST_OWNERSHIP.md`.

## 14. Authorization and security

A scheduled job is not a permanent authorization grant. Authorization must be checked against the current trusted identity and current policy at the dispatch/execution boundary required by the platform contract.

Tests must prove:

- permission lookup is not performed prematurely if the contract requires dispatch-time resolution;
- a grant revoked after scheduling prevents execution;
- a role downgrade after scheduling prevents operations no longer permitted;
- an expired or missing session fails closed;
- an unavailable permission service fails closed;
- malformed or incomplete permission context is rejected;
- the scheduled payload cannot self-assert a stronger role or subject identity;
- a job cannot execute against a scene/project/session outside its authorized scope;
- a job created by one identity cannot be silently executed as another identity unless explicit delegation is part of the contract;
- diagnostic output does not disclose credentials, tokens, or protected resource data;
- cancellation and inspection endpoints enforce their own access-control policy where exposed to users or remote callers.

Tests should use controlled fake identity/authorization providers at the boundary, while also retaining integration coverage against the actual authorization service contract. A fake provider is not proof that the production identity service is integrated.

## 15. Lifetime and resource safety

The scheduler must have an explicit ownership contract for every object captured by a scheduled callback.

Tests and fixtures must verify:

- referenced Scene and domain objects outlive the job or are held through a safe ownership mechanism;
- cancellation/pruning releases callback captures when safe;
- completed/failed/cancelled jobs do not retain large resources indefinitely beyond the documented retention policy;
- destruction does not invoke a callback after its captured resources have expired;
- no double release, use-after-free, dangling reference, or leak is introduced by pause/resume/repeat/cancel/prune;
- callback destruction and capture cleanup are safe with respect to locks and reentrancy;
- large job counts remain bounded by configured admission/retention limits;
- allocation failure during job creation leaves the scheduler consistent;
- job ID and deadline arithmetic overflow is handled explicitly.

Use sanitizers, leak tools, or targeted lifetime instrumentation where available. Do not claim leak freedom or memory safety based solely on code inspection.

## 16. Persistence, restart and recovery boundary

The product-level CommandScheduling specification requires durable scheduling if the product advertises that accepted jobs survive normal shutdown and restart. This test file must only claim such coverage after a real persistence API and storage implementation exist.

When durability is implemented, add integration/recovery cases proving:

- accepted jobs are committed to storage before they are reported durable;
- clean shutdown and process restart restore the correct pending/paused/repeating jobs;
- a crash between persistence and dispatch does not silently lose an accepted job;
- a crash after dispatch but before outcome persistence follows an explicit at-least-once/exactly-once-effect policy;
- duplicate recovery does not duplicate domain effects;
- terminal state and execution history survive restart according to retention rules;
- corrupt, truncated, unsupported-version, or partially written records fail safely;
- schema migration is versioned, validated and atomic;
- storage write failure is visible to the caller and does not falsely mark the job accepted/durable;
- temporary files, locks, checkpoints and journals are cleaned or recovered safely;
- concurrent process access follows an explicit locking/ownership policy;
- recovery is idempotent and can be repeated after another crash.

A volatile in-memory scheduler must not be described as durable. Tests must not simulate restart by merely constructing a second scheduler over shared in-memory objects and call that crash recovery.

## 17. Retry, backoff and idempotency boundary

If retries are part of the supported contract, test them independently from recurrence:

- retryable and non-retryable error classification;
- maximum attempt count;
- bounded exponential or other documented backoff;
- deterministic jitter source where jitter is used in tests;
- next-attempt deadline and retry state visibility;
- retry cancellation;
- no retry for permanent validation or authorization rejection unless explicitly allowed;
- retry after transient dispatch/transport/storage failure;
- preservation of logical job identity across attempts;
- idempotency key stability across attempts;
- no duplicate side effect when the prior attempt's outcome is uncertain;
- dead-letter or terminal-failure behavior after retry exhaustion, if provided.

A repeating job is a new scheduled occurrence according to recurrence rules; a retry is another attempt to complete the same logical occurrence. Tests must never conflate these semantics.

## 18. Resource limits, fairness and overload

The scheduler must define admission limits and dispatch budgets so that an unbounded producer or a large due batch cannot exhaust memory or monopolize the owner thread.

When the corresponding controls exist, test:

- maximum active jobs and rejection/backpressure at the limit;
- bounded callback work per Pump cycle;
- fair ordering among equal-priority jobs;
- priority aging or starvation prevention if priorities are supported;
- maximum recurrence catch-up work;
- bounded snapshot/report allocation;
- pruning/retention limits;
- overload recovery after consumers catch up;
- deterministic behavior when capacity is exhausted.

Do not add arbitrary performance thresholds to correctness tests. Performance thresholds belong in an explicitly configured benchmark or performance test with documented hardware, build mode, workload and measurement method.

## 19. Test implementation quality

The test source itself must be production-quality:

- use the repository-approved test framework and its assertion/reporting facilities where available;
- if a standalone assertion-based executable remains the approved project convention, ensure assertions remain enabled in every tested configuration, including Release, and fail the process with a non-zero exit code on any failed check;
- never put required side effects inside an assertion expression, because disabled assertions could skip the operation;
- avoid global mutable fixtures and hidden test-order dependencies;
- keep each test independent and repeatable;
- use descriptive case names and diagnostics that identify the violated contract;
- avoid brittle assertions against private layout, implementation-specific container order, or exact error wording unless wording is part of the public API;
- test stable error codes/categories where available and inspect human-readable messages only where the message itself is a contract;
- ensure all resources are cleaned up on both success and failure;
- keep test helper code smaller than the behavior it is intended to clarify;
- do not use sleeps, arbitrary retry loops, random seeds without recording them, or uncontrolled system time in deterministic unit tests;
- do not use mocks to claim integration, persistence, security, or recovery that the mock bypasses.

A test must fail for the intended defect. Mutation-oriented review should ask whether removing a guard, changing a comparison from `<=` to `<`, skipping a state update, or invoking a callback twice would make the relevant case fail.

## 20. CMake and CTest contract

The official test target is `GPlatformCommandSchedulingTests` and its stable CTest identity is `GPlatform.CommandScheduling`, subject to the repository's current target naming policy.

The build integration must:

- compile the test source only when `GPLATFORM_BUILD_TESTS` is enabled;
- link the public CommandScheduling target;
- link the real owner-provided SceneCommandProcessor test-support target for integration coverage;
- avoid compiling `SceneCommandProcessor.cpp` directly into multiple independent test executables;
- keep production targets free of test-only dependencies and definitions;
- preserve active assertions/checks in Debug and Release;
- apply compiler-specific options only to the relevant compiler;
- register the test with stable labels and a bounded timeout;
- keep concurrency/recovery/stress suites separately selectable when their cost warrants it;
- obey `Levels/CMake.md`, `Levels/TEST_OWNERSHIP.md`, and the root CMake policy;
- avoid adding test-only include roots that bypass the owner-exported public interface.

CMake configuration is not evidence that a test compiled or ran. CTest registration is not evidence that it passed.

## 21. Required coverage matrix

The final suite must maintain a traceable mapping between contract areas and executable cases.

| Area | Minimum proof |
|---|---|
| Input validation | Invalid requests are rejected without partial registration |
| Identity | IDs are unique, stable for a job and fail safely at exhaustion |
| Deadline | Before/at/after boundary behavior is exact |
| Clock conversion | Wall-clock conversion and monotonic behavior are explicit |
| Pause/resume | Remaining-time or absolute-time semantics are preserved |
| Reschedule | Old deadline is invalidated without duplication |
| Repetition | Recurrence and missed-occurrence policy are deterministic |
| State machine | Legal transitions succeed; illegal transitions fail unchanged |
| Result handling | Success, rejection, partial result and exceptions are distinct |
| Cancellation | Pre-dispatch and in-flight cancellation follow a defined race policy |
| Concurrency | Supported cross-thread operations are race-free and deadlock-free |
| Reentrancy | Callbacks can or cannot reenter according to the documented contract |
| Scene integration | Real processor dispatch produces correct World/Scene effects |
| Authorization | Current trusted permission is checked at execution boundary |
| Lifetime | Captures and referenced domain objects remain valid |
| Persistence | Restart/crash behavior is proven only with real durable storage |
| Retry | Attempts, backoff and idempotency are distinct from recurrence |
| Overload | Admission, fairness and dispatch budgets are bounded |
| Diagnostics | Failure reason and execution outcome are inspectable and safe |
| Packaging | Public header and transitive dependencies are consumable by supported clients |

A coverage row is not complete because a test has a matching name. The test must execute the behavior and assert the resulting observable state.

## 22. Execution and evidence protocol

Run the narrow target first, then the broader related suite on a supported environment. Example commands from the repository root:

```powershell
cmake -S . -B build -A x64 -DGPLATFORM_BUILD_TESTS=ON
cmake --build build --config Debug --target GPlatformCommandSchedulingTests
ctest --test-dir build -C Debug -R "^GPlatform\\.CommandScheduling$" --output-on-failure
```

Also validate Release so test checks cannot be disabled by configuration:

```powershell
cmake --build build --config Release --target GPlatformCommandSchedulingTests
ctest --test-dir build -C Release -R "^GPlatform\\.CommandScheduling$" --output-on-failure
```

Where supported, run concurrency and lifetime tests under the relevant sanitizer/race tooling. Run persistence and restart tests only after a real persistence contract is available. Run benchmarks separately from correctness tests.

Every verification report must state:

- exact repository commit SHA;
- operating system, compiler, CMake and build configuration;
- exact configure/build/test commands;
- process exit codes;
- number of tests passed, failed, skipped and not run;
- whether the result is source inspection, compilation, unit execution, integration execution, sanitizer execution, or package validation;
- any unavailable test category and the concrete reason it was not run.

The assistant or developer must not claim Windows/MSVC build success without an actual Windows/MSVC execution result. A source review, a successful configure, or a present CTest entry is not a test pass.

## 23. Acceptance criteria

This test suite is acceptable as the authoritative CommandScheduling contract only when:

1. Time behavior is deterministic and boundary-tested.
2. Invalid scheduling inputs cannot create partial jobs.
3. Job identity and lifecycle transitions are stable and inspectable.
4. Pause, resume, reschedule and cancellation obey explicit semantics.
5. Repeating work and missed deadlines follow a documented recurrence policy.
6. Callback outcomes, partial results and exceptions are reported accurately.
7. Cancellation and shutdown races have defined and tested outcomes.
8. Thread-safety guarantees are documented and tested at the supported boundaries.
9. Scene integration invokes the actual SceneManager command processor and verifies domain effects.
10. Authorization is resolved from the current trusted context at the required execution boundary.
11. Resource lifetime and callback capture cleanup are safe.
12. Persistence/recovery claims are backed by a real store and restart/fault tests, or are explicitly marked unsupported.
13. Retry and recurrence are separate concepts with separate idempotency semantics.
14. Admission, fairness and resource limits are tested wherever exposed.
15. Failures are diagnosable without leaking protected information.
16. The test target is registered, correctly linked, portable within the supported toolchain, and active in Release.
17. No duplicate owner implementation is compiled to satisfy the test.
18. Each claimed behavior is linked to a test that was actually executed.
19. No placeholder, fake success, disabled assertion, or swallowed exception can make a failing case appear successful.
20. The final report distinguishes implemented, integrated, tested, verified, not run, blocked and planned capabilities.

## 24. Explicit non-claims

This file does not by itself prove:

- durable scheduling or process-restart recovery;
- exactly-once execution across crashes or distributed nodes;
- calendar recurrence, time-zone or daylight-saving correctness;
- production identity-provider integration;
- race freedom on every platform;
- performance at arbitrary job counts;
- leak freedom;
- package/install correctness;
- full Level 11 integration.

Each requires its own implementation path and evidence. The suite must remain honest about the boundary it has actually verified.

## 25. Related contracts

- `Levels/Level_11_Control_Commands_and_Automation/README.md` — Level 11 responsibilities, security and lifecycle principles.
- `Levels/Level_11_Control_Commands_and_Automation/CommandScheduling/README.md` — product-level scheduling semantics and acceptance requirements.
- `Levels/Level_11_Control_Commands_and_Automation/CommandScheduling/include/GPlatform/Scene/SceneCommandScheduler.hpp` — public scheduler API contract.
- `Levels/Level_3_3D_World_and_Scenes/SceneManager/include/GPlatform/Scene/SceneCommandProcessor.hpp` — parser, report and command-application boundary.
- `Levels/TEST_OWNERSHIP.md` — test placement and shared test-support ownership.
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — canonical domain ownership and dependency direction.
- `Levels/CMake.md` and root `CMakeLists.txt` — build, test and packaging policy.
- `.gplatform-agent/03_ARCHITECTURE_AND_ENGINEERING_STANDARDS.md` — C++, lifecycle, concurrency, resource, security and evidence standards.

---

**Final rule:** A scheduled command test is successful only when it proves the expected temporal decision, the actual dispatch path, the resulting lifecycle state, and the real observable effect (or the correct absence of an effect). The presence of a test, a successful callback invocation, or a green build alone is never sufficient evidence of scheduler correctness.
