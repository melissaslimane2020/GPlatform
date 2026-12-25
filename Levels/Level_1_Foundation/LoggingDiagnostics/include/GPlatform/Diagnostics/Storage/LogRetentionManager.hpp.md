# LogRetentionManager — Public Contract and Engineering Specification

> **Document type:** Normative design specification  
> **Owning system:** Level 1 — Foundation / LoggingDiagnostics  
> **Public header:** `GPlatform/Diagnostics/Storage/LogRetentionManager.hpp`  
> **Namespace:** `GPlatform::Diagnostics`  
> **Language baseline:** C++20  
> **Audience:** Foundation maintainers, logging/storage implementers, platform integrators, and downstream consumers

## 1. Purpose

`LogRetentionManager` is the storage-governance component responsible for applying an explicit retention policy to a bounded set of diagnostic archive files. Its purpose is to prevent diagnostic storage from growing without limit while preserving the most useful eligible history and making every destructive decision predictable, narrowly scoped, and observable.

Retention is a lifecycle and storage-governance operation, not a log-formatting operation and not a logging sink. It acts on already-created archive files in a designated directory. It does not decide which records should be emitted, rotate an active log, compress archives, or determine the content of a diagnostic record.

The manager must make two independent policy dimensions work together:

1. **Age limit:** remove eligible archives whose filesystem modification age reaches or exceeds the configured maximum age.
2. **Aggregate size limit:** among the remaining eligible archives, retain the newest files that fit within the configured total-byte budget.

Both constraints apply in one retention pass. Meeting only one of them is not sufficient.

This document specifies the intended public contract and the quality bar for the component. It describes the behavior the component is expected to provide; it is not a status report or a list of shortcomings in a particular implementation.

## 2. Ownership and architectural boundaries

The component belongs to `Levels/Level_1_Foundation/LoggingDiagnostics`. LoggingDiagnostics owns diagnostic log retention because it owns the diagnostic storage lifecycle and the policies governing diagnostic archives.

The dependency direction is:

- Logging and sink components produce diagnostic output.
- Rotation/archive components create or identify completed archive files.
- `LogRetentionManager` evaluates and enforces retention policy over eligible archives.
- The filesystem is the persistence boundary.
- Higher-level systems may request retention, but must not duplicate its policy algorithm.

The manager must remain independent of editor UI, project workflows, asset databases, rendering, audio, and other higher-level product systems. It must not introduce dependencies on Level 2 or above. It must use the Foundation diagnostics result/error vocabulary and the shared retention-policy contract.

### 2.1 Responsibility

The manager is responsible for:

- validating the request and policy;
- identifying only the archive files in the requested directory that belong to the requested filename prefix;
- obtaining the metadata required for a retention decision;
- evaluating age and aggregate-size constraints;
- selecting the exact candidates to remove;
- deleting only selected eligible files;
- reporting success or filesystem/policy failure without disguising partial side effects;
- returning the number of files removed when the operation succeeds;
- preserving unrelated files and active files outside the selected archive set.

### 2.2 Explicit non-responsibilities

The manager is not responsible for:

- writing, formatting, filtering, redacting, or exporting log records;
- flushing or closing a logger or sink;
- rotating an active file;
- discovering archives outside the supplied directory;
- recursively traversing subdirectories;
- compressing, encrypting, uploading, or replicating archives;
- deciding application-wide diagnostic severity or privacy policy;
- guaranteeing backup, legal hold, or regulatory archival;
- guaranteeing secure erasure of filesystem blocks;
- deleting arbitrary files merely because they are old or large.

These boundaries prevent retention from becoming a second logging engine or an unrestricted filesystem cleanup utility.

## 3. Public API and type relationships

The public manager is a stateless policy operation in the `GPlatform::Diagnostics` namespace. The canonical operation is:

```cpp
class LogRetentionManager
{
public:
    static DiagnosticResult<std::size_t> Apply(
        const std::filesystem::path& directory,
        std::string_view prefix,
        const LogRetentionPolicy& policy);
};
```

The associated policy is the shared diagnostics policy:

```cpp
struct LogRetentionPolicy
{
    std::chrono::hours maxAge{24 * 30};
    std::uintmax_t maxTotalBytes{256 * 1024 * 1024};
};
```

The exact declarations remain owned by the public Diagnostics API contract. The storage header is the discoverable public entry point for the manager; it must not create a competing definition of `LogRetentionPolicy`, `DiagnosticResult`, or `DiagnosticError`.

### 3.1 Parameters

| Parameter | Meaning | Contract |
|---|---|---|
| `directory` | Directory containing the archives to govern | Must identify an existing, accessible directory. The operation must not silently substitute the current working directory. |
| `prefix` | Filename prefix identifying the archive family | Matching applies to the filename component only, not to an arbitrary substring of the full path. |
| `policy` | Age and aggregate-size limits | Read-only for the duration of the operation; the manager must not mutate caller-owned policy state. |

The directory and prefix together define the scope of the operation. A caller must not be able to use a prefix to escape the directory or to select parent paths.

### 3.2 Return value

The operation returns `DiagnosticResult<std::size_t>`:

- A successful result contains the number of archive files actually removed.
- A failed result contains an appropriate `DiagnosticError` and a useful diagnostic message.
- A successful return value of zero means no eligible file needed removal; it is not an error.
- The count represents files successfully removed, not bytes reclaimed, files inspected, or records deleted.

A failure must never be represented as a successful zero count. Filesystem errors must not be swallowed.

The operation is not a transaction. If a deletion fails after earlier deletions succeeded, those earlier removals cannot generally be rolled back. The failure message must therefore disclose that the pass may have made partial progress and, where practical, identify the failed path and the number of successful removals before failure. Callers must not assume that an error means no filesystem changes occurred.

## 4. Retention policy semantics

### 4.1 Age semantics

Age is evaluated using the archive file's filesystem last-modification timestamp. The manager compares that timestamp with one captured reference time for the pass, so all candidates are evaluated against a consistent time boundary.

A candidate is expired when:

```text
reference_time - last_write_time >= maxAge
```

The age decision must not depend on locale, time-zone formatting, filename timestamps, or the order in which directory entries are returned.

A zero age limit means that every eligible file whose modification time is not in the future is expired. A negative age limit is invalid and must be rejected before deletion begins. Future modification timestamps must not produce arithmetic underflow or be treated as extremely old; they should be treated as non-expired for the age phase and handled by the size phase if necessary.

The filesystem timestamp is metadata, not proof of when a log record was originally produced. Copying or restoring an archive may change its modification time. The contract must state this limitation rather than claiming record-level age accuracy.

### 4.2 Aggregate-size semantics

`maxTotalBytes` is the maximum combined size of the files retained from the eligible archive set after age-based expiration.

- The unit is bytes.
- A value of zero permits no archive bytes to remain in the selected archive family; every eligible candidate is selected for removal.
- The budget is applied to whole files. The manager must never truncate an archive to make it fit.
- The manager must not overflow while summing file sizes.
- A file larger than the entire budget cannot be retained under that budget.
- The budget concerns the selected archive family in the supplied directory, not all files on the volume or all diagnostic storage in the application.

### 4.3 Combined policy

Age expiration takes precedence. First select all expired candidates for removal. Then consider the remaining candidates for the size budget, newest first.

This order ensures that an old archive cannot consume the size budget merely because it is small. The retained set must satisfy both constraints:

- no retained eligible archive is expired under the configured age rule;
- the sum of retained eligible archive sizes does not exceed `maxTotalBytes`.

If all eligible files are removed, the resulting retained size is zero and therefore satisfies every non-negative byte budget.

## 5. Candidate discovery and file-safety rules

Candidate discovery is deliberately narrow.

1. Inspect direct children of the supplied directory only.
2. Compare the filename component against the requested prefix using a documented, deterministic, case-sensitive comparison unless the owning platform contract explicitly defines otherwise.
3. Include regular files only.
4. Exclude directories, sockets, devices, and other non-regular filesystem objects.
5. Do not follow symbolic links as archive candidates. A symlink must never cause the manager to delete a target outside the selected directory.
6. Do not recurse into child directories.
7. Do not select files that do not match the prefix exactly at the beginning of their filename.
8. Do not broaden the selection when the prefix produces no matches.

The manager must not construct a deletion path from untrusted path fragments. A prefix is a filename selector, not a path. Empty prefixes and prefixes containing path separators or path traversal components should be rejected unless a separately documented, safe use case explicitly permits them. The caller should use a stable, application-owned prefix.

The target directory should be validated before enumeration. Errors such as a missing directory, a path that is not a directory, permission denial, or failed metadata inspection must be reported as errors rather than interpreted as an empty archive set.

### 5.1 Trust boundary

The normal operating assumption is that the archive directory is owned and controlled by the diagnostics subsystem and is not writable by an untrusted actor. Standard portable filesystem APIs cannot provide a universal defense against every hostile time-of-check/time-of-use race in a directory concurrently modified by an attacker.

Where the directory is shared with untrusted writers, platform-specific handle-relative operations and stronger directory ownership/permission controls are required. The manager must not claim adversarial-race resistance merely because it checks a path before deleting it.

## 6. Deterministic selection algorithm

A retention pass should follow this logical sequence:

1. Validate the directory, prefix, and policy.
2. Capture one reference time.
3. Enumerate the direct directory entries.
4. Build the candidate set using the file-safety rules.
5. Read the required metadata for every candidate: modification time and file size.
6. Sort candidates by modification time from newest to oldest.
7. Use a stable secondary ordering, such as normalized filename ordering, when timestamps are equal.
8. Mark every age-expired candidate for removal.
9. Walk the non-expired candidates in newest-first order, retaining a file only when adding its size does not exceed the remaining byte budget; otherwise mark it for removal.
10. Delete only the marked candidates.
11. Return the number removed, or a failure that clearly describes any partial progress.

The algorithm must not rely on the unspecified order of `std::filesystem::directory_iterator`.

### 6.1 Overflow-safe accounting

The implementation must use checked arithmetic when accumulating sizes. It must not evaluate an unchecked expression equivalent to `retainedBytes + candidateSize` if that addition can wrap.

A safe comparison uses the remaining budget:

```text
candidateSize <= maxTotalBytes - retainedBytes
```

This comparison is valid only after establishing that `retainedBytes <= maxTotalBytes`.

A metadata failure must not be converted to a zero-byte file. A file whose size or timestamp cannot be read cannot be safely classified; the manager must report the failure and avoid making a retention decision based on fabricated metadata.

### 6.2 Stable tie-breaking

When two files have the same modification timestamp, their order must be deterministic. A stable filename ordering is sufficient. Determinism makes repeated runs explainable and tests reproducible; it does not imply that filenames encode chronology.

## 7. Deletion behavior and filesystem errors

Deletion is restricted to candidates selected by the policy algorithm. The manager must not remove a file merely because it failed to read an unrelated entry.

The manager should distinguish at least these failure classes:

| Condition | Expected result |
|---|---|
| Invalid prefix or negative age limit | `InvalidArgument` |
| Directory does not exist or is not a directory | `InvalidArgument` or the documented path-validation error |
| Permission or metadata failure | `IoFailure` |
| Directory enumeration failure | `IoFailure` |
| File removal failure | `IoFailure`, with partial-progress disclosure |
| No matching archives | Success with zero removed |
| No files violate either limit | Success with zero removed |
| Internal unexpected failure | `Internal`, without pretending the pass succeeded |

The implementation should use `std::error_code`-based filesystem operations where appropriate so expected operating-system failures can be translated into the diagnostics result contract. If exceptions can arise from other operations, they must be translated at the public boundary without losing the original failure context.

The manager must not retry a failed deletion indefinitely. Any retry policy must be bounded, justified by a known transient condition, and observable. It must not turn a persistent permission or sharing violation into an infinite cleanup loop.

A successful removal means the filesystem accepted removal of the directory entry. It does not prove secure erasure of the underlying storage medium, immediate physical reclamation, or deletion of other hard links to the same data.

## 8. Concurrency and lifecycle

The operation is a maintenance action and should normally run outside latency-sensitive logging producer paths. It must not block the logger's hot path, hold logger queue locks, or require the logging worker to perform directory traversal and deletion synchronously.

The contract should make these concurrency properties explicit:

- A caller must keep the target directory and its owning storage service valid for the duration of the call.
- The manager must not retain references to the caller's `path`, `string_view`, or policy after the call returns.
- Concurrent calls targeting the same archive family must not corrupt internal state or cause undefined behavior.
- If process-local serialization is used, its scope and lock granularity must be documented.
- Cross-process coordination is not implied by a process-local mutex.
- Concurrent external writers, rotations, or deletions can change filesystem metadata between inspection and removal; the manager must report observable failures and must not claim snapshot isolation.
- The manager must not invoke arbitrary user callbacks while holding internal synchronization primitives.

The manager should be safe to call repeatedly. Applying the same policy again after a successful pass should normally remove zero additional files unless new archives have appeared or filesystem metadata has changed. This is idempotent policy behavior, not a promise that concurrent writers cannot alter the result.

## 9. Integration with the diagnostics storage lifecycle

Retention must operate on completed archives, not on an actively written log file. The component that owns rotation must define when an archive is closed and eligible for retention.

A sound lifecycle is:

1. The logger writes to its active sink.
2. Rotation closes or finalizes an archive and makes it eligible for archive discovery.
3. A maintenance coordinator invokes retention with the configured directory, archive prefix, and policy.
4. The manager removes expired or over-budget archives.
5. The coordinator records the result through an independent diagnostics path and updates operational status if appropriate.

Retention must not be invoked recursively from a sink's own error-reporting path. If retention itself fails, reporting that failure through the same failing file sink can create recursive failure. Use a separate, bounded fallback diagnostic route where available.

The manager does not own the logger, sink, archive writer, or storage root. It must not start or stop those services as a side effect of `Apply`.

## 10. Observability and operational reporting

A retention operation should be diagnosable without exposing log contents. The caller should be able to distinguish:

- invocation requested;
- validation rejected;
- candidate discovery completed;
- number of candidates considered;
- number expired by age;
- number selected by size pressure;
- number successfully removed;
- operation completed;
- operation failed, including whether partial deletion occurred.

The current return type exposes the successful removal count. If richer operational telemetry is required, it should be added through an explicit result/metrics contract rather than hidden global counters or parsing human-readable error strings.

Operational reporting must not include log record bodies, secrets, access tokens, or other sensitive payloads. File paths may themselves reveal user or project information; logs should use an appropriately redacted or relative representation.

Retention metrics should distinguish files selected from files actually removed. A failed removal must not be counted as reclaimed storage.

## 11. Performance and resource bounds

The manager must be suitable for periodic maintenance of a potentially large archive family.

- Memory use should be proportional to the number of candidate archive entries, not to the contents of the archives.
- File contents must not be loaded to determine size or age.
- Directory traversal must remain non-recursive.
- Metadata should be collected once per candidate where practical.
- Sorting should be (O(n log n)) for (n) candidates, with predictable memory use.
- The implementation must not keep file handles open for every candidate.
- Deletion should be performed only after selection is complete.
- The manager should not run synchronously on audio, rendering, frame-pacing, or other latency-critical threads.
- No performance or throughput figure should be claimed without a reproducible measurement and stated environment.

The operation must handle an empty directory, a directory with many entries, large files, and metadata errors without unbounded memory growth or arithmetic overflow.

## 12. Security and privacy

Diagnostic archives may contain sensitive operational context even when log redaction is enabled. Retention is therefore part of the platform's privacy and storage-security posture.

The manager must:

- remain confined to the caller-selected directory and filename family;
- reject path-like prefixes and traversal attempts;
- avoid following symlinks as candidate archives;
- never delete unrelated files;
- never read or emit archive contents;
- avoid logging sensitive path or record data unnecessarily;
- report failures without including secrets;
- avoid claiming secure deletion;
- preserve clear ownership between the archive producer and retention policy owner.

The retention manager is not a substitute for log redaction, encryption at rest, access control, backup policy, or legal retention requirements. Those controls belong to their respective owners and must be composed with this policy.

## 13. Error and recovery model

A caller should treat an error as an incomplete retention pass, not as proof that no file was removed. The caller may safely invoke the operation again after correcting the underlying issue, provided the directory and archive family remain valid.

Typical recovery actions include:

- restore directory permissions;
- make the storage volume available;
- resolve a sharing or locking conflict;
- correct the configured directory or prefix;
- investigate an unexpected non-regular or inaccessible entry;
- review the partial-progress message before retrying.

The manager must not silently fall back to deleting a different directory, changing the prefix, relaxing the policy, or increasing the budget. Policy changes belong to the caller.

## 14. Usage example

The following illustrates the intended call pattern using the public diagnostics types:

```cpp
#include "GPlatform/Diagnostics/Storage/LogRetentionManager.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string_view>

using namespace GPlatform::Diagnostics;

void MaintainDiagnosticArchives(const std::filesystem::path& archiveDirectory)
{
    LogRetentionPolicy policy;
    policy.maxAge = std::chrono::hours{24 * 30};
    policy.maxTotalBytes = 256ULL * 1024ULL * 1024ULL;

    constexpr std::string_view archivePrefix{"gplatform-"};

    const auto result = LogRetentionManager::Apply(
        archiveDirectory,
        archivePrefix,
        policy);

    if (!result)
    {
        // The pass failed. Inspect Error() and Message().
        // A failure may follow partial deletion; do not assume rollback.
        std::cerr << "Log retention failed: " << result.Message() << '\n';
        return;
    }

    const std::size_t removedFiles = result.Value();
    std::cout << "Log retention removed " << removedFiles << " archive(s).\n";
}
```

The example deliberately leaves scheduling, directory ownership, logger shutdown, and policy persistence to their owning services. A consumer must not run this operation on a latency-critical thread merely because the API is synchronous.

## 15. Required verification matrix

The component should be verified at several levels. The existence of a test source file or a successful compile is not evidence that a behavior has passed.

### 15.1 API and packaging

- Include the public header in an otherwise minimal C++20 translation unit.
- Compile a consumer using only the installed public include path.
- Verify the declaration is available in the documented namespace.
- Verify the public policy and result types are the authoritative shared types.
- Verify the implementation is linked through the exported Diagnostics target.
- Verify static and shared-library configurations where supported.
- Verify no higher-level include or link dependency is required.

### 15.2 Policy behavior

- Empty directory returns success and zero.
- No matching prefix returns success and zero.
- All candidates within both limits are retained.
- Age-expired files are removed even when the byte budget is not exceeded.
- The size limit removes the oldest non-expired candidates first.
- Both constraints are satisfied after a successful pass.
- A zero age limit follows the documented immediate-expiration semantics.
- A zero byte budget retains no eligible archive bytes.
- A negative age limit is rejected before deletion.
- A single file larger than the byte budget is handled as specified.
- Equal timestamps use deterministic tie-breaking.
- Future timestamps do not underflow age calculations.

### 15.3 Scope and filesystem safety

- A non-matching file is never removed.
- A matching directory is not treated as a regular archive file.
- Nested files are not traversed.
- Symlinks are not followed or used to delete their targets.
- Prefixes containing path separators or traversal components are rejected.
- A missing path and a non-directory path produce explicit errors.
- Permission and metadata failures are observable.
- A file that changes between inspection and deletion produces a truthful result.
- The manager never substitutes another directory after a failure.

### 15.4 Failure and partial progress

- Enumeration failure is reported.
- Timestamp lookup failure is reported.
- Size lookup failure is reported.
- A removal failure is reported.
- A failure after one or more successful removals discloses partial progress.
- A failed operation is never returned as a successful zero count.
- Retrying after the cause is corrected converges to the configured policy.
- Unexpected exceptions do not escape as undocumented failures from the public boundary.

### 15.5 Concurrency and stress

- Repeated calls with the same stable directory and policy.
- Concurrent calls targeting the same archive family.
- Rotation while a retention pass is running.
- External removal or replacement of a candidate during the pass.
- Large candidate sets with bounded memory use.
- Very large file sizes and overflow boundary cases.
- No deadlock with logger, sink, or storage lifecycle operations.
- No arbitrary callback execution while internal locks are held.

### 15.6 Privacy and operational behavior

- Archive contents are never read for retention decisions.
- Error messages do not contain log payloads or secrets.
- Paths are reported only to the extent needed for diagnosis.
- Selected, removed, and failed-to-remove counts are not conflated.
- No claim of secure erasure is made.
- Retention failure cannot recursively depend on the same failing sink.

## 16. Acceptance criteria

The component is ready for production use only when all applicable criteria below are demonstrated:

1. The public header is self-contained and consumable from an installed package.
2. The manager has one authoritative implementation owned by LoggingDiagnostics.
3. The age and byte-budget semantics are explicit and tested.
4. Candidate discovery is restricted to the requested directory and archive prefix.
5. Symlink, path traversal, metadata, and arithmetic risks are handled.
6. The selection algorithm is deterministic.
7. Filesystem failures are propagated accurately, including partial progress.
8. The operation does not interfere with active logging or latency-critical paths.
9. Concurrency and external filesystem mutation limits are documented.
10. Operational reporting is useful and does not expose log contents or secrets.
11. Unit, filesystem integration, failure, stress, and package-consumer tests cover the contract.
12. Documentation, public declarations, implementation, CMake packaging, and tests agree.

A README, declaration, or passing compilation alone does not satisfy these criteria. Claims of production readiness must be supported by executed tests and reproducible evidence.

## 17. Compatibility and evolution

The public method signature and the shared `LogRetentionPolicy` are API contracts. Changes to their names, parameter types, return semantics, default policy values, or error behavior must be reviewed for downstream source and ABI compatibility.

Potential future capabilities—such as dry-run planning, richer per-file outcomes, archive pinning/legal holds, per-category budgets, compression-aware accounting, cross-process locking, or asynchronous scheduling—must be introduced as explicit contracts with tests. They must not be smuggled into the existing operation through undocumented side effects.

If a richer result is introduced, it should distinguish at least candidates inspected, files selected, files removed, bytes reclaimed, and failures. The existing `DiagnosticResult<std::size_t>` contract must not be silently reinterpreted.

## 18. Design principles

The manager is governed by five principles:

- **Least authority:** only the explicitly selected archive family may be affected.
- **Predictability:** the same metadata and policy produce the same selection.
- **Honest failure:** filesystem errors and partial side effects remain visible.
- **Bounded storage:** both age and aggregate-byte constraints are enforced.
- **Separation of concerns:** logging, rotation, retention, storage ownership, and UI remain distinct responsibilities.

**Final contract:** `LogRetentionManager` is the narrowly scoped, deterministic enforcement point for diagnostic archive age and storage budgets. It protects the platform from unbounded diagnostic storage without compromising unrelated files, active logging, privacy, or the integrity of the diagnostics lifecycle.
