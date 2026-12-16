# Asynchronous Logging

GPlatform's editor logger uses a dedicated writer thread. Calls to `Logger::Write` enqueue owned copies of messages; formatting, UTF-8 conversion, file writes, and debugger output are performed by the writer rather than by the calling thread.

## Runtime behavior

- The writer appends UTF-8 records to `%LOCALAPPDATA%/GPlatform/Logs/editor.log`.
- The writer rotates the active file before a write would exceed the configured size (10 MiB by default), and rotates on the first write after the local calendar date changes.
- Archives use timestamped names (`editor.YYYYMMDD-HHMMSS.log`, with a collision suffix when needed); the default retention policy keeps the five newest archives.
- `Logger::SetRotationPolicy` changes the size limit, archive retention count, and daily-rotation switch safely while the logger is running. A zero size limit disables size rotation; a zero archive count removes the old active file rather than retaining an archive.
- Rotation runs on the existing writer thread, so producers continue to enqueue records without performing filesystem rotation themselves. If an archive rename fails, the writer reopens the active file and continues where possible rather than intentionally discarding queued records.
- The queue is bounded to 8,192 waiting records (plus at most one record being written).
- Informational records are dropped when the queue is full. Warning and error producers wait for queue capacity, providing backpressure instead of silently discarding important diagnostics.
- `Logger::Statistics()` reports accepted, persisted, and dropped records, current queue depth, capacity, and worker state.
- `Logger::Flush()` waits for the queue and active write to drain, then flushes the file.
- `Logger::Shutdown()` stops accepting new records, drains accepted records, flushes, joins the writer, and closes the file. The logger can subsequently be initialized again.
- If initialization fails or the logger is offline, messages are sent to the Windows debugger output stream as a fallback.

The logger must be initialized before persistent logging is expected. Runtime startup initializes it; runtime shutdown drains it before returning.

## Verification

With Visual Studio 2022 and the repository's supported Windows toolchain:

```powershell
cmake -S . -B build -A x64 -DGPLATFORM_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure -R GPlatform.AsyncLogger
```

The asynchronous logger test exercises concurrent producers, informational/warning/error records, Unicode text, flush/drain behavior, size-triggered rotation, archive retention, persisted record counts, idempotent shutdown, and logger restart. Daily rotation is driven by the local calendar date and is evaluated by the writer before each persisted record.


## Log retention management

`LogRetentionPolicy` is part of the atomically published `RuntimeLogConfig` snapshot. Its defaults retain rotated `editor.*.log` archives for 30 days; `maximumTotalBytes = 0` disables the aggregate archive-size limit. The active `editor.log` file and unrelated files are never candidates for retention deletion.

- `Logger::SetRetentionPolicy` validates and publishes a new policy while logging continues. `Logger::GetRetentionPolicy` returns the current policy.
- `protectedFileNames` contains exact archive filenames that are exempt from both age/size cleanup and rotation archive pruning. Path separators and traversal names are rejected.
- `Logger::RunRetentionCleanupNow` performs a synchronous sweep and reports filesystem failures. The logger also sweeps at initialization, at least once per minute while running (including under continuous log traffic), and while idle.
- When `maximumTotalBytes` is set, the oldest unprotected archives are removed until the retained archive set is within the configured budget. Expired archives are removed regardless of the size budget.
- `Logger::Statistics()` exposes cumulative deleted file/byte counts, protected-file encounters, cleanup errors, and the Unix timestamp of the last recorded sweep.

The asynchronous logger test creates aged, recent, protected, and unrelated files and verifies actual deletion, preservation, and reclaimed-byte statistics.
## Sensitive-data protection

Every record is sanitized synchronously at the Logger::Write ingress boundary, before it is queued, formatted, persisted, sent to the debugger, or delivered to any registered sink. File, console/debugger, Log Viewer capture, and remote/custom sinks therefore receive the same sanitized record, never the caller's original message.

The built-in redactor masks common credential assignments (passwords, API keys, secrets, access/refresh tokens, client secrets, cookies, authorization headers, session identifiers and credentials), Bearer/Basic authorization values, compact JWT-like triples, and PEM private-key blocks. It also sanitizes source, category, and subsystem metadata. Each field is bounded to 64 Ki characters before scanning; oversized values are truncated with an explicit marker. Logger::Statistics().redactedValues reports the cumulative number of masked values in the current logger session. Redaction is always enabled and is not a runtime-disableable logging option.

The security regression test verifies that plaintext credentials do not reach a custom sink, formatted records, or the persisted log file, and that the redaction counter increases.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
