# EventDiagnostics.hpp — Public EventBus Diagnostic Presentation Contract

> **Document type:** Architectural contract and implementation target  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Public header:** \`include/GPlatform/Events/EventDiagnostics.hpp\`  
> **Language baseline:** C++20  
> **Primary consumer:** EventBus hosts, diagnostics integrations, support tooling, tests, and higher-level observability adapters  
> **Normative intent:** This document specifies the qualities and behavior the final public header must provide. It is not a statement that every capability described here is already implemented.

---

## 1. Purpose

\`EventDiagnostics.hpp\` is the public presentation boundary for turning an immutable EventBus diagnostic observation into a compact, deterministic, human-readable representation.

Its central responsibility is to make operational state understandable without exposing mutable internals, requiring callers to inspect implementation objects, or making diagnostic formatting a second source of truth.

The header should help an operator or developer answer questions such as:

- What lifecycle state was observed?
- How much work is waiting, executing, or pending?
- What aggregate outcomes have been recorded?
- Are storage, transport, and retry-worker health indicators reporting a problem?
- Are queue pressure, latency, or consumer-admission indicators unusual?
- Which values are counters, which are gauges, and which are bounded observations?
- Is the returned description safe to display in logs, support bundles, or a local diagnostics panel?

The diagnostic presentation layer must preserve the meaning of the source snapshot. It must not invent health conclusions, silently reinterpret counters, or imply guarantees stronger than the underlying EventBus contract.

**Core rule:** observe through the public snapshot, format that observation, and leave ownership and runtime behavior with the EventBus components that own them.

## 2. Architectural ownership

The file belongs to Level 1 Foundation because it presents diagnostics for the Level 1 EventBus contract. It is not an independent metrics collector, history store, audit journal, tracing SDK, or logging backend.

| Concern | Authoritative owner | Responsibility of EventDiagnostics |
|---|---|---|
| EventBus lifecycle | EventBus lifecycle coordinator | Present the sampled lifecycle value |
| Aggregate counters and latency | \`EventMetrics\` | Present the supplied metrics snapshot without recalculation |
| Queue depth, capacity, and pressure | \`EventQueue\` | Present queue observations with their units and meanings |
| Subscription registry | Subscription registry | Present bounded counts only; never expose subscription objects |
| Dispatch workers | Dispatch engine | Present configured/observed counts only when their semantics are explicit |
| Recent in-memory event history | \`EventHistory\` | Do not duplicate or persist history |
| Durable audit trail | \`EventAuditSink\` and its configured owner | Do not claim that a formatted string is an audit record |
| Traces and spans | Event tracing contract and host tracing integration | Preserve correlation references only when explicitly included in a safe snapshot |
| Logging destinations | Host application / logging integration | Return text; do not choose or own a destination |
| Dashboards and UI | Higher-level product layers | Supply presentation-ready information without moving EventBus ownership upward |

The public header must remain a consumer of diagnostic value types. It must not become a second owner of their state.

### 2.1 Non-responsibilities

The header must not:

- publish, subscribe to, dispatch, retry, acknowledge, or replay events;
- start, stop, pause, or reconfigure the EventBus;
- create threads, timers, background tasks, or polling loops;
- access private \`detail/\` implementation objects;
- mutate counters, gauges, histograms, queue state, or lifecycle state;
- write journals, audit records, files, sockets, or telemetry;
- authenticate users or authorize diagnostic access;
- make retention, redrive, deletion, or recovery decisions;
- inspect event payloads to infer business meaning;
- retain references or pointers into the EventBus after formatting;
- turn a diagnostic observation into a durable checkpoint.

These boundaries keep diagnostics observational, predictable, and safe to call from operational code.

## 3. Public API and include contract

The public include path is:

\`\`\`cpp
#include <GPlatform/Events/EventDiagnostics.hpp>
\`\`\`

The namespace is:

\`\`\`cpp
GPlatform::Events
\`\`\`

The header should expose a small, stable set of formatting functions and, only where justified, small formatting options or result value types. It should not reproduce the EventBus API.

The primary operation should remain a non-mutating formatter for an already captured \`EventBusSnapshot\`. The established \`Describe(const EventBusSnapshot&)\` name is the compatibility anchor. Its contract should be explicit:

- accepts a const snapshot reference;
- does not require a live EventBus instance;
- does not acquire EventBus locks or call back into the bus;
- returns an owning \`std::string\`;
- does not retain references to the input;
- does not modify the snapshot;
- produces deterministic output for equivalent snapshot values;
- does not throw for ordinary valid snapshot values unless the public API explicitly documents allocation failure behavior.

If additional formatting overloads or options are introduced, they must be additive and must not make existing source usage ambiguous.

### 3.1 Dependency direction

The intended dependency direction is:

\`\`\`text
EventBus runtime owners
        |
        v
EventBusSnapshot value
        |
        v
EventDiagnostics formatter
        |
        v
Host logging / UI / support tooling
\`\`\`

The formatter must not include the full EventBus facade merely to obtain the snapshot declaration. The snapshot is a value contract and should be independently includable. The final include graph should use the narrowest public headers that declare the types directly referenced by the formatter.

The header must:

- include every standard and project type it directly uses;
- not depend on transitive includes;
- not include private \`detail/\` headers;
- avoid introducing a circular dependency with \`EventBus.hpp\` or \`EventBusTypes.hpp\`;
- compile when included first in an otherwise minimal C++20 translation unit;
- avoid non-portable platform APIs and platform-specific formatting behavior;
- keep implementation-only helpers out of the public namespace unless they are deliberately documented API.

A public header should not force downstream consumers to include unrelated EventBus facilities merely to format a snapshot.

## 4. Input model: EventBusSnapshot

The formatter's primary input is the immutable value observation represented by \`EventBusSnapshot\`.

The snapshot is assembled from the components that own the underlying information. It is not a command, synchronization primitive, durable checkpoint, or promise that every field was sampled at one indivisible instant.

The formatter must respect that observation model. It must not imply transactional consistency between independently sampled counters, queue gauges, lifecycle state, and worker counts.

### 4.1 Lifecycle state

The lifecycle state must be presented symbolically and consistently:

| State | Meaning |
|---|---|
| \`Created\` | The bus object exists but has not entered its operational state |
| \`Running\` | The bus is operational and accepts work according to its policies |
| \`Stopping\` | Shutdown has begun; new work may be rejected while accepted work drains or is cancelled |
| \`Stopped\` | Shutdown completed; the instance is not restartable |

The formatter must not expose an implementation-dependent integer as the primary lifecycle representation. Enum ordinals are not a stable diagnostic vocabulary and may change when the enum evolves.

A symbolic state name is required. If an unknown or future enum value is encountered, the formatter should emit an explicit stable fallback such as \`Unknown\` rather than crashing, indexing outside a table, or presenting a misleading known state.

The output must not infer lifecycle from worker count, queue closure, or the presence of pending tasks. The lifecycle owner is authoritative.

### 4.2 Aggregate metrics

The formatter should support the metrics represented by the snapshot, including, where present:

- published, delivered, failed, rejected, queued, and cancelled totals;
- slow-callback and consumer-admission-rejection totals;
- queue depth, active dispatches, pending tasks, and oldest-event age;
- storage and transport health flags;
- retry-worker-running state;
- latency histogram summaries for declared latency kinds;
- bounded dimension counters for consumer, event type, and tenant dimensions.

Each metric must preserve its source semantics.

**Counters** are cumulative outcomes over the lifetime of their metrics owner unless a documented reset facility exists. They are not current object counts.

**Gauges** describe a current observation and may rise or fall. They are not lifetime totals.

**Histograms** summarize observations over a measurement interval or metrics-owner lifetime according to their implementation. They are not individual event records and must not be described as exact per-event timings.

The formatter should label units explicitly. Time values should use one documented unit per field, for example microseconds for latency fields whose source type is named in microseconds. Do not silently mix milliseconds, microseconds, and seconds.

### 4.3 Queue metrics

Where the snapshot carries queue metrics, the formatter should distinguish queue-owned values from EventBus-wide task values.

Useful queue observations include:

- current queue depth;
- configured capacity;
- high-water mark;
- critical-priority depth;
- accepted, rejected, and dropped totals;
- blocked producer count;
- closed state;
- enqueue-to-dispatch latency;
- oldest queued-item age.

Queue depth is not equivalent to pending tasks. A task may have left the queue and still be pending or actively executing. The output must preserve this distinction.

If a convenience field duplicates a nested queue metric, the formatter should either avoid printing it twice or label the duplicate explicitly. The snapshot's documented authoritative field must win if independently sampled values differ.

### 4.4 Structural counts

The formatter may present bounded structural counts such as:

- active subscriptions;
- queue depth;
- configured worker count;
- retained in-memory history records.

The wording must identify what is counted. A configured worker count must not be described as the number of currently alive operating-system threads unless that is exactly what the source measures.

Never print callback objects, subscription handles, thread identifiers, internal pointers, addresses, or registry contents as a substitute for these counts.

## 5. Output contract

The main \`Describe\` operation should produce a concise, stable, human-readable diagnostic summary.

The output should be:

1. **Deterministic:** the same logical snapshot produces the same field ordering and textual representation.
2. **Explicit:** labels identify the values and units.
3. **Bounded:** output size is limited by a deliberate policy, especially if optional dimension details are ever included.
4. **Non-sensitive:** it contains no event payloads, credentials, secrets, or unrestricted user-controlled strings.
5. **Parseable enough for support:** stable labels and separators make the summary searchable, but it is not advertised as a versioned machine interchange format unless a formal schema is introduced.
6. **Locale-independent:** decimal digits, boolean spelling, and numeric formatting do not vary with the host locale.
7. **Portable:** output does not depend on operating-system-specific enum values or path syntax.
8. **Honest:** absent, unknown, or invalid values are not silently converted into healthy-looking defaults.

A concise one-line representation is appropriate for routine logs. A separate verbose representation may be added only if there is a concrete consumer and a clear output-size/privacy policy.

### 5.1 Field ordering

The summary should use a fixed order, grouping related fields:

1. lifecycle;
2. subscription and worker structure;
3. queue pressure;
4. event outcome counters;
5. active/pending workload gauges;
6. health indicators;
7. latency summary.

Fixed ordering makes logs diffable and reduces noise in support tooling.

### 5.2 Boolean and enum rendering

Boolean values should use explicit stable words such as \`true\` / \`false\`, or a documented \`healthy\` / \`unhealthy\` vocabulary where the field is a health indicator.

Enums should be rendered by symbolic names. Avoid \`static_cast<int>\` as the public representation.

For enum values not recognized by the current formatter, use an explicit unknown marker. Do not assume enum values are contiguous unless the enum contract guarantees it.

### 5.3 Numeric rendering

- Use unsigned-safe formatting for unsigned counters.
- Do not narrow 64-bit counters to \`int\`, \`long\`, or platform-sized values.
- Do not perform arithmetic that can overflow merely to produce a display value.
- Avoid percentages unless the denominator is present, nonzero, and semantically compatible.
- Avoid rate calculations unless the snapshot includes a trustworthy time interval or the caller supplies one.
- Do not infer throughput from cumulative totals without a time basis.
- Do not imply histogram percentiles unless the histogram representation supports a documented percentile calculation.
- If a derived ratio is added, define rounding, zero-denominator behavior, and overflow handling.

### 5.4 Empty and invalid observations

A zero count is a valid value and should be displayed as zero where useful. It must not be conflated with missing information.

If an optional field is absent in a future snapshot version, omit it or show an explicit unavailable marker. Do not invent a default that looks like a measured zero.

The formatter should not validate or repair the EventBus itself. Its responsibility is faithful presentation. If a snapshot can contain inconsistent values because it is sampled concurrently, describe the observation as sampled rather than attempting to reconcile it.

## 6. Privacy and data classification

Event diagnostics can contain operational metadata that becomes sensitive when joined with project, tenant, workspace, source, producer, or trace identifiers.

The formatter must default to a minimal aggregate view.

### 6.1 Data that must never be rendered

The summary must never include:

- event payload bytes or serialized payload text;
- authentication credentials, tokens, private keys, or secrets;
- raw cryptographic material;
- callback captures or application object contents;
- filesystem paths that reveal user directories or deployment secrets;
- raw network endpoints containing credentials;
- unbounded exception text or arbitrary user-supplied messages;
- unrestricted tenant, workspace, project, producer, or user identifiers;
- confidential or restricted metadata merely because it is present in a snapshot.

The current snapshot contract is aggregate-oriented. The formatter should not reach outside it to retrieve additional data.

### 6.2 Classification-aware behavior

Where a diagnostic input contains data classification, redaction must be applied before presentation, not after a string has already been emitted to a log destination.

At minimum, the formatting policy must preserve the EventBus classification boundary:

- Public and Internal aggregate fields may be shown when the host's diagnostic policy permits them.
- Confidential metadata must be omitted or irreversibly redacted in the default presentation.
- Restricted metadata must receive the strongest redaction policy and must not leak through labels, identifiers, exception details, or dimension values.

A formatter that only receives aggregate counters should keep its output aggregate-only. If a future API accepts richer diagnostic context, it must require an explicit redaction policy and must not default to exposing identifiers.

### 6.3 Privacy is not authorization

Redacting output does not authorize a caller to obtain a snapshot. Higher-level hosts remain responsible for access control, operator permissions, and secure delivery of diagnostic information.

Likewise, a formatted string is not a substitute for the EventBus audit sink. Audit records have their own retention, access, and durability contract.

## 7. Thread safety and snapshot consistency

The formatter should be a pure read-only operation over the supplied value.

It should have no mutable global state, static scratch buffers, shared stream objects, or process-wide caches. Concurrent calls with independent snapshots must be safe.

The function must not lock the EventBus, queue, registry, or metrics owner. Snapshot capture belongs to the EventBus API; formatting happens after capture.

A snapshot may contain fields sampled at slightly different times. This is acceptable if documented by the snapshot contract. The formatter must not label the summary as an atomic system-wide instant or use language such as "exact current state" when that guarantee is absent.

If the formatter uses helper functions, they should be pure and deterministic. Any lookup table for enum names must be bounds-safe and immutable.

## 8. Performance and allocation behavior

Diagnostics must not become a source of operational pressure.

The formatter should:

- perform work proportional to the number of fields it emits;
- avoid scanning event history or subscription registries;
- avoid formatting every histogram bucket unless explicitly requested;
- avoid sorting or allocating intermediate collections for a compact summary;
- avoid expensive locale or stream initialization;
- avoid blocking I/O;
- avoid locks and synchronization with runtime workers;
- avoid repeated conversions of the same source value;
- keep output length predictable for the standard summary.

Returning \`std::string\` necessarily permits allocation. That allocation should be bounded by the known field set and should not scale with event payload size or event-history capacity.

If a no-allocation API is ever needed for a real-time path, it should be a separate carefully designed overload that writes into a caller-provided bounded buffer and reports truncation explicitly. The standard \`Describe\` API should not pretend to be allocation-free.

The formatter must not be called from a hard real-time callback unless the caller has explicitly accepted its allocation and execution characteristics.

## 9. Error handling and failure semantics

Formatting is not an operational action. It should not convert a diagnostic formatting problem into a change in EventBus state.

The API should have simple failure semantics:

- valid snapshots produce a useful summary;
- unknown enum values produce explicit fallback text;
- absent optional data is represented as unavailable or omitted;
- allocation failure follows normal C++ allocation behavior unless a separate non-throwing API is deliberately specified;
- no diagnostic formatting failure is silently reported as EventBus health.

Do not catch every exception and return a success-looking empty string. Such behavior hides failures and makes logs misleading.

Do not use the EventBus' \`EventResult\` to report formatter status: formatting is not event delivery.

If a future bounded-buffer formatter is introduced, it must distinguish complete output from truncated output. Truncation must never be silent.

## 10. Health indicators and operational interpretation

Health flags are observations supplied by their owners. The formatter may render them, but must not invent a global health verdict without a documented policy.

At minimum, distinguish:

- storage health;
- transport health;
- retry-worker running state;
- queue closure;
- lifecycle state.

A stopped retry worker is not automatically unhealthy when the bus is stopping or stopped. A closed queue is not automatically an error during orderly shutdown. Storage health and transport health are separate dimensions and must not be collapsed into one Boolean without preserving the underlying values.

The formatter may show a neutral summary such as \`storageHealthy=false\`; it should not claim the whole platform is down, degraded, or safe based on one flag.

Any future aggregate status must define:
- which source indicators participate;
- how unknown values are handled;
- how shutdown states are treated;
- whether a single failed subsystem dominates;
- whether the result is advisory or authoritative.

Until such a policy exists, present the individual indicators and leave interpretation to the host.

## 11. Latency and histogram presentation

Latency is useful only when its unit and measurement boundary are clear.

The EventBus metrics contract distinguishes latency kinds such as:

- enqueue to dispatch;
- callback execution;
- retry attempt;
- acknowledgement;
- storage flush.

The formatter should not merge these into one generic "latency" value. Each measures a different part of the event lifecycle.

For compact output, it is sufficient to show a bounded set of meaningful summary values such as observation count, maximum, and a documented average where the count is nonzero. If average latency is computed, use overflow-safe arithmetic and label it as an average over the recorded observations.

Histogram buckets may be included in a verbose diagnostic mode, but:
- bucket boundaries must be displayed with units;
- bucket semantics must be defined as upper bounds or ranges;
- the overflow bucket must be named clearly;
- empty buckets must not be mistaken for missing instrumentation;
- the output must not claim p50/p95/p99 unless those percentiles are actually computed by a documented algorithm.

The formatter must not derive latency from wall-clock timestamps when a monotonic measurement is already provided.

## 12. Relationship to EventHistory, audit, tracing, and logging

These systems are complementary and must remain separate.

### 12.1 EventHistory

\`EventHistory\` is a bounded in-memory record store that supports filtered queries and classification-aware redaction. \`EventDiagnostics\` should not copy or reimplement its retention, filtering, or query behavior.

A snapshot summary may report a retained-record count if that count is part of the snapshot. It must not claim that the records are durable.

### 12.2 EventAuditSink

The audit sink records security- and operation-relevant actions through its own contract. A formatted summary is neither tamper-evident nor durable merely because it contains counters.

Do not call the audit sink from a formatter. Formatting must not create audit side effects.

### 12.3 Tracing

Trace and span identifiers belong to tracing context. The compact summary should not disclose raw trace identifiers by default. A higher-level authorized diagnostic adapter may correlate traces using an explicit, privacy-reviewed interface.

### 12.4 Logging

The formatter returns a value. The host chooses the log level, destination, retention, rotation, redaction, and whether to emit it.

The formatter must not:
- print to stdout or stderr;
- use a global logger;
- write files;
- send telemetry;
- configure a logging backend.

This separation allows applications to use the same diagnostic value in a local UI, test assertion, support report, or structured logging adapter.

## 13. Public compatibility and versioning

The header is part of the installed public Events include tree. Its API should be conservative.

- Preserve the established \`Describe(const EventBusSnapshot&)\` source contract unless a deliberate compatibility migration is approved.
- Do not expose private implementation types in public signatures.
- Prefer additive overloads over changing existing return types.
- Keep formatting options value-based and small.
- Do not make downstream consumers depend on enum ordinals or undocumented whitespace.
- Treat exact output text as a compatibility surface only if the project explicitly declares it stable for machine parsing.
- If machine consumption becomes a requirement, define a separate versioned structured diagnostic schema rather than turning a human-readable string into an accidental protocol.
- Update this document and the relevant public-header tests whenever the API or output semantics change.

The library's public versioning policy remains authoritative. This document does not independently grant permission for a breaking API change.

## 14. Integration examples

The following examples describe the intended usage pattern. They are illustrative contract examples; exact available methods must be checked against the public EventBus and snapshot declarations.

### 14.1 Capture first, format second

\`\`\`cpp
#include <GPlatform/Events/EventBus.hpp>
#include <GPlatform/Events/EventDiagnostics.hpp>

GPlatform::Events::EventBus bus;

// Capture a value observation from the bus.
const auto snapshot = bus.Snapshot();

// Format the value without retaining or mutating the bus.
const std::string summary = GPlatform::Events::Describe(snapshot);
\`\`\`

The snapshot operation belongs to the EventBus. The formatter receives only the resulting value.

### 14.2 Send the text to a host-owned logger

\`\`\`cpp
const auto snapshot = bus.Snapshot();
hostLogger.Info(GPlatform::Events::Describe(snapshot));
\`\`\`

The host owns logger selection, destination, access policy, and retention.

### 14.3 Use the formatter in a test

\`\`\`cpp
const auto snapshot = bus.Snapshot();
const auto description = GPlatform::Events::Describe(snapshot);

assert(!description.empty());
assert(description.find("state=") != std::string::npos);
\`\`\`

Tests should primarily assert semantic fields through the snapshot value. Exact string assertions should be limited to the stable formatting contract, such as symbolic lifecycle names and required labels.

## 15. Required verification strategy

The public header needs focused tests. Passing unrelated EventBus tests does not prove that the formatter's include, privacy, or output contract is correct.

### 15.1 Header self-containment

- Compile a translation unit that includes only \`EventDiagnostics.hpp\`.
- Compile with the project's C++20 baseline.
- Compile with supported GCC, Clang, and MSVC configurations.
- Verify no private \`detail/\` include is required by downstream callers.
- Verify the installed include tree exposes the header correctly.

### 15.2 Functional formatting tests

Test:
- every declared lifecycle state;
- unknown/future enum values where constructible in a test;
- zero and nonzero counters;
- large 64-bit counter values;
- zero and nonzero queue depth;
- queue capacity and high-water observations;
- independent queue depth and pending-task values;
- healthy and unhealthy storage/transport indicators;
- retry worker running and stopped states;
- no subscriptions and multiple subscriptions;
- empty and populated latency histograms;
- deterministic field ordering;
- repeated calls with equivalent snapshots.

### 15.3 Privacy tests

- Verify that payload content is never rendered.
- Verify that credentials and secret-like data cannot enter output.
- Verify that confidential and restricted identifiers are not exposed if richer diagnostic inputs are ever accepted.
- Verify that raw trace/span identifiers are not emitted by default.
- Verify that arbitrary error strings cannot cause unbounded output.
- Verify that classification redaction occurs before presentation.

### 15.4 Concurrency and safety tests

- Call the formatter concurrently using independent immutable snapshots.
- Verify there is no shared mutable formatter state.
- Run ThreadSanitizer where supported.
- Verify formatting does not change any input field.
- Verify formatting does not access or block the EventBus runtime.
- Verify unknown enum values cannot cause out-of-bounds lookup.

### 15.5 Performance tests

Benchmark the compact formatter with representative snapshots:
- empty/idle bus;
- busy queue;
- high counter values;
- populated histograms;
- maximum supported fixed diagnostic field set.

Record allocation count, output bytes, and latency on the target toolchains. Do not introduce a hard real-time claim without a reproducible benchmark and an explicit allocation contract.

### 15.6 Build and package tests

- Build the owning EventBus target.
- Build the focused diagnostic tests.
- Verify installation includes \`EventDiagnostics.hpp\`.
- Verify a downstream consumer can include and link the public Events package.
- Verify no optional test, benchmark, fuzzing, or sanitizer dependency leaks into the production public interface.

## 16. Acceptance criteria

The final implementation is acceptable when all of the following hold:

1. The header is independently includable under C++20.
2. The public API formats an immutable \`EventBusSnapshot\` without requiring a live bus.
3. Lifecycle states are rendered symbolically, not as implementation-dependent integers.
4. Counters, gauges, queue values, and latency observations retain their correct meanings.
5. Units are explicit and numeric conversions are safe.
6. Output ordering is deterministic and output size is bounded.
7. The formatter performs no I/O, logging, persistence, network, or runtime mutation.
8. The formatter has no mutable global state and is safe for concurrent independent calls.
9. No payload, credentials, secrets, or restricted identifiers are exposed.
10. Health indicators are presented separately without inventing an unsupported global health verdict.
11. The API remains compatible with the declared public Events versioning policy.
12. Focused functional, privacy, concurrency, header-isolation, and package tests pass.
13. Documentation accurately distinguishes intended contract from implemented behavior.

## 17. Explicit anti-goals

The final file must not evolve into:

- a general-purpose observability framework;
- a replacement for EventMetrics;
- a replacement for EventHistory;
- a durable audit or event journal;
- a tracing exporter;
- a logging facade;
- a health-monitoring daemon;
- a diagnostic command bus;
- a source of business-level conclusions;
- a public window into private EventBus implementation objects.

Keep the contract small: capture a snapshot elsewhere, render it faithfully here, and let the owning host decide what to do with the result.

## 18. Maintenance rule

Whenever \`EventBusSnapshot\`, \`EventMetricsSnapshot\`, \`EventQueueMetricsSnapshot\`, lifecycle enums, or the \`Describe\` API changes, maintainers must review this document and its focused tests in the same change.

A documentation update must not claim that a capability exists solely because it is desirable. Implementation, tests, and public contract must converge before a feature is described as available.

---

**Final design principle:** EventDiagnostics should make the EventBus easier to understand without becoming another EventBus subsystem. It is a read-only lens over an already captured, privacy-reviewed observation.
