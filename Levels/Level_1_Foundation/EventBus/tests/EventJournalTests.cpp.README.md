# EventJournalTests.cpp — Durable Journal Contract and Verification Specification

> **Document type:** Normative target-state test specification.
>
> **Scope:** Defines what `EventJournalTests.cpp` must prove, how its scenarios must be isolated, and what its results can and cannot establish.
>
> **Important:** This document describes the required test contract. It is not a claim that every scenario below is already implemented in the current test source, nor that the test has passed on every supported platform.

## 1. Identity, ownership, and purpose

| Item | Contract |
|---|---|
| Product | GPlatform |
| Architecture level | Level 1 — Foundation |
| Owning subsystem | EventBus |
| Test source | `Levels/Level_1_Foundation/EventBus/tests/EventJournalTests.cpp` |
| This specification | `Levels/Level_1_Foundation/EventBus/tests/EventJournalTests.cpp.README.md` |
| Public API | `<GPlatform/Events/EventJournal.hpp>` |
| Related recovery API | `<GPlatform/Events/EventRecoveryManager.hpp>` |
| Production implementation | `Levels/Level_1_Foundation/EventBus/src/EventJournal.cpp` |
| Build registration | `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt` |
| Executable target | `EventJournalTests` |
| CTest name | `GPlatform.Events.EventJournalTests` |
| Production library | `GPlatform::Events` |
| Language | C++20 |

This test owns the behavioral verification of the **physical durable journal boundary**: record append, sequence continuity, durability outcome classification, validated replay, incomplete-tail recovery, corruption rejection, resource bounds, backup preservation, and exclusive process ownership.

It also verifies the narrow integration boundary between `EventPersistenceStore`, `EventRecoveryManager`, and `EventJournal` where a persistence record is stored and replayed. It must not become a second implementation of those components.

The central question is:

> Can a caller append and recover a bounded, ordered, integrity-checked journal without the implementation inventing a commit, reusing a sequence after an uncertain write, silently accepting corruption, discarding recoverable history, or allowing a second process to mutate the same journal concurrently?

## 2. Architectural boundary and responsibility ownership

### 2.1 What this test owns

The suite must establish, through public interfaces and observable filesystem outcomes:

- A committed append is assigned the expected one-based sequence and remains discoverable after reopening.
- A definitely-not-committed append does not consume a sequence.
- A durability-uncertain append is reported as uncertain, and the live journal refuses unsafe subsequent appends until it is reopened and rescanned.
- Replay exposes only complete records that pass format, sequence, bounds, and checksum validation.
- A demonstrably incomplete final tail may be repaired according to the public recovery contract, while the original bytes are preserved in a backup.
- Corruption in a complete record is rejected, never reclassified as a repairable tail.
- Oversized records and journals are rejected before unbounded allocation or replay.
- Replay memory remains bounded by one current record rather than growing with total journal size.
- Exclusive process ownership is obtained before recovery or journal access and remains in force for the owning object's lifetime.
- Reopening after the owning process/object releases its lease is possible and reconstructs the sequence from validated storage.
- The recovery-manager integration reports replay success/failure consistently and counts only accepted replay callbacks.

### 2.2 What belongs to other components

| Concern | Owner | Boundary of this test |
|---|---|---|
| Physical record framing, checksums, journal sequence, append status | `EventJournal` | Directly verify the public journal contract |
| Typed event payload encoding and persistence record meaning | `EventPersistenceStore` / serializer | Verify a small integration round trip; do not duplicate all serialization tests |
| Replay coordination and replay report | `EventRecoveryManager` | Verify callback acceptance, rejection, and report propagation |
| Event schema evolution and validation | `EventSchemaRegistry` / schema owners | Do not test schema governance here |
| Consumer offsets and progress | `EventCheckpointStore` | Do not treat journal sequence as a consumer checkpoint |
| Pending delivery and acknowledgement state | `EventOutbox` | Do not reproduce outbox lifecycle tests |
| Audit policy, access control, retention, and audit queries | `EventAuditStore` | Do not infer audit guarantees from journal durability |
| Retry timing, backoff, and dead-letter policy | Retry/dead-letter owners | Do not infer automatic retry from journal append |
| Distributed transport, peer identity, remote acknowledgement | Distributed EventBus owners | No network or distributed exactly-once claim |
| Filesystem/device power-loss guarantees | OS, filesystem, and storage device | Test only the durability contract and fault boundaries the platform can actually expose |

The journal stores opaque typed byte records. It must not interpret application payloads, dispatch events, execute business transactions, own consumer state, choose retention policy, or promise exactly-once external side effects.

## 3. Public contract under test

The test should include the narrow public headers it uses. Prefer:

```cpp
#include <GPlatform/Events/EventJournal.hpp>
#include <GPlatform/Events/EventRecoveryManager.hpp>
```

If a test exercises the persistence-store adapter, include its owning public header explicitly when available instead of relying on an accidental transitive include.

The public journal concepts are:

- `JournalRecord`: sequence, type, and opaque byte payload.
- `JournalAppendStatus`: `Committed`, `NotCommitted`, or `DurabilityUncertain`.
- `JournalRecoveryReport`: whether repair occurred, original/recovered byte counts, last valid sequence, backup path, and diagnostic detail.
- `JournalFaultPoint`: deterministic fault injection at `BeforeWrite` and `AfterWriteBeforeFlush`.
- `EventJournal`: append, status inspection, replay, rewrite, backup, restore, storage metrics, sequence inspection, and replay-buffer measurement.

The implementation exposes these hard admission limits:

| Limit | Public value | Test interpretation |
|---|---:|---|
| Maximum journal file size | 8 GiB | A file larger than this must be rejected |
| Maximum record payload | 64 MiB | A declared payload larger than this must be rejected |
| Record header | 24 bytes in format v1 | Parser must reject truncated or malformed headers |
| Record type length | Encoded in an unsigned 16-bit field | Empty type is invalid; test boundary and over-boundary behavior |
| Sequence | Unsigned 64-bit, one-based contiguous journal order | No silent gaps, duplicate sequence, or wraparound |

The format is versioned. Tests may construct controlled malformed byte streams to verify the public compatibility and rejection contract, but should avoid coupling ordinary behavior tests to private helper functions or in-memory implementation layout.

## 4. Non-negotiable invariants

1. **Exclusive ownership precedes access.** The process lock must be acquired before scanning, repairing, replaying, appending, rewriting, or restoring a journal.
2. **One active writer.** A second process attempting to own the same journal must fail promptly and must not modify the journal.
3. **Contiguous sequence.** Valid records begin at sequence 1 and continue without gaps in physical order.
4. **Commit honesty.** `Committed` means the configured durable-append boundary was reached. A failure whose persistence outcome cannot be known must not be reported as a definite failure or success.
5. **No unsafe sequence reuse.** An uncertain append must not allow the current object to append another record using a sequence that may already exist on disk.
6. **Reopen is authoritative.** After uncertainty, a fresh validated scan determines the durable sequence state; an in-memory guess is not authoritative.
7. **Validate before exposure.** A replay visitor must never receive a record before its complete framing, bounds, sequence, and checksum have been validated.
8. **Repair only proven incomplete tails.** A truncated final header or final record may be eligible for repair. Invalid magic/version, impossible lengths, sequence discontinuity, checksum mismatch, or corruption within a complete record are not repairable-tail conditions.
9. **Preserve evidence.** Tail repair must preserve the pre-repair bytes in a recoverable backup and report the backup location.
10. **Bound resource use.** File and record limits are checked before large allocations. Replay memory is proportional to the largest accepted record, not total journal size.
11. **No silent data loss.** Rewrite/restore/backup failures remain visible and must not be converted into success-shaped defaults.
12. **Deterministic tests.** Fault injection, temporary paths, synchronization, and process helpers must produce repeatable results without timing luck.

## 5. Required test organization

The suite should use named, independently diagnosable test cases. A failure should identify the contract area, input, and expected outcome. Avoid one monolithic `main` in which a failure gives no indication of which invariant broke.

Recommended logical groups:

1. Persistence adapter round trip and recovery-manager replay.
2. Append status and sequence transitions.
3. Tail classification, repair, and backup preservation.
4. Format, checksum, and sequence corruption rejection.
5. Record and whole-file resource limits.
6. Streaming replay and visitor behavior.
7. Process-lock acquisition, exclusion, and release.
8. Backup, restore, and rewrite integrity.
9. Failure cleanup and repeatability.

Each test case must have its own unique temporary directory or collision-resistant path. The test must not share a fixed journal filename across parallel test processes or separate invocations.

## 6. Detailed verification matrix

### 6.1 Basic append, reopen, and persistence integration

The suite must verify:

- Appending one valid typed payload returns `Committed` (or the convenience API returns true).
- The output sequence is 1 for a new journal.
- `LastSequence()` reflects the committed record.
- Reopening the journal reconstructs the same last sequence from disk.
- Replay returns exactly one record with the same type, bytes, and sequence.
- Empty payloads and the smallest valid payload are handled correctly.
- Multiple records receive contiguous sequence values and replay in append order.
- The `EventPersistenceStore` adapter stores and reopens a typed event record correctly.
- `EventRecoveryManager` reports success only when the replay callback accepts every record.

The adapter integration is a boundary test. It must not replace the dedicated serializer, outbox, checkpoint, or schema-registry suites.

### 6.2 Append outcome state machine

Use the public fault injector rather than relying on filesystem timing.

| Injected boundary | Required result | Sequence rule | Follow-up behavior |
|---|---|---|---|
| No fault | `Committed` | Advance exactly once | A later append may proceed |
| `BeforeWrite` | `NotCommitted` | Do not consume a sequence | A later valid append may use the next available sequence |
| `AfterWriteBeforeFlush` | `DurabilityUncertain` | Do not reuse the possibly written sequence | The live object must reject further appends until reopen/revalidation |

Also verify:

- `Append` returns true only for `Committed`.
- `LastAppendStatus()` reports the most recent append classification.
- A fault injector returning false for a point does not cause a failure.
- Fault injection does not leak into a later test or journal instance.
- Reopening after an uncertain result discovers the actual validated on-disk state.
- If the record is present after reopen, the next committed record follows it; if absent, the sequence is not treated as committed merely because an earlier in-memory attempt advanced.
- Sequence overflow is rejected without wraparound or sequence zero.

The test must not assert that an uncertain write is absent or present unless the fault point and platform contract guarantee that exact outcome. The defining assertion is that the API reports uncertainty and prevents unsafe continuation.

### 6.3 Incomplete-tail recovery and backup

Construct incomplete tails deliberately and deterministically.

Required cases:

- A valid journal followed by fewer bytes than a complete header.
- A valid journal followed by a complete header declaring a record whose type/payload bytes are truncated.
- A journal containing multiple valid records before the incomplete final tail.
- An empty or otherwise valid journal with a truncated first record, if the format permits that state.

For every repairable case verify:

- Construction/recovery succeeds only under the documented tail-repair policy.
- `LastRecoveryReport().repaired` is true.
- `originalBytes` and `recoveredBytes` match the actual pre- and post-repair sizes.
- `lastValidSequence` equals the last complete validated record.
- `backupPath` is non-empty and the backup exists.
- The backup preserves the original bytes exactly, including the incomplete tail.
- The active journal contains only the valid prefix after repair.
- Reopening the repaired journal does not repair it a second time.
- A new append continues at the next contiguous sequence.
- Backup cleanup is performed by the test fixture even when an assertion fails.

A backup is not optional evidence. The test must fail if repair truncates the active file without preserving the original data as promised.

### 6.4 Corruption and malformed-format rejection

A complete but invalid record must never be silently repaired or replayed.

Cover at least:

- Wrong magic value.
- Unsupported format version.
- Empty record type.
- Declared payload length above `MaxRecordPayloadBytes`.
- Sequence zero, duplicate sequence, gap, or out-of-order sequence.
- Checksum mismatch in a complete record.
- Truncated bytes inside a record that is otherwise claimed complete by its header.
- Invalid length arithmetic / overflow-shaped declarations.
- Journal file larger than `MaxFileBytes`.
- File-size or read errors where they can be injected or reproduced safely.

For each case verify that opening or replay fails with an observable error, and that no visitor receives the invalid record. If earlier records are valid, assert the documented partial-replay policy explicitly: do not assume a visitor's earlier side effects are rolled back unless the API contract promises that.

Corruption in a complete record must remain distinguishable from a physically incomplete final tail. Never broaden tail repair until it accepts checksum failures or malformed headers.

### 6.5 Resource limits and streaming replay

The suite must prove resource bounds without requiring unreasonable machine memory.

Required cases:

- Payload exactly at the accepted maximum, where a practical test profile can allocate it safely.
- Payload one byte above the maximum, rejected before payload allocation.
- Journal exactly at the accepted file-size boundary where feasible, plus a sparse-file test one byte above the limit.
- Many records whose aggregate journal size is much larger than one record.
- Replay of records with different type and payload sizes.
- Empty payload replay.
- A visitor that returns false, verifying the documented early-stop result and count.
- A visitor that throws, verifying the documented exception boundary and journal state.
- A visitor that retains no references beyond the callback.

For streaming behavior, create a multi-record journal whose total size is materially larger than its largest record. Assert that `LastReplayPeakBufferedBytes()` does not grow with total file size and matches the documented measurement definition (type bytes plus payload bytes retained by the parser). Avoid fragile wall-clock performance thresholds in this correctness test.

### 6.6 Process-wide lock contract

The lock test must use a real second process, not merely a second thread or a second object in the same process.

Verify:

- The first `EventJournal` obtains exclusive ownership.
- A second process targeting the same journal fails to acquire the lock promptly.
- The second process does not append, repair, rewrite, or otherwise mutate the journal.
- The owner can still append while it retains the lock.
- After the owner is destroyed and its OS handle/descriptor is released, a new process can acquire the journal.
- The journal can be reopened and its sequence remains valid.
- The lock sidecar path and journal path are cleaned without deleting a lock file still held by a live process.
- Child process launch failure, abnormal termination, and timeout are reported as test failures, not mistaken for the expected lock rejection.

On POSIX, the helper may use `fork/exec` and `waitpid`; on Windows it may use the supported process-spawn API. The helper must pass arguments without shell interpolation, validate the child exit status, and have a bounded timeout. Do not use an unbounded wait.

The test must distinguish “lock correctly rejected the competing process” from “the helper could not start” or “the child crashed”.

### 6.7 Backup, restore, and rewrite

These operations are part of the public journal API and should be covered in this suite or in a clearly documented dedicated journal-maintenance suite. At minimum, this suite must include integration coverage for the guarantees relied upon by recovery.

Verify:

- A backup is a byte-valid journal that can be opened and replayed.
- Backup creation does not mutate the active journal.
- The documented no-overwrite behavior is enforced for an existing backup destination.
- Restoring a valid backup replaces the active journal atomically according to the supported platform contract.
- An invalid backup is rejected without replacing a valid active journal.
- A failed restore leaves the previous active journal usable.
- Rewrite emits a valid contiguous journal from the supplied records and preserves record order and payload bytes.
- Invalid rewrite input (invalid type, oversize payload, duplicate or invalid sequence if prohibited by contract) is rejected without destroying the previous journal.
- Temporary/staging files are removed after both success and failure.
- The process lock remains held across replacement operations.

Do not assert cross-file transactional guarantees or power-loss guarantees that the public API does not promise.

### 6.8 Recovery-manager callback semantics

For the integration with `EventRecoveryManager`, verify:

- Empty callback rejection is explicit if required by its API.
- Valid records are replayed in journal order.
- The replay count increases only after a callback accepts a record.
- A callback returning false stops replay and yields a failure report.
- A callback exception is handled exactly as the public contract specifies and is never counted as accepted.
- The report preserves the first actionable failure detail.
- The journal remains unchanged by a read-only recovery operation.

The recovery manager must not retain references to a `JournalRecord` or its payload after the callback returns.

## 7. Test isolation, filesystem hygiene, and process safety

The test fixture should own all temporary resources through RAII.

Required practices:

- Create a unique temporary directory per test case and per process invocation.
- Use deterministic child paths inside that directory.
- Remove journal files, lock sidecars, tail backups, backup destinations, and staging artifacts during fixture teardown.
- Use `std::error_code` for best-effort cleanup where throwing filesystem cleanup would hide the original test failure.
- Preserve the primary test failure while reporting cleanup failures separately.
- Never delete a lock sidecar while a child or owner may still hold it.
- Ensure all child processes are reaped, including failure paths.
- Do not use the repository working tree as a journal data directory.
- Do not use real user data, credentials, or environment-specific absolute paths.
- Do not require network access, a database, a broker, or an external service.

Fixed names in the system temporary directory are not sufficient isolation: two concurrent test runs can collide and produce false lock, corruption, or cleanup failures.

## 8. Assertions and failure diagnostics

The test must remain effective in every supported build configuration.

- CMake currently compiles the EventBus test executables with `-UNDEBUG` (or `/UNDEBUG` on MSVC), so `assert` remains active in the registered test target.
- Prefer a small test assertion/reporting helper with case names and actionable diagnostics as the suite grows.
- A failed check must produce a non-zero process exit code.
- Do not catch and discard unexpected exceptions.
- For expected exceptions, assert the correct category and relevant public diagnostic behavior, not merely that “something threw”.
- Include the path, fault point, expected status, observed status, and sequence where relevant.
- Avoid printing event payload bytes or sensitive application data in diagnostics.

A successful process exit is the only signal CTest receives from this executable; test diagnostics must therefore make failures understandable from the captured output.

## 9. CMake registration and reproducible execution

The EventBus test build is controlled by `GPLATFORM_EVENTS_BUILD_TESTS` (which follows the repository-level `GPLATFORM_BUILD_TESTS` setting when configured through the root project). The tests are registered in `tests/CMakeLists.txt`.

Expected registration:

- Executable: `EventJournalTests`
- Linked library: `GPlatform::Events`
- C++ feature: `cxx_std_20`
- CTest name: `GPlatform.Events.EventJournalTests`

On the supported Windows desktop development environment, from the repository root use an out-of-source build directory and the repository's normal pinned dependency/toolchain configuration:

```powershell
cmake -S . -B build -A x64 -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build --config Debug --target EventJournalTests
ctest --test-dir build -C Debug --output-on-failure -R "^GPlatform\\.Events\\.EventJournalTests$"
```

If the repository requires a vcpkg toolchain file in the local environment, pass the configured `CMAKE_TOOLCHAIN_FILE` at configure time. Do not invent a local vcpkg path or commit machine-specific paths.

To run the complete EventBus test suite after the focused test is green:

```powershell
ctest --test-dir build -C Debug --output-on-failure -R "^GPlatform\\.Events\\."
```

The root project currently has platform/product configuration constraints. A successful configuration on one host must not be presented as proof that the Windows process-lock path, POSIX process-lock path, or every filesystem durability implementation has been tested. Record the actual OS, compiler, configuration, command, exit code, and relevant output.

## 10. Verification levels and evidence reporting

Report each level independently:

| Evidence level | What it proves | What it does not prove |
|---|---|---|
| Source inspection | Test cases and assertions are present | Compilation or execution |
| CMake registration inspection | Target and CTest entry are declared | Successful configure/build |
| Compilation | Test and linked implementation compile | Runtime correctness |
| Focused CTest pass | The test executable passed on the recorded host/configuration | Other OS/filesystem behavior |
| Cross-process test pass | The exercised process-lock path worked on that host | All process APIs or all filesystems |
| Fault-injection pass | The injected boundaries produce the expected classifications | Actual power-loss behavior |
| Sanitizer run | The exercised paths passed the selected sanitizer | Absence of all races, leaks, or undefined behavior |
| Platform/device testing | The tested OS/storage configuration behaved as recorded | Universal hardware durability |

Never describe a test as “fully verified”, “crash-proof”, “power-loss safe”, “cross-platform proven”, or “exactly once” based only on a normal unit-test pass.

For every verification run record:

- Git commit SHA.
- OS and version.
- Compiler and version.
- CMake version and generator.
- Build configuration.
- Exact configure, build, and CTest commands.
- Exit codes and relevant output.
- Whether the test used the real process helper or skipped a platform-specific path.
- Any unavailable fault-injection, sanitizer, filesystem, or device test.

If a platform is unavailable, state **NOT RUN** and provide the reproducible command; do not convert absence of evidence into a pass.

## 11. Security and robustness review

The suite must include negative tests for relevant trust and resource boundaries:

- Malformed lengths and integer-overflow-shaped values.
- Oversized payload and file declarations.
- Invalid magic/version/type/sequence/checksum.
- Filesystem permission and access failures where deterministic injection is practical.
- Competing process ownership.
- Backup destination collisions.
- Invalid restore source.
- Failure during staging or replacement where fault injection is available.
- Visitor cancellation and callback exceptions.

Do not place secrets or real event payloads in test fixtures. Avoid logging raw payload content. Treat journal bytes as untrusted input even when they were produced by an earlier version of the application.

## 12. Relationship to neighboring tests

Keep responsibilities distinct:

- `EventDurabilityTests.cpp`: higher-level EventBus durability behavior and its integration guarantees.
- `EventCheckpointStoreTests.cpp`: durable consumer progress and checkpoint identity.
- `EventOutboxTests.cpp`: outbox state transitions and pending-delivery recovery.
- `EventAuditStoreTests.cpp`: audit-specific persistence, policy, and query behavior.
- `EventDeadLetterStoreTests.cpp`: durable dead-letter lifecycle.
- `EventHistoryTests.cpp`: bounded in-memory diagnostic history, not durable replay.
- `EventConcurrencyTests.cpp`: broader concurrent EventBus behavior.

These suites may share fixtures or test utilities, but they must not share mutable temporary journal files or duplicate the entire journal parser/recovery matrix.

## 13. Completion criteria

This test contract is satisfied only when all of the following are true:

- Every required scenario has an executable assertion and a clear failure diagnostic.
- The test uses public APIs except for deliberately constructed on-disk malformed fixtures.
- Fault-injection tests cover both definite failure and uncertain durability.
- Tail repair is distinguished from complete-record corruption and preserves the original bytes.
- Size limits are verified before dangerous allocations.
- Replay is proven to be bounded by one record buffer.
- A real competing process is tested with bounded execution and validated exit status.
- Temporary files, backups, sidecars, child processes, and handles are reliably cleaned up.
- The target remains registered in CMake/CTest and runs with assertions enabled.
- The focused test and relevant neighboring integration tests are executed on the claimed platform.
- Documentation and reported evidence distinguish implemented, tested, not-run, and planned coverage.

A partial implementation must be reported as partial. A source file containing a few happy-path assertions is not sufficient evidence for the complete journal contract.

## 14. Current-source observation versus target-state requirement

The current source at the time this specification was authored already exercises a useful subset: persistence-store round trip and recovery replay, pre-write failure, uncertain post-write/pre-flush outcome, incomplete-tail repair with backup, large-record replay-buffer accounting, oversized payload and whole-file rejection, complete-record checksum corruption rejection, and a cross-process lock probe.

That observation is deliberately narrower than the target contract above. The current source should not be described as covering every matrix row merely because this document specifies it. In particular, the target-state suite should grow toward unique RAII-managed fixtures, richer malformed-format and sequence cases, backup/restore/rewrite coverage, visitor edge cases, bounded child-process waits, and more explicit per-case diagnostics.

This section is a scope distinction, not a waiver: future implementation work should bring the executable and its evidence into alignment with the normative requirements while keeping this document honest about what has actually been run.
