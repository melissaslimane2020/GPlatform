# ConsoleSink.hpp — Console Diagnostic Output Contract

## 1. Purpose

`ConsoleSink` is the built-in terminal-oriented implementation of the public `ILogSink` output contract. It receives an already-created `LogRecord` and renders that record to the process diagnostic console stream.

Its purpose is to make diagnostic events immediately visible during application startup, development, testing, interactive use, and operational troubleshooting, while preserving the common logging pipeline and its lifecycle guarantees.

This document defines the intended public and behavioral contract of `ConsoleSink.hpp`. It is a normative design and acceptance specification, not a claim that every requirement below is already implemented or verified by the current source.

## 2. Architectural ownership

- **Owning system:** Level 1 — Foundation.
- **Owning module:** `LoggingDiagnostics`.
- **Public include:** `GPlatform/Diagnostics/Sinks/ConsoleSink.hpp`.
- **Public namespace:** `GPlatform::Diagnostics`.
- **Core abstraction:** `ILogSink`.
- **Record contract:** `LogRecord`.
- **Result contract:** `DiagnosticResult<void>`.
- **Implementation owner:** `LoggingDiagnostics/src/Sinks/Sinks.cpp`.
- **Build/package owner:** `GPlatformDiagnostics`, exported as `GPlatform::Diagnostics`.

The sink belongs to the foundational diagnostics subsystem. Higher-level modules may depend on its public contract through the diagnostics target, but the sink must not depend on editor UI, project/asset domain models, rendering, game runtime, audio, video, or other higher-level systems.

There must be one authoritative `ConsoleSink` type and one implementation. Do not create parallel console loggers or per-module console output abstractions that compete with this sink.

## 3. Public header contract

The public header is a dedicated, stable include entry point for the console sink. It must:

- be directly includable by a consumer that links `GPlatform::Diagnostics`;
- expose the canonical `GPlatform::Diagnostics::ConsoleSink` declaration;
- expose all required base and record/result types through explicit, stable public includes;
- remain self-contained and compile when included as the first and only project header in a translation unit;
- avoid requiring consumers to include private source headers or know the location of `DiagnosticsApi.hpp`;
- avoid defining a second or conflicting `ConsoleSink` declaration;
- avoid including platform UI headers or implementation-only operating-system headers;
- preserve the repository's C++20 contract and public symbol-export conventions;
- remain compatible with static and shared builds.

The current public API surface declares the sink alongside the diagnostics contracts in `Core/DiagnosticsApi.hpp`; the dedicated sink header is an include facade for that canonical declaration. Any future relocation of the declaration must preserve a single definition, existing source compatibility where required, and a deliberate compatibility path. Documentation or header organization must never introduce duplicate class definitions.

The public operations are the `ILogSink` overrides:

```cpp
DiagnosticResult<void> Write(const LogRecord& record) override;
DiagnosticResult<void> Flush() override;
```

The default construction model must remain simple for the default diagnostics service. If configurable formatting, color, or stream selection is introduced later, it must be added through an explicit, backward-compatible options contract rather than hidden global state or environment-dependent behavior that cannot be tested.

## 4. Responsibility and non-responsibility

### 4.1 Responsibilities

The sink is responsible for:

1. accepting one immutable diagnostic record at a time;
2. rendering the record into a readable, unambiguous console representation;
3. writing the rendered representation to the designated diagnostic output stream;
4. preserving the record's severity, timestamp, category, message, and relevant safe context;
5. preventing malformed or untrusted text from corrupting the console record structure;
6. reporting output and flush failures through `DiagnosticResult<void>`;
7. providing a well-defined concurrency behavior for simultaneous calls;
8. avoiding unbounded buffering and unbounded blocking;
9. behaving predictably across supported operating systems;
10. releasing or flushing any resources it owns according to the sink contract.

### 4.2 Explicit non-responsibilities

The sink does not:

- create log records or assign event sequence numbers;
- own the logger's worker thread, queue, filtering policy, or backpressure policy;
- decide application-wide severity thresholds;
- add or remove itself from a Logger;
- own the global diagnostics service lifecycle;
- implement file persistence, rotation, retention, archives, or durable storage;
- implement remote transport, telemetry export, alerting, or distributed tracing;
- act as a crash handler or guarantee output during process termination or power loss;
- own terminal windows, GUI widgets, editor panes, or platform message loops;
- change the meaning of a record or silently discard a record because of its content;
- replace the application's error-handling or recovery policy.

Filtering and queue admission belong to `Logger`. The sink is an output endpoint, not a second policy engine.

## 5. Input record semantics

The input is a `const LogRecord&`; the sink must not mutate the caller's record or retain a reference beyond the call.

A record may contain:

- a system-clock timestamp;
- a `DiagnosticSeverity`;
- a category and message;
- source file, function, and line metadata;
- a sequence number;
- diagnostic context such as trace/span/component identifiers and attributes;
- typed structured fields.

The sink must treat all record text as data, not as formatting instructions. Empty categories, empty messages, absent context, and records with no structured fields are valid inputs unless the shared record contract explicitly says otherwise.

A record must not be modified to make it appear more severe, successful, or complete than it is. Invalid enum values and malformed metadata must be handled safely; they must never cause an out-of-bounds severity-name lookup, undefined behavior, or process termination.

The sink should preserve the distinction between:
- a record accepted by Logger;
- a record whose output operation succeeded;
- a record whose output was flushed to the stream;
- data durably persisted by an operating system or storage device.

A successful console write is not a durability guarantee.

## 6. Severity representation

The canonical severity vocabulary is defined by `DiagnosticSeverity`:

| Enum value | Canonical label |
|---|---|
| `Trace` | `TRACE` |
| `Debug` | `DEBUG` |
| `Info` | `INFO` |
| `Warning` | `WARN` |
| `Error` | `ERROR` |
| `Critical` | `CRITICAL` |
| `Off` | `OFF` |

The rendered label must be stable, explicit, and safe for every valid enum value. Unknown numeric values must use a safe fallback representation rather than indexing a fixed array without bounds checking.

The sink must not remap severity values, collapse distinct levels, or infer severity from message text. The `Off` value remains a policy/configuration value; if a record carrying it is nevertheless passed directly to the sink, the behavior must be defined and safe rather than undefined.

## 7. Console destination and stream behavior

The default destination is the process diagnostic stream, represented by `std::clog` in the current implementation. This keeps diagnostics separate from ordinary application output written to `std::cout`.

The contract should preserve these properties:

- use one documented default destination consistently;
- do not silently switch between stdout and stderr based on severity;
- do not close, replace, or reconfigure the process-wide standard stream;
- do not change global locale, formatting flags, precision, fill, or exception masks and leave them changed for other code;
- do not write binary payloads or terminal control sequences by default;
- do not assume that a terminal is attached (output may be redirected to a file, pipe, IDE, or test harness);
- do not open or own a console window;
- do not require administrator privileges or external services.

If future options permit another stream or a platform-specific console backend, the selected destination and ownership rules must be explicit. The sink must never close a borrowed process-wide stream.

## 8. Record formatting contract

Formatting is part of the observable diagnostic interface. It must be predictable enough for people, support tools, and automated tests to interpret.

A complete rendered record should contain, at minimum:

1. a timestamp derived from `LogRecord::timestamp`;
2. the canonical severity label;
3. the category when present;
4. the message;
5. safe context or structured fields when the chosen output format promises to include them.

A recommended human-readable shape is:

```text
2026-12-25T05:10:17.123Z [INFO] [Application] Diagnostics subsystem started
```

This is an illustrative format, not a promise that the current implementation emits this exact timestamp precision or UTC suffix.

Formatting requirements:

- use the record timestamp, never the time at which the sink happens to write it;
- use a documented, unambiguous time basis; UTC/ISO-8601 is preferred for cross-machine correlation;
- include a stable severity label;
- preserve category and message content without silently truncating them;
- define a stable ordering for any included context and fields;
- format typed values without losing their type meaning where practical;
- use locale-independent numeric formatting for machine-relevant values;
- ensure one logical record remains distinguishable from the next;
- append exactly the documented record terminator;
- avoid implementation-defined formatting that makes tests or log parsers unreliable.

If the implementation intentionally uses local time for a human-facing console, it must identify that time basis clearly and must not append a misleading `Z` UTC marker. Time conversion must be thread-safe on every supported platform.

### 8.1 Multiline and control-character handling

Messages, categories, field keys, and field values may contain newlines, carriage returns, tabs, terminal escape characters, or other control bytes.

The sink must prevent these characters from forging additional records, overwriting prior terminal output, injecting terminal commands, or making severity/category boundaries ambiguous. The rendering policy must be documented and consistent; escaping control characters is preferred for a single-line record format.

The sink must not silently normalize ordinary printable Unicode text into unrelated content. Invalid encoding or non-printable bytes must be handled safely and predictably.

### 8.2 Color and terminal capabilities

Plain text is the portable baseline. Color is optional and must never be required to understand severity.

If color support is added:
- it must be opt-in or based on a reliable, documented terminal capability policy;
- it must not emit ANSI escape sequences into redirected output by default;
- every color sequence must be reset within the same record;
- severity meaning must remain available in text;
- unsupported terminals and non-interactive streams must receive readable plain text;
- color must not alter the original record.

No color policy may require a GUI or higher-level platform dependency in Level 1.

## 9. Privacy and security

The sink is a boundary at which diagnostic content becomes externally observable through the process output stream.

Security requirements:

- never add credentials, secrets, environment variables, project contents, or personal data that are absent from the input record;
- do not serialize arbitrary object memory, pointers, or private implementation state;
- preserve the redaction performed by the Logger pipeline;
- never reverse, bypass, or weaken redaction;
- do not treat a message or field as trusted terminal markup;
- escape terminal-control and record-injection characters;
- do not expose filesystem paths or source metadata beyond what the record already contains and policy permits;
- avoid echoing output failures with the original sensitive record;
- keep fallback error messages short and free of record payloads.

The Logger's configured redaction policy is applied before records are dispatched to sinks. ConsoleSink must not become a competing redaction-policy owner. Any direct use of `Write` outside the Logger pipeline must follow the shared contract for supplying appropriately sanitized records; a direct sink call must not be mistaken for proof that the full logging security pipeline ran.

## 10. Thread safety and ordering

The Logger dispatches records from its worker to registered sinks, but the public sink interface can also be called directly. The sink's concurrency contract must therefore be explicit.

Required behavior:

- concurrent calls must not cause data races in sink-owned state;
- two records must not interleave into an ambiguous or corrupted output line;
- formatting state must be local to the call or otherwise synchronized;
- the sink must not retain references to caller-owned records;
- the implementation must not hold a sink lock while invoking arbitrary callbacks;
- lock scope must be narrow and must not include unrelated application work;
- lock ordering must not create a cycle with Logger or other sinks;
- blocking must be bounded by the behavior of the underlying stream and documented platform constraints.

When several producers submit records through one Logger, the Logger's sequence/dispatch order is authoritative. ConsoleSink must preserve the order in which its `Write` calls are accepted for output; it must not independently reorder records by timestamp or severity.

The sink must not spawn an unbounded worker thread or maintain an unbounded secondary queue. Any future asynchronous console backend requires a separately specified bounded-buffer, shutdown, loss, and error-reporting contract.

## 11. Write operation and error propagation

`Write(const LogRecord&)` represents one attempt to render and emit one record.

It must:

1. validate any input state needed to render safely;
2. format the record without mutating it;
3. write the complete rendered record using the documented stream policy;
4. detect observable stream failure;
5. return success only when the write operation has been accepted by the output stream;
6. return a meaningful `DiagnosticError` and safe message on failure.

The implementation must not report success unconditionally after a failed stream operation. It must not throw ordinary output failures through the Logger worker. Unexpected exceptions must be converted to a documented diagnostic result at the sink boundary where feasible.

An output failure must not trigger recursive logging through the same ConsoleSink. If a fallback is necessary, it must be bounded, independent, and must not expose the failed record's sensitive payload.

The sink must not silently swallow a failure, pretend that another sink delivered the record, or terminate the process because console output is unavailable.

## 12. Flush semantics

`Flush()` requests that pending output buffered by the selected stream be pushed through the stream's flush operation.

It must:
- call the underlying stream flush operation;
- inspect the resulting stream state;
- return a failure result when flushing fails;
- avoid claiming durable disk persistence or terminal display completion;
- be safe when called repeatedly;
- not close the stream or change its global configuration;
- have a documented concurrency relationship with `Write`.

A no-op flush is acceptable only for a backend whose contract genuinely has no buffered output. It is not acceptable to return success while ignoring an observable flush failure.

The Logger owns the overall queue-drain and sink-flush sequence. ConsoleSink must not attempt to drain or inspect the Logger's private queue.

## 13. Lifecycle and resource ownership

ConsoleSink should have minimal lifecycle complexity. The default implementation borrows the process diagnostic stream and therefore does not own the lifetime of that stream.

Expected lifecycle:

- it can be constructed before Logger starts;
- it can be registered through `Logger::AddSink` before `Logger::Start`;
- it can receive writes only while the owning Logger's dispatch lifecycle permits them;
- it can be flushed during orderly shutdown;
- destruction must not close or invalidate process-wide standard streams.

The Logger owns the shared sink reference while registered. The sink must not own the Logger or call back into it during destruction.

ConsoleSink is not a crash-safe emergency logger. The C++ runtime, operating system, process termination, or hardware may prevent normal stream operations during a fatal failure. Crash reporting and emergency signal/termination handling remain separate responsibilities.

## 14. Performance and resource constraints

Console output is generally slower than in-memory record creation and may block on a terminal, pipe, or redirected file. The sink must make this cost visible in the architecture rather than disguising it.

Requirements:

- no unbounded internal buffering;
- no unnecessary thread creation;
- no repeated expensive conversions beyond what formatting requires;
- no full-record copies unless needed for safe formatting;
- no I/O on producer threads when used through the asynchronous Logger path;
- bounded temporary memory proportional to the record being rendered;
- no unbounded retry loop when the stream fails;
- no wait for a user interaction or terminal input;
- no performance claim without a reproducible measurement.

The sink cannot guarantee non-blocking console output for arbitrary operating-system streams. If a product requires strict real-time behavior, the producer must use the Logger's bounded asynchronous queue and appropriate overflow policy; the console sink itself must not be called directly from a real-time callback.

## 15. Platform portability

The public header must remain platform-neutral. Platform-specific implementation details belong in the source file and must be guarded appropriately.

### Windows

- support the repository's supported Windows toolchain and C++20 mode;
- do not require a console window to exist;
- support redirected standard streams;
- handle timestamp conversion using a thread-safe API;
- avoid leaking Windows headers or macros into public consumers;
- avoid assuming that every output destination is a classic console.

### Linux and other supported POSIX environments

- use thread-safe time conversion;
- support terminal, pipe, and redirected stream destinations;
- avoid terminal-specific assumptions unless capability detection is explicit;
- do not require a particular terminal emulator or desktop environment.

Platform-specific branches must preserve the same observable record and error contract. Differences that cannot be eliminated must be documented and tested.

## 16. Integration with Logger and DiagnosticsService

The intended data path is:

```text
Application / Foundation / higher-level consumer
                    |
                    v
              Logger::Log(...)
                    |
        filtering + redaction + bounded queue
                    |
                    v
              Logger worker
                    |
                    v
          ILogSink::Write(record)
                    |
                    v
              ConsoleSink
                    |
                    v
             std::clog stream
```

The default `DiagnosticsService::Initialize` path creates a Logger, registers a ConsoleSink, and starts the Logger. This makes console diagnostics available through the service without requiring each consumer to construct its own console output path.

The ownership boundaries are:

- Logger owns record admission, queueing, filtering, redaction, sequencing, and dispatch.
- ConsoleSink owns console formatting and output only.
- DiagnosticsService owns the Logger instance it creates and its service lifecycle.
- The process owns the standard diagnostic stream.
- Consumers that borrow `DiagnosticsService::Logs()` do not own or destroy the Logger.

Shutdown must stop new producers before the Logger is stopped, then allow the Logger to drain and flush according to its documented contract. ConsoleSink must not outlive or control the process stream.

## 17. Testing and acceptance matrix

Tests belong to Level 1 LoggingDiagnostics and must link the owning `GPlatform::Diagnostics` target. They must not be duplicated in higher-level modules. Tests that exercise only ConsoleSink are unit tests; tests involving Logger dispatch and shutdown are integration or concurrency tests according to the repository's test-ownership rules.

| Area | Required verification |
|---|---|
| Public header | Include `ConsoleSink.hpp` alone in a clean C++20 translation unit. |
| API | Construct the sink and use it through `std::shared_ptr<ILogSink>`. |
| Basic write | A valid record produces one complete, recognizable output record. |
| Severity | Every valid severity maps to its documented label. |
| Invalid values | Unknown severity values are handled without undefined behavior. |
| Timestamp | Output derives from the record timestamp and uses the documented time basis. |
| Content | Category, message, and supported context/fields are preserved. |
| Empty values | Empty category/message and absent optional metadata are safe. |
| Multiline | Newline, carriage return, tab, and control characters cannot forge records. |
| Unicode | Printable Unicode text is preserved according to the encoding contract. |
| Stream failure | Write failures are observable through `DiagnosticResult<void>`. |
| Flush | Flush failure is observable; repeated flush is safe. |
| Concurrency | Concurrent writes produce complete, non-interleaved records. |
| Ordering | The sink does not reorder Logger dispatch calls. |
| Security | Sanitized input remains sanitized; terminal injection is neutralized. |
| Lifecycle | Destruction does not close process standard streams. |
| Integration | DiagnosticsService's default sink path can write and shut down cleanly. |
| Portability | Build and behavior are checked on each supported platform/toolchain. |
| Packaging | Installed consumers can include the header and link the exported target. |

Tests must not rely solely on visually inspecting a developer terminal. Prefer a controlled stream seam or isolated process capture for deterministic assertions. Tests must restore any modified global stream state and must not make assumptions about the developer's terminal configuration.

Stress and concurrency tests must cover simultaneous calls, slow or redirected destinations, shutdown boundaries, and stream failure where the test environment permits. Sanitizer/race-detector results must be reported only when actually executed.

## 18. Build, installation, and package contract

The owning module's CMake target is `GPlatformDiagnostics`, with the public alias `GPlatform::Diagnostics`.

The header is part of the module's public include tree under `include/GPlatform/Diagnostics`; it must be included in the installed public headers and remain reachable through the package's exported include directories.

The public header must not require consumers to add private source, Engine, integrations, or repository-root include directories. A consumer should need only the supported package discovery/link flow and:

```cpp
#include <GPlatform/Diagnostics/Sinks/ConsoleSink.hpp>
```

A successful documentation change does not prove compilation, installation, export correctness, or runtime behavior. Those require the relevant build and consumer tests.

## 19. Usage pattern

A consumer that needs an independent Logger can register the sink using the public interface:

```cpp
#include <GPlatform/Diagnostics/Sinks/ConsoleSink.hpp>
#include <GPlatform/Diagnostics/Logging/Logger.hpp>

#include <memory>

int main()
{
    using namespace GPlatform::Diagnostics;

    Logger logger;
    auto console = std::make_shared<ConsoleSink>();

    const auto added = logger.AddSink(console);
    if (!added)
        return 1;

    const auto started = logger.Start();
    if (!started)
        return 2;

    const bool accepted = logger.Log(
        DiagnosticSeverity::Info,
        "Application",
        "Diagnostics initialized");

    const auto flushed = logger.Flush();
    const auto stopped = logger.Stop();

    return accepted && flushed && stopped ? 0 : 3;
}
```

This example illustrates the public ownership flow. Production callers must also define how they handle rejected records, flush failures, and shutdown ordering. The application must not use the sink after its owning objects have been destroyed.

## 20. Compatibility and evolution

Changes to ConsoleSink must preserve the following invariants:

- one canonical type in `GPlatform::Diagnostics`;
- implementation owned by LoggingDiagnostics;
- dependence on `ILogSink` and `LogRecord`, not higher-level domains;
- stable severity semantics;
- explicit output destination and formatting contract;
- safe concurrent behavior;
- observable output/flush failures;
- no ownership of process-wide streams;
- no hidden global configuration;
- no duplicate console logger or competing output queue.

Any change to the public constructor, method signatures, formatting guarantees, or error semantics must be reviewed against downstream consumers and package compatibility. New formatting features must not force unnecessary dependencies into the foundational public header.

## 21. Definition of done

The ConsoleSink contract is complete when:

1. the dedicated public header is self-contained and installed;
2. the class remains the single canonical `ILogSink` implementation for the default console destination;
3. record formatting is stable, safe, and documented;
4. output and flush failures are propagated accurately;
5. concurrent writes cannot corrupt record boundaries;
6. privacy and terminal-injection requirements are satisfied;
7. lifecycle and stream ownership are unambiguous;
8. Windows and POSIX behavior follow the same public contract;
9. owner-level unit, integration, concurrency, and package tests pass in supported environments;
10. all claims of testing, performance, and platform support are backed by actual evidence.

**Governing principle:** ConsoleSink is a small output boundary with a large reliability responsibility. It must make diagnostic information visible without changing its meaning, compromising user data, corrupting output, blocking critical application paths unexpectedly, or becoming a second logging system.
