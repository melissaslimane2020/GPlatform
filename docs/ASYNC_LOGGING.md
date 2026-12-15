# Asynchronous Logging

GPlatform's editor logger uses a dedicated writer thread. Calls to `Logger::Write` enqueue owned copies of messages; formatting, UTF-8 conversion, file writes, and debugger output are performed by the writer rather than by the calling thread.

## Runtime behavior

- The writer appends UTF-8 records to `%LOCALAPPDATA%/GPlatform/Logs/editor.log`.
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

The asynchronous logger test exercises concurrent producers, informational/warning/error records, Unicode text, flush/drain behavior, persisted line counts, idempotent shutdown, and logger restart.
