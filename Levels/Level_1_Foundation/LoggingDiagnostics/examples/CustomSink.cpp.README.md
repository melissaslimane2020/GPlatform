# CustomSink.cpp — Custom Diagnostic Sink Example

## 1. Purpose and architectural role

`CustomSink.cpp` demonstrates how an application can provide its own diagnostic output destination by implementing the public `GPlatform::Diagnostics::ILogSink` contract and registering that implementation with a `GPlatform::Diagnostics::Logger`.

A sink is an output boundary. It receives diagnostic records already produced by the logging API and is responsible for delivering each record to one destination or backend. Depending on the application, that destination may be an in-memory collector, a structured file writer, a telemetry bridge, a remote diagnostics gateway, an application-owned monitoring service, or a test recorder.

A custom sink must not become a second logger. It must not redefine severity policy, create a competing logging queue, or silently replace the owning diagnostics service. It should implement the sink contract and leave record creation, filtering, queueing, sequencing, and dispatch to the logger.

This document describes the intended engineering contract and the behavior that a correct custom sink example should teach. It is not a claim that every production capability described here is already implemented by the current sample or by every sink backend.

## 2. Public contract

The public contract is declared in:

- `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`
- `include/GPlatform/Diagnostics/Logging/ILogSink.hpp`
- `include/GPlatform/Diagnostics/Diagnostics.hpp`

The umbrella header `GPlatform/Diagnostics/Diagnostics.hpp` exposes the diagnostics API used by the example. The sink interface has two required operations:

```cpp
class ILogSink {
public:
    virtual ~ILogSink() = default;

    virtual DiagnosticResult<void> Write(const LogRecord& record) = 0;
    virtual DiagnosticResult<void> Flush() = 0;
};
```

### 2.1 Write

`Write(const LogRecord&)` receives one immutable record and attempts to deliver it to the destination.

A correct implementation should:

- Treat the input record as borrowed data. The reference is valid for the duration of the call; copy the record or the required fields before retaining them beyond the call.
- Preserve the semantic information needed by the destination: timestamp, severity, category, message, sequence, context, source metadata, and structured fields where applicable.
- Return a successful `DiagnosticResult<void>` only when the sink has completed the write operation according to its documented delivery semantics.
- Return a meaningful diagnostic error when the destination rejects the record or an I/O operation fails.
- Avoid unbounded blocking, unbounded memory growth, and hidden retry loops.
- Avoid recursively logging sink failures through the same logger. That can create recursion, queue pressure, or deadlock under blocking backpressure.
- Avoid retaining references to the caller's `LogRecord`.

The current logger dispatches records on its worker thread and catches exceptions thrown by sink implementations. Nevertheless, returning `DiagnosticResult<void>` is the preferred failure path: it makes expected failures explicit and avoids relying on exception handling as normal control flow.

### 2.2 Flush

`Flush()` asks the sink to push any buffered data to its destination as far as that destination's contract permits.

Examples include flushing a file stream, committing a buffered batch, or waiting for an in-flight sink-owned operation. An in-memory sink with no pending buffered output may legitimately return success without additional work.

A successful flush must not be described as a guarantee of physical-media durability unless the implementation actually requests and verifies the required operating-system or storage guarantees. Stream flushing, remote acknowledgement, durable commit, and replicated persistence are different guarantees and must not be conflated.

### 2.3 Error model

Both operations return `DiagnosticResult<void>`. Implementations should use the existing `DiagnosticError` categories where they fit, and provide a concise, non-sensitive diagnostic message.

Do not return success after a failed write merely to keep the logger's statistics attractive. Do not include credentials, private payloads, or untrusted content in error messages.

The current logger catches exceptions from `Write()` and `Flush()`. A thrown exception from `Write()` is counted as a write failure by the worker; the exception detail is not exposed as a per-sink error report. A returned write failure is likewise reflected in the logger's aggregate write-error accounting. A custom sink should therefore report expected errors through its result value and may maintain its own appropriately synchronized error details if operational diagnosis requires them.

## 3. Ownership and registration lifecycle

A custom sink is registered with:

```cpp
auto sink = std::make_shared<MyCustomSink>();
auto added = logger.AddSink(sink);
```

The logger stores a shared pointer to the sink. The caller may keep another shared pointer when it needs to inspect sink-owned counters or snapshots, but the sink must remain valid until the logger has stopped using it.

The supported lifecycle is:

1. Construct the logger and configure its diagnostics settings.
2. Construct each sink and establish its destination resources.
3. Register sinks with `Logger::AddSink()`.
4. Check every registration result.
5. Start the logger with `Logger::Start()` and check the result.
6. Submit records only after the logger has started.
7. Stop producers before final shutdown when the application owns those producer threads.
8. Call `Logger::Flush()` when the application needs an explicit flush boundary and inspect its result.
9. Call `Logger::Stop()` and check the result.
10. Release application-owned sink references after the logger has completed shutdown.

The current implementation rejects `AddSink()` after the logger is running. Therefore, registration belongs before `Start()`. The current public API does not expose a sink-removal operation; do not imply that a running sink can be dynamically detached through this example.

A sink should acquire destination resources through RAII and release them deterministically. If construction or initialization of the destination can fail, represent that failure explicitly in the sink's construction/factory contract rather than creating an apparently valid sink that silently discards every record.

## 4. Threading and concurrency contract

The current `Logger` uses a bounded queue and a worker thread. Producer calls submit records to that queue; the worker removes records and invokes the registered sinks. The current worker invokes sinks sequentially for each record.

This has important consequences:

- A sink's `Write()` normally runs on the logger's worker thread, not on the producer thread.
- A slow sink delays delivery to subsequent sinks because the current worker calls them sequentially.
- The sink must not assume that `Write()` runs on the thread that called `Logger::Log()`.
- If the same sink object can be reached through more than one logger or through application code, its mutable state must be synchronized accordingly.
- Any state inspected by the application while the worker is active must use atomics, a mutex, or another well-defined synchronization mechanism.
- A sink must not call `Stop()` on the logger from its own `Write()` or `Flush()` callback.
- A sink must not call back into the same logger to report its own failure.
- Do not hold a sink mutex while invoking arbitrary application callbacks or external code unless the callback and lock-order contract is explicitly controlled.

The current implementation has one dispatch worker per `Logger`; this is an implementation observation, not a promise that all future logger versions will preserve a single-threaded sink-dispatch model. A reusable sink should document its own thread-safety guarantees and remain correct if the surrounding application introduces additional access paths.

For a sink that buffers data, protect the buffer and its lifecycle state. Keep critical sections short. Never hold a lock while waiting indefinitely for a remote service or an external process.

## 5. Queueing, backpressure, and delivery semantics

The logger's `DiagnosticsConfig` defines a bounded queue, a minimum severity, secret-redaction configuration, and the overflow behavior. The default queue capacity in the current API is 8192 records.

With non-blocking overflow behavior, a full queue causes a new record to be rejected and counted as dropped. With blocking overflow behavior, a producer may wait for queue space. These are materially different latency and reliability choices.

A successful return from:

```cpp
logger.Log(severity, category, message);
```

means that the record was accepted by the logger's in-memory queue. It does not, by itself, prove that a sink wrote the record, that a remote service acknowledged it, or that the record is durable across process or machine failure.

The example should teach callers to distinguish at least these stages:

- **Rejected or filtered:** the logger did not enqueue the record.
- **Accepted:** the logger accepted the record into its queue.
- **Dispatched:** the worker invoked the sink.
- **Written:** the logger counted the record as successfully written to all registered sinks.
- **Write error:** at least one sink failed for that record.
- **Flushed:** the sink's flush operation completed according to its own contract.
- **Durable or acknowledged:** only a stronger sink-specific guarantee, when actually implemented and verified.

A custom sink that adds its own buffer must define a separate capacity, overflow policy, retry policy, and shutdown policy. It must not create an unbounded secondary queue that defeats the logger's bounded-queue protection.

## 6. Redaction, privacy, and trust boundaries

The current logger applies `LogRedactor` to a record before enqueueing it when `DiagnosticsConfig::redactSecrets` is enabled. The current redactor recognizes a limited set of secret-like keys and text patterns; it is not a general data-loss-prevention engine and must not be treated as a complete privacy boundary.

A custom sink should:

- Treat every record and field as potentially sensitive.
- Avoid collecting data that the destination does not need.
- Avoid copying entire records when only a small, approved subset is required.
- Apply destination-specific data minimization and sanitization before persistence or transmission.
- Never log authentication tokens, passwords, API keys, private keys, or other credentials.
- Avoid placing raw messages or field values in URLs, exception strings, filenames, or remote service metadata.
- Use encrypted and authenticated transport when sending records outside the process or machine.
- Define retention, access control, deletion, and tenant/project isolation for persistent or remote destinations.
- Make external transmission opt-in and visible to the owning application where required.

A sink must not disable redaction simply because it needs structured data. If the application requires richer structured diagnostics, it should define safe field classifications and redaction rules rather than bypassing the protection.

## 7. Reference implementation shape

The following compact implementation illustrates the intended shape of a custom sink. It uses an atomic counter because it has no compound mutable state and exposes only a count. A real sink should replace the counter with its actual destination logic and report destination failures.

```cpp
#include "GPlatform/Diagnostics/Diagnostics.hpp"

#include <atomic>
#include <memory>

class CountingSink final : public GPlatform::Diagnostics::ILogSink
{
public:
    GPlatform::Diagnostics::DiagnosticResult<void>
    Write(const GPlatform::Diagnostics::LogRecord&) override
    {
        count_.fetch_add(1, std::memory_order_relaxed);
        return {};
    }

    GPlatform::Diagnostics::DiagnosticResult<void>
    Flush() override
    {
        return {};
    }

    unsigned Count() const noexcept
    {
        return count_.load(std::memory_order_relaxed);
    }

private:
    std::atomic<unsigned> count_{0};
};

int main()
{
    using namespace GPlatform::Diagnostics;

    Logger logger;
    auto sink = std::make_shared<CountingSink>();

    if (!logger.AddSink(sink))
        return 1;

    if (!logger.Start())
        return 2;

    const bool accepted =
        logger.Log(DiagnosticSeverity::Info, "custom", "hello");

    if (!accepted)
    {
        (void)logger.Stop();
        return 3;
    }

    const auto flushed = logger.Flush();
    const auto statistics = logger.Statistics();
    const auto stopped = logger.Stop();

    if (!flushed || !stopped)
        return 4;

    return sink->Count() == 1 &&
           statistics.accepted == 1 &&
           statistics.written == 1 &&
           statistics.writeErrors == 0
        ? 0
        : 5;
}
```

The implementation intentionally does not perform I/O. It demonstrates the interface, shared ownership, registration order, lifecycle checks, accepted-record semantics, and a thread-safe observation point. A production sink must replace the counting operation with a real destination write and meaningful error reporting.

## 8. Production sink design checklist

Before a custom sink is used outside a small example, its owner should answer all of the following.

### Destination and data contract

- What destination does the sink own?
- Which fields from `LogRecord` are retained, transformed, or omitted?
- Is the output human-readable, structured, or both?
- Is the schema versioned and stable for downstream consumers?
- Are timestamps and severity values represented without losing meaning?
- Is the output encoding defined?

### Reliability and failure behavior

- What does a successful `Write()` guarantee?
- Which failures are returned, retried, or treated as permanent?
- Is retry bounded by count, elapsed time, and total resource usage?
- Can the sink duplicate records after a retry or restart?
- What does `Flush()` guarantee, and what does it not guarantee?
- What happens when the destination becomes unavailable?
- Can shutdown complete within a defined time budget?

### Concurrency and resource ownership

- Is every shared field protected?
- Can the sink be used by multiple logger instances?
- Are buffers bounded?
- Are locks held only for short, predictable operations?
- Are streams, sockets, handles, and worker resources released through RAII?
- Is the sink safe during application shutdown and partial initialization?

### Security and operations

- Are secrets and personal data excluded or redacted?
- Is remote transport authenticated and encrypted?
- Are destination permissions least-privilege?
- Are retention and deletion rules explicit?
- Can operators observe sink health without recursively logging through the same failing sink?
- Are destination failures distinguishable from logger queue drops?

A sink should not be described as reliable, durable, lossless, secure, or production-ready until its specific guarantees have been implemented and tested.

## 9. Verification expectations

The custom sink example should remain small and deterministic. The sink contract itself should be validated by tests that cover more than the happy path.

Recommended test coverage includes:

1. **Registration:** a valid sink is retained; a null sink is rejected; registration after start is rejected by the current implementation.
2. **Delivery:** an accepted record reaches the sink exactly once under a non-overloaded test configuration.
3. **Record fidelity:** severity, category, message, timestamp, sequence, context, and structured fields are preserved as required by the sink contract.
4. **Flush:** the sink receives a flush request after queued work has drained.
5. **Write failure:** a returned failure increments the logger's write-error accounting and does not prevent later sinks from being invoked.
6. **Exception containment:** a throwing sink does not terminate the worker or prevent unrelated sinks from receiving the same record.
7. **Flush failure:** a sink flush failure is returned by an explicit logger flush; shutdown behavior and statistics are checked separately.
8. **Concurrency:** concurrent producers do not corrupt sink state or duplicate records.
9. **Backpressure:** full-queue behavior matches the configured drop or block policy.
10. **Shutdown:** accepted queued records are drained before the worker exits, subject to the logger's actual implementation and the sink's completion behavior.
11. **Privacy:** sensitive values do not reach the sink when the configured redaction policy is expected to remove them; destination-specific redaction is tested independently.
12. **Resource failure:** unavailable files, broken connections, permission errors, and destination recovery produce explicit results.

The repository contains dedicated diagnostics tests, including concurrent logging and sink-failure coverage. Those tests are useful context, but their existence alone is not evidence that this example or every production sink has passed them.

## 10. Build integration

The example is registered by:

`examples/CMakeLists.txt`

Its executable target is:

`GPlatformDiagnosticsCustomSink`

The target links against:

`GPlatform::Diagnostics`

The examples directory is included when `GPLATFORM_DIAGNOSTICS_BUILD_EXAMPLES` is enabled. The parent diagnostics target requires C++20 and links the platform thread library.

A consumer should use the exported diagnostics target rather than manually adding private implementation source files. This preserves the module's public dependency and packaging boundary.

## 11. Scope and non-goals

A custom sink is not responsible for:

- Creating or owning the application's global diagnostics lifecycle.
- Replacing the logger's filtering, sequencing, or queue policy.
- Defining a second severity or record model.
- Providing distributed tracing, metrics aggregation, or alert evaluation merely because it receives log records.
- Guaranteeing durable storage or remote delivery without a concrete persistence/acknowledgement implementation.
- Repairing a failed logger or hiding errors from the application.
- Circumventing privacy, retention, or access-control policy.

Use the owning diagnostics service for application-wide diagnostics composition. Use a custom sink only when an application needs a distinct output destination or a controlled integration boundary.

## 12. Acceptance criteria for this example

The example and its documentation are fit for purpose when:

- The implementation uses the public `ILogSink` interface and public diagnostics types.
- The sink's ownership and lifetime are clear.
- Registration, start, logging, flush, and stop results are checked.
- The example distinguishes queue acceptance from sink delivery.
- Any state shared with the application is synchronized.
- Sink failures are returned explicitly and never converted into false success.
- The example does not claim durability, remote delivery, or complete privacy protection that it does not implement.
- The target remains linked to `GPlatform::Diagnostics` through the existing CMake target.
- Tests cover successful delivery, failure isolation, flush behavior, concurrency, and shutdown semantics.

The central principle is simple: **a custom sink is a small, explicit, failure-aware output adapter whose behavior is governed by the diagnostics logger contract.** Its value comes from preserving record meaning, bounded resource use, clear ownership, honest delivery semantics, and safe failure behavior—not from merely implementing two virtual functions.
