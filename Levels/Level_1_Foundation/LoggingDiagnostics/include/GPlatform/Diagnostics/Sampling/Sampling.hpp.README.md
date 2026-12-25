# Sampling.hpp — Trace Sampling Contract and Engineering Specification

## 1. Purpose

`Sampling.hpp` defines the public policy boundary for deciding whether a diagnostic trace should be retained for collection and downstream analysis.

Sampling exists to control the cost of tracing without making the retained dataset arbitrary, misleading, or impossible to correlate. A correct sampler must balance:

- diagnostic coverage and representativeness;
- CPU, memory, bandwidth, and storage budgets;
- consistency across parent/child spans and distributed services;
- predictable behavior under concurrency and process restarts;
- explicit policy configuration and operational explainability;
- privacy, bounded resource use, and safe failure behavior.

The header is a policy interface, not a tracer, span store, telemetry recorder, exporter, transport, or scheduling service. It answers a narrow question: **should this trace be sampled?** It must not create spans, mutate trace context, store events, send data, or decide how sampled data is exported.

This document specifies the desired long-term contract. It is not a statement that every capability described here is already implemented by the current header or source file. The existing API and implementation are described separately below so that intended behavior is not confused with verified behavior.

## 2. Ownership and architectural boundary

The file is located at:

`Levels/Level_1_Foundation/LoggingDiagnostics/include/GPlatform/Diagnostics/Sampling/Sampling.hpp`

Its implementation belongs to:

`Levels/Level_1_Foundation/LoggingDiagnostics/src/Sampling/Sampling.cpp`

The owning build target is `GPlatformDiagnostics`, exported as `GPlatform::Diagnostics`. The Level 1 aggregate interface is `GPlatform::Level1::LoggingDiagnostics`. The subsystem is built as C++20, and the public include spelling is:

```cpp
#include <GPlatform/Diagnostics/Sampling/Sampling.hpp>
```

Sampling is a diagnostics policy capability. It does not acquire ownership of tracing identity or span lifecycle. The Level 1 `TracingProfiling` subsystem owns trace/span context, instrumentation, trace collection, profiling, and trace export. Sampling policy must integrate with those owner-defined contracts without introducing a second `TraceId`, `Span`, `Tracer`, context-propagation format, or trace lifecycle.

The intended direction is:

```text
Tracing / instrumentation owner
        |
        | trace identity + parent sampling context
        v
Sampling policy (this API)
        |
        | keep / do-not-keep decision
        v
Trace/span recording and bounded collection
        |
        v
Aggregation, export, analysis, and presentation
```

The arrows represent data flow, not transfer of ownership. The sampler must not depend on editor UI, application composition, network transport, persistent storage, or higher-level product systems. It must remain usable by any Level 1 or higher-level consumer through the exported diagnostics contract.

## 3. Core concepts and terminology

- **Trace:** a causally related diagnostic operation identified by one trace identity.
- **Span:** one timed operation within a trace. A span normally has a parent span except at the trace root.
- **Root span:** the first span in a trace. Its sampling decision establishes the default decision for descendants.
- **Parent-based decision:** a child inherits the parent's sampled/not-sampled decision rather than independently making a probability decision.
- **Probability sampling:** a deterministic decision derived from a trace identity and a configured probability.
- **Head sampling:** a decision made when the trace or root span begins, before the complete trace outcome is known.
- **Tail sampling:** a later decision made after enough trace data exists to evaluate properties such as final status or total latency. Tail sampling requires buffering and lifecycle ownership outside this header.
- **Sampling rate:** the configured probability that an eligible root trace is selected, expressed in the closed interval `[0, 1]`.
- **Sampling decision:** a stable result associated with the trace identity and policy version. A decision must not vary from span to span within one trace.

A sampled trace should normally retain all of its spans, subject to explicit safety and capacity policies. Independently sampling each child span is not an acceptable default because it creates partial traces and breaks causal interpretation.

## 4. Public interface: intended contract

The public abstraction is `ISampler`. Its decision operation accepts a trace identifier and optional parent context and returns a boolean decision. The interface is deliberately small so that instrumentation does not depend on a concrete policy implementation.

The intended responsibilities of the public types are:

| Type | Responsibility | Required semantic behavior |
|---|---|---|
| `ISampler` | Stable polymorphic sampling decision contract | Const, non-mutating decision operation; no ownership of trace data |
| `AlwaysOnSampler` | Retain every eligible trace | Always returns sampled |
| `AlwaysOffSampler` | Retain no eligible trace | Always returns not sampled |
| `ProbabilitySampler` | Select root traces according to a configured probability | Deterministic decision for a given trace identity and stable policy inputs |
| `ParentBasedSampler` | Preserve the upstream trace decision | Inherit a valid parent's decision; use the configured root policy only when there is no parent |

The interface should remain lightweight, self-contained, and safe to include from public C++20 consumers. Its public declarations should expose only the types required to express the decision. Implementation details such as hash state, random-number machinery, caches, counters, or synchronization primitives should remain private unless a separately reviewed API requirement proves otherwise.

### 4.1 Decision inputs

The trace identifier is an opaque correlation identity supplied by the tracing owner. The sampler must not generate, rewrite, normalize, persist, or expose a replacement identity.

Parent information must distinguish at least:

- no parent exists (root trace/span);
- a parent exists and is sampled;
- a parent exists and is not sampled;
- parent context is invalid, absent, or not trustworthy, if the wider tracing contract can represent those states.

The current boolean pair `parentSampled` and `hasParent` can represent the first three cases but cannot express an invalid or undecidable parent context. If the tracing system later requires that distinction, it should be introduced through a compatible, strongly typed context input rather than by silently changing the meaning of the existing booleans.

### 4.2 Decision output

A boolean result means only whether the trace is eligible for retention under the sampler's policy. It does not mean:

- that the trace was successfully recorded;
- that a span was successfully allocated;
- that a buffer accepted the data;
- that an exporter or remote collector received it;
- that the trace is complete;
- that the trace is safe to export.

Collection and delivery outcomes belong to their respective owners and must have independent observability.

## 5. Sampling policy semantics

### 5.1 Always-on policy

The always-on policy returns `true` for every call, regardless of the identifier or parent flags. It is useful for local development, controlled investigations, deterministic tests, and workloads where complete trace retention is explicitly affordable.

It must not override a higher-level hard-disable, privacy restriction, emergency kill switch, or collection-capacity safety limit. Such controls belong to the collection/runtime boundary and must be visible as a separate decision reason rather than being disguised as a probability result.

### 5.2 Always-off policy

The always-off policy returns `false` for every call. It provides a zero-retention policy for tracing and a predictable way to disable trace collection.

Disabling traces must not implicitly disable independent metrics, logs, health checks, or security auditing. Those signals have separate ownership and retention policies.

### 5.3 Probability policy

A probability sampler applies a configured root sampling probability:

- `0.0` means no root trace is selected.
- `1.0` means every root trace is selected.
- Values strictly between zero and one select a reproducible subset.
- The probability must be finite and within the documented range after validation.
- A missing or empty trace identity must never be treated as a valid random seed. The behavior must be explicit and documented; the safe default for a probabilistic decision is not sampled.
- The decision must be deterministic for the same trace identity and the same stable policy inputs.
- The decision must not depend on call order, thread scheduling, process-local mutable random state, or the number of spans already observed.

A production implementation intended for distributed tracing must use a specified, stable hash/selection algorithm whose behavior is consistent across supported platforms, compiler libraries, process restarts, and service versions. The algorithm and any seed/version inputs must be part of the documented compatibility contract. A platform-library hash whose cross-implementation stability is unspecified is not sufficient evidence of distributed consistency.

The selection mapping must be uniform enough for the intended operational use and must avoid modulo bias. A cryptographic hash is not automatically required for statistical sampling, but untrusted trace identifiers must not be able to create a practical CPU denial of service or intentionally bias a tenant's sampling allocation. If adversarial control is in scope, use a keyed, versioned selection strategy with securely managed key material outside this header.

A sampling probability is a target selection fraction, not a guarantee that exactly that fraction of a small finite population will be retained. Dashboards and documentation must not present it as an exact count ratio for short observation windows.

### 5.4 Parent-based policy

Parent-based sampling is the default policy for preserving trace completeness:

1. If a valid parent exists and is sampled, the child is sampled.
2. If a valid parent exists and is not sampled, the child is not sampled.
3. If no parent exists, the configured root sampler decides.
4. The child must not independently re-run the probability policy when a parent decision is available.
5. A child decision must not mutate or retroactively change the parent's decision.

This inheritance must continue across asynchronous task handoff and distributed process boundaries through the canonical trace-context propagation contract. A thread-local value alone is not sufficient to carry parent decisions through a job queue, callback, coroutine, or remote request.

The parent sampler holds a reference to its root sampler in the current public design. Therefore, the referenced root sampler must outlive the parent-based sampler and every concurrent call made through it. The API must document this borrowed lifetime explicitly. A future ownership change to shared ownership or value ownership would be an API/ABI design change and must be reviewed as such.

## 6. Head sampling versus tail sampling

The current sampler abstraction is a head-sampling decision point: it returns a decision from the trace identity and available parent information at the time it is called.

It must not claim to support tail-based decisions based on information that is not yet available. Retaining slow or failed traces after completion requires a separate bounded trace buffer, a completion/timeout policy, a decision-finalization mechanism, and an explicit memory/backpressure contract. Those responsibilities belong to the tracing collection runtime, not to `ISampler`.

A future tail-sampling system may consume the same policy vocabulary, but it must be a separately owned and tested component. It must define what happens to open spans, late-arriving spans, incomplete traces, process shutdown, and buffer exhaustion.

## 7. Determinism, distributed consistency, and versioning

A trace sampling decision is part of trace identity semantics. If two services independently decide whether to keep spans from the same trace, they must not produce contradictory results merely because they run on different operating systems, standard libraries, compiler versions, or process lifetimes.

The desired contract therefore requires:

- a fixed, documented hash/selection algorithm;
- a stable byte interpretation of the trace identifier;
- explicit treatment of malformed and empty identifiers;
- a documented algorithm version;
- a documented seed/key policy, if applicable;
- stable behavior across supported architectures;
- a compatibility plan when the algorithm changes.

If a new algorithm changes decisions, the rollout must avoid silently mixing incompatible decisions inside a single trace. The tracing propagation contract should carry or otherwise bind the sampling decision/version where needed. Old and new algorithm behavior must be handled through an explicit migration strategy.

Determinism is not the same as security. A deterministic unkeyed hash may be predictable. A keyed strategy may improve resistance to deliberate input selection but introduces key distribution and rotation requirements. These concerns must be evaluated separately.

## 8. Runtime, performance, and concurrency requirements

Sampling is expected to run on instrumentation paths that may execute many times per frame or request. Its cost must therefore be bounded and measurable.

The desired implementation must:

- avoid network, filesystem, logging-sink, exporter, and UI calls;
- avoid unbounded caches and unbounded memory growth;
- avoid retaining caller-owned `string_view` storage after the call;
- avoid mutable global random generators;
- avoid blocking waits and hidden background threads;
- avoid invoking arbitrary callbacks;
- avoid allocations in the common decision path where practical;
- keep policy configuration immutable after construction, or define synchronization for any future mutation API;
- be safe for concurrent calls on the same sampler instance;
- preserve the declared `const` and `noexcept` contract;
- return a decision without modifying the caller's trace context.

Stateless samplers with immutable configuration should be naturally safe for concurrent calls. If a future adaptive or rate-limiting sampler requires mutable state, it must specify atomicity, fairness, contention behavior, reset semantics, and whether decisions are reproducible. Such a sampler should be a separate policy type rather than quietly making the existing probability sampler stateful.

Performance claims must be supported by measurements using realistic trace-ID lengths, call rates, thread counts, and platform builds. The existence of a small implementation is not proof of low overhead.

## 9. Validation and failure behavior

Configuration errors must have explicit, predictable semantics.

The probability constructor should define behavior for:

- values below zero;
- values above one;
- NaN;
- positive and negative infinity;
- signed zero;
- valid endpoint values zero and one;
- finite interior values.

The current implementation normalizes finite values by clamping them to `[0, 1]` and maps non-finite values to `0.0`. That is an observable behavior of the current source, not a substitute for a deliberate configuration-validation contract. A production configuration layer should report invalid input to the caller rather than silently concealing a typo or corrupted setting. If constructor clamping remains for compatibility, it must be documented and tested exactly.

The decision method is declared `noexcept`. Its implementation must honor that contract: it must not allow exceptions from hashing, allocation, callbacks, or other operations to escape. The common decision path should be designed so that it does not require exception-prone dynamic allocation.

Invalid parent context must not be silently reinterpreted as a trusted sampled parent. If the current interface cannot express invalid context, the integration layer must validate it before calling the sampler and apply a documented safe fallback.

## 10. Privacy and security

Trace identifiers are correlation values, not authorization credentials. Sampling must never grant access to trace contents, bypass tenant isolation, or change export permissions.

The sampler must not log raw trace identifiers or place them in error messages. Identifiers may be user-controlled or derived from external request context and must be treated as untrusted input.

Sampling policy must not depend on sensitive user content. Any tenant-aware or workload-aware policy must use explicit, bounded, privacy-reviewed attributes supplied by the owning context layer. It must not parse arbitrary span names or payloads to infer identity or permissions.

If deterministic selection uses a keyed algorithm, secret key material must be managed by the owning configuration/security boundary and must never be embedded in this public header, committed as a literal, or exposed through diagnostics.

## 11. Integration contract

The intended integration sequence is:

1. The tracing owner creates or receives a trace identity and validates any incoming parent context.
2. At the root decision point, the configured sampler selects or rejects the trace.
3. The decision is attached to the canonical trace context and propagated to child spans and downstream services.
4. Instrumentation records spans only when the trace is eligible and the collection runtime permits retention.
5. Collection buffers, limits, exporters, and transport report their own acceptance, loss, and delivery outcomes.
6. Sampling metrics may report attempted decisions, sampled decisions, rejected decisions, invalid identities, and policy version without exposing raw identifiers.

The sampling component must not own the instrumentation call sites or decide the trace lifecycle. It must not turn a rejected trace into a partially recorded trace merely because a child span is locally interesting. If exceptional retention of a child is required, it must be modeled as a separate linked trace or explicit override policy with documented semantics.

## 12. Public API and compatibility guidance

The current public API exposes:

- `ISampler::ShouldSample(std::string_view, bool, bool) const noexcept`;
- `AlwaysOnSampler`;
- `AlwaysOffSampler`;
- `ProbabilitySampler(double)` and `ProbabilitySampler::Probability()`;
- `ParentBasedSampler(const ISampler&)`.

The public interface should preserve the following properties:

- no dependency on implementation-only tracing internals;
- no owning relationship with the trace identifier;
- no hidden global configuration;
- no undocumented mutable state;
- clear parameter names and default values;
- documented lifetime of borrowed references;
- explicit semantics for root versus child decisions;
- source and binary compatibility review before changing exported class layout or virtual interface.

The current boolean API is intentionally minimal but cannot express a reason code, invalid context, policy version, or decision provenance. If observability requires those details, introduce a separate decision value or richer overload through a deliberate compatibility plan. Do not overload the meaning of the boolean return value.

## 13. Usage examples

### 13.1 Always retain or disable traces

```cpp
#include <GPlatform/Diagnostics/Sampling/Sampling.hpp>

using namespace GPlatform::Diagnostics;

AlwaysOnSampler keepEverything;
AlwaysOffSampler keepNothing;

const bool retainA = keepEverything.ShouldSample("trace-001");
const bool retainB = keepNothing.ShouldSample("trace-002");
```

### 13.2 Probability-based root selection

```cpp
#include <GPlatform/Diagnostics/Sampling/Sampling.hpp>

using namespace GPlatform::Diagnostics;

ProbabilitySampler rootPolicy{0.10}; // target: approximately 10% of root traces

const bool retain = rootPolicy.ShouldSample("trace-unique-id");
const double configuredRate = rootPolicy.Probability();
```

The configured rate is not an exact quota. The same identity should receive the same result only to the extent guaranteed by the selected stable algorithm and its versioned inputs. The current implementation's use of `std::hash<std::string_view>` does not establish cross-toolchain or cross-version stability.

### 13.3 Parent-based selection

```cpp
#include <GPlatform/Diagnostics/Sampling/Sampling.hpp>

using namespace GPlatform::Diagnostics;

ProbabilitySampler rootPolicy{0.05};
ParentBasedSampler tracePolicy{rootPolicy};

// Root: no parent, so the root policy decides.
const bool rootSampled =
    tracePolicy.ShouldSample("trace-root", false, false);

// Child: inherit the root decision. Do not independently sample it.
const bool childSampled =
    tracePolicy.ShouldSample("trace-root", rootSampled, true);
```

The `rootPolicy` object must remain alive for the entire lifetime of `tracePolicy`. In real instrumentation, the parent decision should come from validated canonical trace context, not from an unrelated local boolean.

## 14. Testing and acceptance matrix

Tests belong to the owning Level 1 diagnostics/tracing contracts as classified by the repository's test-ownership rules. The existing LoggingDiagnostics observability test exercises the basic sampler types, but it is not a complete verification of the contract below.

| Area | Required verification |
|---|---|
| Always-on | Returns true for empty/non-empty IDs and all parent flag combinations. |
| Always-off | Returns false for empty/non-empty IDs and all parent flag combinations. |
| Probability endpoints | Zero always rejects; one always accepts; endpoint behavior is exact. |
| Probability validation | Negative, greater-than-one, NaN, infinities, signed zero, and finite interior values follow the documented constructor contract. |
| Probability determinism | Repeated calls for one ID return the same result; call order and concurrency do not change it. |
| Distribution | Large representative ID sets approximate the configured probability within a statistically justified tolerance. |
| Stable algorithm | Golden vectors prove identical decisions across supported compilers, standard libraries, operating systems, and algorithm versions. |
| Empty/malformed ID | Explicit safe behavior; no accidental selection from an invalid identity. |
| Parent sampled | A child with a valid sampled parent is retained even when the root policy would reject a new root. |
| Parent not sampled | A child with a valid unsampled parent is rejected even when the root policy would accept a new root. |
| Root behavior | With no parent, the configured root sampler is called and its result is returned. |
| Parent lifetime | Tests and API documentation enforce that the borrowed root sampler outlives the parent-based sampler. |
| Concurrency | Many threads can call one immutable sampler instance without races or inconsistent results. |
| No hidden state | Decisions do not depend on call count, mutable global RNG, or previous unrelated traces. |
| Integration | Root decision is propagated through spans, asynchronous jobs, and supported distributed boundaries. |
| Collection separation | A sampling rejection does not disable metrics/logs and a sampled decision does not imply successful storage/export. |
| Privacy | Raw trace IDs and secrets are not emitted by the sampling component. |
| Packaging | A clean external C++20 consumer can include and link the API through `GPlatform::Diagnostics`. |
| Failure safety | Invalid configuration or context cannot produce an undocumented success-shaped decision. |

Statistical tests must use fixed, documented test vectors or reproducible seeds and tolerances justified by sample size. They must not be flaky tests that expect an exact fraction from a small random-looking set. Cross-platform golden-vector tests are essential if the API promises distributed consistency.

## 15. Build, packaging, and dependency requirements

The public header is part of the `GPlatformDiagnostics` package:

- Owner target: `GPlatformDiagnostics`.
- Public target alias: `GPlatform::Diagnostics`.
- Level 1 aggregate: `GPlatform::Level1::LoggingDiagnostics`.
- Language level: C++20.
- Public include root: `include/`.
- Implementation translation unit: `src/Sampling/Sampling.cpp`.

The header must remain self-contained and installable through the existing diagnostics include-directory installation rule. The implementation must be compiled exactly once by the owning target. Consumers must link the exported target and must not compile `Sampling.cpp` directly.

Any dependency on canonical trace context must follow the owner target and dependency direction. Do not add a second trace identity type or create a reverse dependency from the tracing owner into a higher-level application system. A clean installed-package consumer must be able to include the header without repository-local include paths.

## 16. Current implementation observations (not the target specification)

The following points describe the source currently present in the inspected `main` baseline. They are recorded to prevent this future-oriented specification from being mistaken for a claim that all requirements are already implemented.

- `ISampler` exposes a boolean `ShouldSample` operation with `traceId`, `parentSampled`, and `hasParent`.
- `AlwaysOnSampler` always returns true; `AlwaysOffSampler` always returns false.
- `ProbabilitySampler` stores one `double`; finite inputs are clamped to `[0, 1]`, while non-finite inputs become zero.
- For probabilities strictly between zero and one, an empty trace ID is rejected.
- The current probability decision converts `std::hash<std::string_view>` to a unit interval and compares it with the configured probability. The C++ standard does not provide the cross-implementation/version stability guarantee required for a distributed sampling contract.
- `ParentBasedSampler` stores a non-owning reference to its root sampler. It returns the parent's boolean decision when `hasParent` is true and delegates to the root sampler otherwise.
- The current API does not expose a sampling-decision reason, algorithm version, seed, parent-context validity state, policy mutation, tail-sampling buffer, or collection/delivery result.
- The current `ObservabilityTests.cpp` checks basic always-on/off behavior, repeated-call stability for one probability-sampler input in the same test environment, and parent inheritance. It does not prove cross-platform hash stability, statistical distribution, race freedom, distributed propagation, or production collection integration.

These observations are a baseline, not endorsements of every current design choice. The acceptance matrix defines the stronger evidence required before claiming the full target contract.

## 17. Evolution rules

Any future change to this API or its implementation must:

1. Preserve a single authoritative trace identity and trace-context contract under the tracing owner.
2. Keep sampling policy separate from trace storage, export, transport, and presentation.
3. Preserve parent-based trace completeness unless a deliberate, versioned override policy is introduced.
4. Specify deterministic algorithm behavior before claiming cross-process or cross-platform consistency.
5. Define migration behavior for changes to hash algorithms, seed/key handling, or parent-context semantics.
6. Review ABI impact before changing exported polymorphic classes or class data members.
7. Add tests at the owning subsystem and integration boundary; do not infer integration from header compilation.
8. Keep sampling decisions independent from unrelated logging, metrics, and health collection.
9. Bound CPU and memory use and keep raw identifiers out of logs.
10. Update the LoggingDiagnostics and TracingProfiling system contracts if ownership or integration boundaries change.

## 18. Related files and contracts

- `Levels/Level_1_Foundation/LoggingDiagnostics/README.md` — LoggingDiagnostics ownership, diagnostics signals, and subsystem-wide operating principles.
- `Levels/Level_1_Foundation/TracingProfiling/README.md` — canonical tracing, span, context propagation, profiling, and trace collection responsibilities.
- `Levels/Level_1_Foundation/LoggingDiagnostics/include/GPlatform/Diagnostics/Diagnostics.hpp` — public diagnostics umbrella that currently includes the sampling header.
- `Levels/Level_1_Foundation/LoggingDiagnostics/src/Sampling/Sampling.cpp` — current implementation of the sampler classes.
- `Levels/Level_1_Foundation/LoggingDiagnostics/CMakeLists.txt` — owning library target, C++20 requirement, and public header installation.
- `Levels/Level_1_Foundation/LoggingDiagnostics/tests/Unit/ObservabilityTests.cpp` — current basic sampler assertions.
- `Levels/Level_1_Foundation/TracingProfiling/include/GPlatform/Diagnostics/Telemetry/Telemetry.hpp` — bounded telemetry event recording contract; it is separate from trace sampling.
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — repository domain ownership and dependency direction.
- `Levels/TEST_OWNERSHIP.md` — authoritative test placement and classification.

---

**Acceptance principle:** Sampling is complete only when root decisions are explicit and reproducible, child decisions preserve parent context, distributed participants agree under a versioned algorithm, invalid inputs fail safely, the hot path remains bounded and thread-safe, and collection/export outcomes remain independently observable. A boolean decision alone is not proof that a trace was actually retained or delivered.
