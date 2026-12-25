# Alerts.hpp — Metric Alerting Contract

## 1. Purpose and normative status

This document defines the intended, production-grade contract for the public header:

`include/GPlatform/Diagnostics/Alerts/Alerts.hpp`

It is a design and integration specification for the API that this header is expected to publish. It describes the responsibilities, semantics, invariants, lifecycle, concurrency model, failure behavior, and verification requirements that the header and its owning implementation must satisfy. It is not a statement that every requirement described here is already implemented.

The header belongs to **Level 1 — Foundation / LoggingDiagnostics**. Its purpose is to expose a deterministic, thread-safe metric-alert evaluation contract that turns metric snapshots into explicit alert-state transitions. It must remain a small, stable public interface: policy evaluation belongs here; collection, scheduling, transport, persistence, presentation, and remediation belong to their respective owners.

The contract is intended to be understandable and usable by independent consumers without requiring knowledge of private implementation details.

## 2. Architectural ownership and boundaries

### 2.1 What this API owns

The Alerts API owns:

- The public vocabulary for metric comparison operators, alert rules, alert events, and alert-engine state transitions.
- Validation of alert-rule definitions before they enter the engine.
- The mapping from a metric snapshot and a rule to a deterministic breach / recovery decision.
- Per-rule evaluation state, including consecutive-breach tracking and active/inactive state.
- Hysteresis semantics, cooldown policy, and reset/removal behavior.
- Thread-safe registration, removal, evaluation, and reset operations.
- Emission of immutable event values describing actual state transitions.

### 2.2 What this API does not own

The API must not become a second implementation of any neighboring service.

| Concern | Authoritative owner / boundary | Alerts API relationship |
|---|---|---|
| Metric creation and recording | Metrics / MetricRegistry | Consumes an immutable metric snapshot; does not record metrics. |
| Metric aggregation and rolling statistics | Aggregation | Consumes already-produced values; does not calculate a parallel aggregation pipeline. |
| Telemetry event capture | Telemetry | Does not replace telemetry events with alert events. |
| Sampling policy | Sampling / tracing owner | Does not decide which traces or telemetry are sampled. |
| Logging and diagnostic context | LoggingDiagnostics | Produces transition values that a caller may log; does not own the logging pipeline. |
| Health checks and service readiness | Health monitoring contract | Does not redefine service health or readiness. A metric threshold is not automatically a health check. |
| Scheduling and periodic polling | Runtime / JobSystem consumer | Is invoked by an owner-controlled schedule; does not create worker threads or timers. |
| Notification delivery and routing | Application / integration layer | Returns events; does not send email, network messages, UI notifications, or webhooks. |
| Remediation and automatic control | Domain-specific owner | Reports conditions; never mutates the monitored subsystem or executes remediation. |
| Persistence and history | Storage / observability backend | Does not silently persist rules, state, or events. |

The dependency direction is one-way: the alert evaluator consumes the diagnostics metric contract and returns values to its caller. It must not depend on Level 2 or higher product domains, editor UI, renderer, audio, project, or platform-host implementations.

## 3. Public namespace and API surface

The public declarations belong in:

`namespace GPlatform::Diagnostics`

The header should expose a compact set of public types:

- `AlertComparison`: the supported numeric comparison operators.
- `AlertRule`: immutable-by-convention configuration describing one alert.
- `AlertEvent`: a value describing one state transition.
- `AlertEngine`: the owner of registered rules and their evaluation state.

The existing public names are the compatibility anchor for consumers. Any future API evolution should preserve source compatibility where practical, use explicit deprecation when necessary, and avoid introducing parallel aliases or duplicate alert engines.

The header must be self-contained and include the declarations it directly requires. It should not rely on transitive includes from unrelated headers. Public declarations must use the diagnostics export macro consistently so that static and shared-library consumers observe the same API.

## 4. Core data model

### 4.1 AlertComparison

The comparison vocabulary must cover:

- `Greater`: breach when the observed value is strictly greater than the trigger threshold.
- `GreaterOrEqual`: breach when the observed value is greater than or equal to the trigger threshold.
- `Less`: breach when the observed value is strictly less than the trigger threshold.
- `LessOrEqual`: breach when the observed value is less than or equal to the trigger threshold.

The operator is part of the rule's meaning and must not change after registration. An unknown or invalid enum value must be rejected during rule validation rather than silently interpreted as a valid comparison.

### 4.2 AlertRule

An alert rule describes one named condition over one metric series. Its conceptual fields are:

| Field | Meaning and contract |
|---|---|
| `id` | Stable, non-empty identity unique within one engine. It is the key for registration, state, removal, and event correlation. |
| `metric` | Exact metric-series name to read from the supplied snapshot. It must be non-empty and bounded in length. |
| `comparison` | One supported `AlertComparison` operator. |
| `threshold` | Finite trigger boundary used to decide whether a new breach is present. |
| `resolveThreshold` | Finite recovery boundary used while the alert is active. It provides hysteresis and prevents flapping. |
| `consecutiveBreaches` | Number of consecutive valid evaluations that must breach before activation. It must be greater than zero. |
| `cooldown` | Non-negative minimum interval between eligible activation notifications for the same rule. |
| `severity` | Diagnostic severity assigned to both activation and recovery events unless a future version explicitly introduces transition-specific severity. |

Rule identity is case-sensitive unless the owning diagnostics naming policy explicitly defines otherwise. The engine must not silently normalize a caller's metric name or rule ID in a way that makes two distinct registrations collide.

### 4.3 Threshold and hysteresis invariants

The recovery boundary must be on the non-breached side of the trigger boundary:

- For `Greater` and `GreaterOrEqual`, `resolveThreshold` must be less than or equal to `threshold`.
- For `Less` and `LessOrEqual`, `resolveThreshold` must be greater than or equal to `threshold`.

The trigger comparison and recovery comparison are intentionally not identical. For example, a high-latency rule can activate above its trigger boundary and remain active until latency has fallen to its lower recovery boundary. This gap is hysteresis, not an inconsistency.

The exact equality behavior is defined by the selected trigger operator and the recovery rule above; implementations must not substitute approximate floating-point equality.

### 4.4 AlertEvent

An event is an immutable value describing a completed transition, not a continuously repeated report of the current metric value.

Every event must identify:

- The rule ID and metric name.
- The observed finite metric value that caused the transition.
- The effective boundary associated with that transition (trigger boundary on activation, recovery boundary on resolution).
- The configured diagnostic severity.
- Whether the resulting state is active.
- A wall-clock timestamp suitable for display and correlation.

The event's timestamp represents the evaluation transition, not the time at which a downstream notification is eventually delivered. Consumers that need durable ordering should assign their own sequence or ingestion identity at the delivery boundary; wall-clock timestamps alone are not a total-order guarantee.

Activation and resolution are both meaningful events. A resolution event is not an error and must not be discarded merely because it indicates recovery.

## 5. AlertEngine responsibilities and operations

### 5.1 AddRule

Registration must be atomic from the caller's perspective.

- Reject an empty rule ID or metric name.
- Reject non-finite thresholds.
- Reject invalid comparison or severity values.
- Reject zero consecutive-breach count.
- Reject negative cooldown.
- Reject invalid trigger/recovery boundary ordering.
- Reject duplicate rule IDs without replacing the existing rule or its state.
- On success, create a fresh inactive state with no accumulated breaches and no previous activation timestamp.
- Do not leave a partially registered rule if validation or allocation fails.

A failed registration must not mutate an existing rule. The return contract must distinguish success from failure; if the public API continues to use `bool`, false means that the rule was not registered and the caller should treat the supplied rule as rejected.

### 5.2 RemoveRule

Removal must be idempotent in effect and unambiguous in result:

- Remove both the rule definition and its associated runtime state.
- Never emit a synthetic recovery event merely because a rule was removed.
- A later registration using the same ID starts with a fresh state.
- Return whether a rule with that ID existed and was removed.
- Unknown IDs must not affect any other rule.

### 5.3 Evaluate

Evaluation consumes one immutable metric snapshot and evaluates all registered rules against that same snapshot.

For each rule:

1. Look up the exact metric name.
2. If the metric is absent, do not invent a value and do not emit an event.
3. If the metric is NaN or infinite, treat that sample as invalid; do not activate or resolve the rule from it.
4. If the rule is inactive, evaluate the trigger comparison and update its consecutive-breach counter.
5. A non-breaching valid sample resets the consecutive-breach counter to zero.
6. Activate only when the required number of consecutive valid breaches has been reached and the cooldown policy permits activation.
7. If the rule is active, evaluate the recovery boundary and resolve only when the configured recovery condition is satisfied.
8. Emit exactly one event for each actual inactive-to-active or active-to-inactive transition.
9. Do not emit repeated active events on every evaluation while the condition remains breached.
10. Do not emit repeated recovery events after the rule has already become inactive.

A missing or invalid metric is not equivalent to a healthy metric. It must not silently clear an active alert. A separate stale-data or metric-availability policy may be layered above this API in a future extension, but it must be explicit rather than inferred from absence.

### 5.4 Consecutive-breach semantics

The counter represents consecutive valid evaluation samples that satisfy the trigger condition. It is not a time window and must not be described as such.

- A valid non-breach resets the counter.
- A missing or non-finite sample does not count as a breach.
- The activation event is generated once when the configured count is satisfied.
- After activation, the counter returns to its inactive-state baseline.
- While active, recovery is governed by the recovery boundary, not by the trigger counter.

If time-window or rate-based policies are required, they should be introduced as explicit policy types rather than changing the meaning of `consecutiveBreaches`.

### 5.5 Cooldown semantics

Cooldown controls repeated activation after a previous activation. It must not suppress a recovery transition.

- Cooldown is measured per rule, not globally across all rules.
- The first activation is eligible when no previous activation exists.
- A rule remains inactive while a cooldown prevents activation; it must not be marked active merely because the threshold was crossed.
- If the condition ceases to breach before cooldown expires, the consecutive-breach counter resets normally.
- Resolution of an active rule is always emitted when the recovery condition is met, regardless of cooldown.
- Cooldown must use monotonic elapsed-time semantics internally so wall-clock adjustments cannot cause early or delayed reactivation.
- The event timestamp remains a wall-clock timestamp for consumers.

For deterministic tests, time must be injectable or otherwise controllable. Tests must not depend on sleeping for real cooldown intervals.

### 5.6 Reset

Reset clears runtime evaluation state while preserving registered rule definitions.

After reset:

- Every registered rule is inactive.
- Consecutive-breach counters are zero.
- Previous activation timestamps are cleared.
- The next eligible evaluation behaves like a newly registered rule.
- No synthetic events are returned or delivered.

Reset must be atomic with respect to concurrent evaluation and registration.

## 6. State machine

Each registered rule has an independent state machine.

```text
                 N consecutive valid breaches
       +-----------------------------------------------+
       |                                               v
  +----------+                                    +----------+
  | INACTIVE |                                    |  ACTIVE  |
  +----------+                                    +----------+
       ^                                               |
       |              recovery condition               |
       +-----------------------------------------------+

  INACTIVE:
    - valid non-breach -> breach counter = 0
    - valid breach     -> breach counter += 1
    - threshold count reached and cooldown eligible -> emit ACTIVE event

  ACTIVE:
    - recovery condition met -> emit RESOLVED event; become INACTIVE
    - otherwise              -> remain ACTIVE; emit no repeated event

  Any state:
    - missing/invalid metric -> no transition
    - RemoveRule             -> delete rule and state without synthetic event
    - Reset                  -> return to INACTIVE baseline
```

The state machine is per rule. One rule's activation, recovery, missing metric, or cooldown must never mutate another rule's state.

## 7. Concurrency, synchronization, and reentrancy

The engine is a shared service and must define thread-safety as part of its public contract.

- Concurrent calls to `AddRule`, `RemoveRule`, `Evaluate`, and `Reset` must be data-race-free.
- Rule definitions and state transitions must be observed atomically.
- A single evaluation call must not observe half of a rule replacement or removal.
- The returned event vector is owned by the caller and remains valid independently of subsequent engine operations.
- The engine must not expose references, pointers, iterators, or mutable views into its internal maps or state.
- No user callback, notification delivery, logging sink, or external code may execute while the engine's internal mutex is held.
- The engine must not create background threads, timers, or hidden polling loops.
- Reentrant calls from an external callback are avoided by keeping callbacks outside the engine entirely.
- Destruction must not race with active member calls; the owning service is responsible for object lifetime.

A simple mutex-protected implementation is acceptable for this bounded policy engine. Lock-free complexity is not justified unless measured contention demonstrates a real need. If evaluation later becomes expensive, the implementation may snapshot rule definitions and commit state transitions under a carefully documented synchronization strategy, but it must preserve the atomic semantics above.

## 8. Determinism and ordering

The result of evaluating a given snapshot at a given logical time must be deterministic.

- Rule evaluation must not depend on hash-table iteration order.
- Returned events should have a documented stable order, preferably ascending rule ID.
- The same input and initial state must produce the same transitions.
- A rule may produce at most one transition event per evaluation.
- Floating-point values must be checked for finiteness before comparison.
- No random sampling, hidden clock read, asynchronous delivery, or platform-specific behavior may alter the evaluation result.

The caller-supplied evaluation time should be the authoritative wall-clock instant used for emitted event timestamps. Cooldown elapsed time should be handled separately with monotonic time or an injected clock abstraction.

## 9. Input validation and failure behavior

Validation is part of the public contract, not an optional convenience.

The engine must reject or safely ignore:

- Empty IDs and metric names.
- Overlong identifiers that exceed the documented resource bound.
- Non-finite trigger or recovery thresholds.
- Non-finite observed values.
- Invalid enum values.
- Zero consecutive-breach counts.
- Negative cooldown durations.
- Incorrect hysteresis ordering.
- Duplicate rule IDs.

The engine must not throw for ordinary invalid rule input when its public operation promises a boolean rejection result. Allocation failures may follow the library's documented C++ exception policy, but must not leave partially mutated state.

An absent metric or invalid sample must not be converted to zero, a default threshold, or an implicit healthy reading. The API must not silently clamp thresholds or rewrite rule identity.

## 10. Integration flow

The intended data flow is:

```text
Metric producers
      |
      v
MetricRegistry / aggregation
      |
      v
Immutable MetricSnapshot
      |
      v
AlertEngine::Evaluate(snapshot, evaluationTime)
      |
      +----> returned AlertEvent values
                    |
                    v
          Owning integration / application layer
                    |
          +---------+-----------+
          |         |           |
          v         v           v
        Logs     UI/status   Notification adapter
                  (optional)   (optional)
```

The engine is not responsible for deciding how often it is evaluated. The owning runtime or diagnostics service should choose a cadence appropriate to the metric domain and call `Evaluate` with a coherent snapshot.

Consumers should process returned events after `Evaluate` has returned. They may log them, display them, route them to a notification provider, or persist them under their own contracts. Delivery failure must not roll back the engine's already-completed state transition; consumers that require reliable delivery must implement an explicit outbox or retry policy at their own ownership boundary.

A caller should normally keep one engine per intended diagnostics scope (for example, one process or one isolated runtime session). Sharing one engine across unrelated tenants or projects without state isolation is prohibited.

## 11. Build, packaging, and public-header contract

The header is part of the public Diagnostics package and must remain consumable through the owning target:

- Build target: `GPlatformDiagnostics`
- Public alias: `GPlatform::Diagnostics`
- Level 1 aggregate interface: `GPlatform::Level1::LoggingDiagnostics`
- Language requirement: C++20
- Public include spelling: `#include <GPlatform/Diagnostics/Alerts/Alerts.hpp>`

The implementation belongs to the LoggingDiagnostics owner and is compiled into the owning library exactly once. Consumers and tests must link the exported target rather than compiling the implementation source directly.

The installed package must publish the header and all required public dependencies. A clean external consumer must be able to include the header and link the documented target without relying on repository-local absolute paths or private include directories.

The header should avoid unnecessary heavyweight includes. Its public dependencies should be limited to the diagnostic severity and metric-snapshot contracts it actually needs, plus the standard-library facilities required by its declarations. Any future extraction of shared core types must preserve one authoritative definition and must not create duplicate public types.

## 12. Verification and acceptance matrix

A complete implementation must be tested at the owning LoggingDiagnostics level. Merely compiling the header or observing one activation is insufficient.

| Test area | Required proof |
|---|---|
| Rule validation | Empty/overlong IDs, empty metric, invalid enum, non-finite thresholds, invalid hysteresis, zero breach count, negative cooldown, and invalid severity are rejected. |
| Registration | New IDs succeed; duplicate IDs fail without replacing prior configuration or state. |
| Removal | Existing rule and state are removed; unknown IDs do not affect other rules; re-adding starts fresh. |
| Comparison operators | Strict and inclusive greater/less operators are tested at below, equal, and above boundary values. |
| Consecutive breaches | Activation occurs only after the exact required number; any valid non-breach resets the count. |
| Hysteresis | Active rules remain active between trigger and recovery boundaries and resolve only at the recovery condition. |
| Missing metrics | Missing metric neither activates nor silently resolves an alert. |
| Invalid samples | NaN and positive/negative infinity do not cause state transitions. |
| Cooldown | First activation, blocked reactivation, elapsed cooldown, breach reset during cooldown, and recovery during cooldown are deterministic. |
| Event semantics | One event per transition, correct active flag, correct effective threshold, observed value, severity, and timestamp. |
| Reset | Rules remain registered while all runtime state is reset. |
| Multi-rule isolation | Independent rules do not share counters, cooldowns, or active state. |
| Deterministic ordering | Same snapshot and state produce identical event values and stable event ordering. |
| Concurrency | Concurrent evaluation and rule mutation are race-free and preserve invariants under stress. |
| Repeated lifecycle | Add/evaluate/remove/reset cycles do not leak state or produce stale events. |
| Packaging | A clean external C++20 consumer can include and link the public API through the installed package. |
| Integration | A real MetricRegistry snapshot can be evaluated and returned events can be consumed by the owning diagnostics integration. |

Tests should use explicit timestamps or an injected clock. Concurrency tests should use barriers/latches and bounded completion timeouts rather than arbitrary sleeps. Stress tests should verify state invariants and absence of data races; they should not be silently folded into the ordinary unit suite if repository test ownership classifies them separately.

## 13. Recommended consumer example

The following illustrates the intended consumption pattern. It is an API usage example, not a claim about a specific application's alert policy.

```cpp
#include <GPlatform/Diagnostics/Alerts/Alerts.hpp>
#include <GPlatform/Diagnostics/Core/DiagnosticsApi.hpp>

using namespace GPlatform::Diagnostics;

AlertEngine alerts;

AlertRule frameBudget{
    "frame-budget",
    "frame.ms",
    AlertComparison::Greater,
    16.0,                         // activate above the frame budget
    14.0,                         // resolve only after recovery below this value
    2,                            // require two consecutive valid breaches
    std::chrono::milliseconds{5000},
    DiagnosticSeverity::Warning
};

if (!alerts.AddRule(frameBudget)) {
    // The owning service should report a configuration error.
}

MetricSnapshot snapshot;
snapshot.values.emplace("frame.ms", 20.0);

const auto events = alerts.Evaluate(
    snapshot,
    std::chrono::system_clock::now());

for (const AlertEvent& event : events) {
    // Route the value after Evaluate returns. Do not call external services
    // from inside the engine or while its internal lock is held.
    if (event.active) {
        // Activation handling owned by the caller.
    } else {
        // Recovery handling owned by the caller.
    }
}
```

The consumer is responsible for defining what a frame budget means for its workload, choosing the evaluation cadence, and deciding what to do with returned events. The evaluator must remain policy-focused and side-effect-free outside its own in-memory state.

## 14. Resource and performance expectations

- Rule count and metric-name lengths must be bounded by documented operational limits at the service boundary.
- Evaluation cost should scale linearly with the number of registered rules, with expected constant-time metric lookup for the supplied snapshot.
- No unbounded event history is retained by the engine; events are returned to the caller.
- State is bounded to one compact record per registered rule.
- No I/O, allocation-heavy formatting, network activity, filesystem access, or logging sink execution belongs in the evaluation critical section.
- Snapshot ownership remains with the caller; the engine must not retain references to a snapshot after the call returns.
- Performance claims must be measured with representative rule counts and contention patterns. They must not be inferred from the small size of the header.

## 15. Security, privacy, and operational safety

Metric names and rule IDs may originate from configuration or plugins and must be treated as untrusted input at the service boundary. They must be length-bounded and must not be interpreted as filesystem paths, format strings, executable expressions, or network destinations.

Alert events should contain only the metric identity, numeric observation, rule boundary, severity, state, and timestamp required for diagnosis. They must not embed project content, credentials, personal data, or arbitrary high-cardinality payloads.

Alert evaluation must be fail-safe: invalid or missing telemetry must not fabricate a healthy value, and an alert must not cause automatic destructive remediation. A notification consumer must apply its own authorization, rate limiting, privacy filtering, and delivery policy.

## 16. Evolution rules

Any change to this contract must:

1. Preserve a single authoritative AlertEngine in LoggingDiagnostics.
2. Keep metric ownership in the Metrics subsystem and avoid duplicate registries.
3. Keep alert delivery and remediation outside this header's owner boundary.
4. Define migration behavior for changes to comparison, hysteresis, cooldown, or event semantics.
5. Update the owning unit, concurrency, integration, and packaging tests as appropriate.
6. Update the LoggingDiagnostics system documentation when the subsystem-level contract changes.
7. Preserve the Level 1 dependency direction and public include ownership.
8. Avoid exposing implementation state or adding callbacks that execute under internal synchronization.
9. Document any ABI or source-compatibility impact before changing public types.

## 17. Related contracts

- `Levels/Level_1_Foundation/LoggingDiagnostics/README.md` — subsystem-wide Runtime Diagnostics vision and responsibilities.
- `Levels/Level_1_Foundation/README.md` — Level 1 Foundation ownership and dependency rules.
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — repository-wide domain ownership and dependency direction.
- `Levels/TEST_OWNERSHIP.md` — authoritative placement and classification of tests.
- `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp` — shared diagnostic severity and metric snapshot vocabulary.
- `src/Alerts/Alerts.cpp` — owning implementation unit.
- `tests/Unit/ObservabilityTests.cpp` — existing observability test entry point for alert behavior.

---

**Acceptance principle:** Alerts is complete only when it can evaluate coherent metric snapshots deterministically, maintain isolated per-rule state safely under concurrency, produce exactly-once-per-transition event values, preserve hysteresis and cooldown semantics, and integrate through the owning Diagnostics target without taking ownership of metrics collection, scheduling, notification delivery, or remediation.
