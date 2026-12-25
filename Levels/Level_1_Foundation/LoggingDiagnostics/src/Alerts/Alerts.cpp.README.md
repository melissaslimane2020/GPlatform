# Alerts.cpp — Metric Alert Evaluation Engine

## 1. Purpose and normative status

This document defines the intended, production-grade implementation contract for:

`Levels/Level_1_Foundation/LoggingDiagnostics/src/Alerts/Alerts.cpp`

It describes what this translation unit is required to do, the invariants it must preserve, and the evidence required before the alert evaluator can be considered complete. It is a normative design specification, not a claim that every requirement is already implemented in the current source.

The file implements the private behavior behind the public API declared by:

`include/GPlatform/Diagnostics/Alerts/Alerts.hpp`

Its single responsibility is to evaluate registered metric alert rules and produce value-type events when a rule changes state. It is a small in-memory policy engine, not a metric collector, scheduler, notification service, health-check runner, logger, persistence layer, or remediation controller.

The central result is deterministic state-transition evaluation:

- consume one caller-owned `MetricSnapshot`;
- inspect each registered rule against the exact metric key it names;
- update only that rule's private evaluation state;
- return zero or more activation/recovery `AlertEvent` values;
- perform no external side effect.

The implementation must remain compatible with the exported C++20 Diagnostics API and the repository's Level 1 ownership boundaries.

## 2. Architectural ownership

### 2.1 Responsibilities owned by this file

`Alerts.cpp` owns the implementation of:

- rule registration and duplicate detection;
- rule removal and associated state cleanup;
- validation of rule configuration;
- the four supported numeric breach comparisons;
- recovery comparisons and hysteresis;
- per-rule consecutive-breach tracking;
- per-rule activation cooldown accounting;
- inactive/active state transitions;
- construction of transition event values;
- atomic reset of runtime state;
- synchronization of all mutable engine state.

Each rule is independent. One rule's counter, active state, cooldown, removal, or reset must not change another rule.

### 2.2 Responsibilities explicitly outside this file

| Concern | Owner | Required boundary |
|---|---|---|
| Metric recording and naming | Metrics / `MetricRegistry` | Alerts consumes a snapshot; it never records or renames metrics. |
| Rolling statistics and aggregation | Aggregation | Alerts evaluates supplied values; it does not create a second aggregation pipeline. |
| Telemetry capture and sampling | Telemetry / Sampling | Alerts does not decide which telemetry is recorded or sampled. |
| Health checks and readiness | Health monitoring | A threshold rule is not automatically a health check or readiness decision. |
| Evaluation cadence and timers | Runtime / JobSystem consumer | A caller invokes `Evaluate`; Alerts creates no worker, timer, or polling loop. |
| Logging and diagnostic context | LoggingDiagnostics | Returned events may be logged by the caller; the evaluator does not call a sink. |
| UI, dashboards, and status presentation | Application/editor integration | Events are values for a consumer; no UI dependency belongs here. |
| Email, webhook, network, or notification delivery | Integration/application layer | No transport or delivery attempt is performed by this file. |
| Persistence and event history | Storage / observability backend | Rules, state, and events are not silently persisted. |
| Automated remediation | Domain-specific owner | Alerts reports a condition and never mutates the monitored subsystem. |

The dependency direction is one-way: Metrics supplies the snapshot contract, Alerts evaluates it, and the caller decides how to consume the returned events. This Level 1 implementation must not depend on higher-level editor, renderer, scene, audio, project, or platform-host systems.

## 3. Public contract implemented

The public API is declared in `Alerts.hpp` and belongs to `GPlatform::Diagnostics`.

| Public symbol | Implementation responsibility |
|---|---|
| `AlertComparison` | Defines strict/inclusive greater-than and less-than operators. |
| `AlertRule` | Supplies the immutable-by-convention configuration for one metric condition. |
| `AlertEvent` | Carries the facts about one completed activation or recovery transition. |
| `AlertEngine::AddRule` | Validates and atomically registers a rule with fresh state. |
| `AlertEngine::RemoveRule` | Removes the rule and its state without synthesizing an event. |
| `AlertEngine::Evaluate` | Evaluates one snapshot and returns only real state transitions. |
| `AlertEngine::Reset` | Resets every rule's runtime state while retaining its definition. |

The source must not create a second public alert type, duplicate the `MetricSnapshot` or `DiagnosticSeverity` definitions, or expose private state through references, pointers, iterators, or mutable views.

## 4. Rule validation and registration

### 4.1 Validation rules

A rule is accepted only when all of the following are true:

1. `id` is non-empty, length-bounded, and valid under the diagnostics naming policy.
2. `metric` is non-empty, length-bounded, and identifies the exact key expected in `MetricSnapshot::values`.
3. `comparison` is one of the four declared `AlertComparison` values.
4. `threshold` and `resolveThreshold` are finite numbers; NaN and either infinity are invalid.
5. `consecutiveBreaches` is greater than zero.
6. `cooldown` is non-negative.
7. `severity` is a declared `DiagnosticSeverity` value suitable for alert reporting; invalid underlying enum values are rejected.
8. The recovery threshold has valid hysteresis ordering for the selected comparison.
9. No rule with the same ID is already registered in this engine.

The maximum accepted identifier lengths must be explicit and consistently enforced at the rule boundary. They must not be silently truncated or normalized. IDs and metric names are case-sensitive unless the authoritative diagnostics naming policy explicitly states otherwise.

### 4.2 Hysteresis ordering

The recovery threshold must be on the non-breached side of the trigger threshold:

| Trigger comparison | Required recovery relationship |
|---|---|
| `Greater` | `resolveThreshold <= threshold` |
| `GreaterOrEqual` | `resolveThreshold <= threshold` |
| `Less` | `resolveThreshold >= threshold` |
| `LessOrEqual` | `resolveThreshold >= threshold` |

This relationship creates a hysteresis band that prevents rapid activation/recovery oscillation around one boundary. The implementation must use the exact comparison semantics; it must not substitute approximate equality or silently repair an invalid pair of thresholds.

### 4.3 Atomic registration

`AddRule` must have an all-or-nothing result:

- On success, the rule exists exactly once and has a fresh inactive state.
- The new state starts with zero accumulated breaches and no previous activation.
- A duplicate ID returns `false`; it must not replace the old definition or reset its state.
- Invalid ordinary input returns `false` without mutating the engine.
- If an allocation failure is allowed to propagate under the library's exception policy, no partially inserted rule or orphan state may remain.

The definition and its state form one logical registration. Their insertion and rollback must be designed as one transaction while holding the engine's synchronization boundary.

## 5. Comparison semantics

### 5.1 Breach predicate

For observed value `v` and trigger threshold `t`:

| Operator | A breach exists exactly when |
|---|---|
| `Greater` | `v > t` |
| `GreaterOrEqual` | `v >= t` |
| `Less` | `v < t` |
| `LessOrEqual` | `v <= t` |

Equality is therefore a breach only for the inclusive operators. An unknown enum value must never be interpreted as a valid operator.

### 5.2 Recovery predicate

For an active rule:

- `Greater` and `GreaterOrEqual` recover when `v <= resolveThreshold`.
- `Less` and `LessOrEqual` recover when `v >= resolveThreshold`.

The recovery predicate is intentionally distinct from the trigger predicate. A value between the trigger and recovery boundaries leaves the alert active. Recovery is not subject to activation cooldown.

### 5.3 Invalid metric observations

A metric sample is usable only when its exact key exists and its value is finite.

- Missing metric: do not change the rule's state or counter and do not emit an event.
- NaN or positive/negative infinity: treat as an invalid sample; do not activate or recover.
- Valid non-breaching sample while inactive: reset the consecutive-breach counter to zero.
- Invalid or absent sample: never convert it to zero, a default value, or an implicit healthy observation.

A missing metric is not evidence that a condition recovered. Staleness and metric-availability policies, if required, belong in a separately specified layer.

## 6. Per-rule state machine

Each registered rule owns an independent state record. Conceptually it contains:

- current active/inactive status;
- the number of consecutive valid trigger breaches while inactive;
- the monotonic instant of the most recent activation, if any.

The expected transitions are:

```text
                         N consecutive valid breaches
       +------------------------------------------------------+
       |                                                      v
  +----------+                                          +----------+
  | INACTIVE |                                          |  ACTIVE  |
  +----------+                                          +----------+
       ^                                                      |
       |                 recovery predicate                   |
       +------------------------------------------------------+

  INACTIVE
    valid breach       -> increment consecutive-breach count
    valid non-breach   -> reset count to zero
    count reached and activation eligible -> ACTIVE event; become ACTIVE
    missing/invalid   -> no state change

  ACTIVE
    recovery predicate -> RESOLVED event; become INACTIVE
    otherwise          -> remain ACTIVE; emit no repeated event
    missing/invalid    -> remain ACTIVE; no state change

  Any state
    RemoveRule -> delete definition and state; emit no synthetic event
    Reset      -> return to the fresh INACTIVE baseline
```

The engine emits at most one event per rule per evaluation call. It emits an event only when the state actually changes. A continuously breached active rule does not produce repeated activation events; a continuously recovered inactive rule does not produce repeated recovery events.

## 7. Consecutive-breach semantics

`consecutiveBreaches` counts consecutive valid evaluation samples satisfying the trigger predicate. It is a sample count, not a duration, rate, or sliding time window.

- Each valid breach increments the inactive rule's counter.
- A valid non-breach resets the counter immediately.
- A missing or non-finite sample neither increments the counter nor acts as a healthy sample.
- The activation transition occurs only when the exact configured count has been reached and cooldown permits activation.
- After activation, the counter returns to its inactive baseline.
- While active, the trigger counter is not used; the recovery predicate controls resolution.

Time-window, rate-of-change, persistence-over-duration, and multi-sample statistical policies must be introduced as explicit policy concepts. They must not be smuggled into the meaning of `consecutiveBreaches`.

## 8. Cooldown and time model

Cooldown limits repeated activation of the same rule. It is not a global throttle and must never suppress a recovery event.

The required semantics are:

1. A rule with no previous activation is eligible for its first activation.
2. After an activation, a later activation is eligible only after that rule's cooldown has elapsed.
3. A condition that breaches while cooldown is active does not make the rule active prematurely.
4. If a valid non-breach occurs before cooldown expires, the consecutive-breach counter resets normally.
5. Recovery of an already-active rule is emitted immediately when its recovery predicate is met, regardless of cooldown.
6. Cooldown is measured from the previous activation, not from the recovery event.
7. Cooldown elapsed time uses a monotonic clock so system-clock adjustments cannot make it expire early or late.
8. Event timestamps use the caller-supplied wall-clock evaluation time.

The wall-clock timestamp in `AlertEvent` is for display and correlation; it is not a reliable monotonic duration source or a total-order guarantee.

The implementation and tests must provide a deterministic clock seam for cooldown behavior. Tests must be able to express the first activation, a blocked reactivation, elapsed cooldown, a breach reset during cooldown, and recovery during cooldown without sleeping for real time. Any internal clock abstraction should remain private unless a deliberate public API evolution is approved.

## 9. Method-level behavior

### 9.1 `AddRule(AlertRule)`

- Validate all rule fields before publishing the rule.
- Reject invalid and duplicate rules without changing existing registrations.
- Create exactly one fresh state record on success.
- Preserve the caller's exact ID and metric identity.
- Do not emit an event during registration.

### 9.2 `RemoveRule(const std::string&)`

- Remove both the rule definition and its associated runtime state.
- Return `true` only when a registered rule existed and was removed.
- Return `false` for an unknown ID.
- Do not affect any other rule.
- Do not emit a synthetic recovery event.
- Re-adding the same ID later must start from a fresh state.

### 9.3 `Evaluate(const MetricSnapshot&, time_point)`

One call evaluates all registered rules against the same caller-owned snapshot and logical wall-clock instant.

For each rule, the implementation must:

1. Find the exact metric key.
2. Skip missing or non-finite observations without changing state.
3. If inactive, update the consecutive-breach counter and check activation eligibility.
4. If active, test the recovery threshold independently of activation cooldown.
5. Construct an event only for a real transition.
6. Include the correct rule ID, metric name, finite observed value, effective threshold, configured severity, resulting active flag, and supplied event timestamp.

The returned vector belongs to the caller. The engine must not retain a reference to the snapshot or to returned storage after the call completes.

### 9.4 `Reset()`

Reset is atomic with respect to other engine operations and preserves rule definitions. For every registered rule it clears active status, consecutive-breach count, and prior activation timing. It emits no event. The next eligible evaluation behaves as if each rule had just been registered.

## 10. Event contract

An `AlertEvent` describes one completed state transition, not a repeated sample or a notification-delivery attempt.

| Event field | Activation event | Recovery event |
|---|---|---|
| `ruleId` | ID of the rule that activated | ID of the rule that recovered |
| `metric` | Exact configured metric key | Exact configured metric key |
| `observed` | Finite value that caused activation | Finite value that satisfied recovery |
| `threshold` | Trigger threshold | Recovery threshold |
| `severity` | Configured rule severity | Configured rule severity |
| `active` | `true` | `false` |
| `timestamp` | Caller-supplied evaluation time | Caller-supplied evaluation time |

Both activation and recovery are first-class events. Recovery is not an error and must not be discarded. Consumers that need durable ordering, deduplication, or delivery guarantees must add their own sequence/identity and delivery policy at the integration boundary.

## 11. Determinism and ordering

Given identical registered rule state, a metric snapshot, and logical evaluation time, the evaluator must produce identical transitions and event values.

- Evaluation must not depend on unordered-container iteration order.
- Returned events must have a documented stable order; ascending `ruleId` is the preferred ordering.
- Each rule produces at most one event in one evaluation call.
- No hidden wall-clock read may override the supplied event timestamp.
- No random sampling, asynchronous delivery, platform-specific branch, or external side effect may alter the result.
- Floating-point observations and thresholds are checked for finiteness before comparison.

Stable event ordering is part of the consumer-facing determinism contract even if internal rule storage remains hash-based.

## 12. Concurrency, synchronization, and lifetime

The engine is a shared in-memory component. Its public operations must be data-race-free:

- `AddRule`, `RemoveRule`, `Evaluate`, and `Reset` synchronize access to both rule definitions and runtime state.
- Each operation observes a coherent engine state; no caller may see a partially registered or partially removed rule.
- One evaluation call must not combine a rule definition from one state with runtime state from another.
- The returned event vector is independent of later engine mutations.
- No iterator, reference, pointer, or mutable view into internal maps escapes the class.
- The engine does not invoke callbacks, logging sinks, notification providers, or other user code while holding its mutex.
- The engine creates no background thread, timer, or polling loop.
- Destruction must not race with member calls; the containing service owns object lifetime.

A straightforward mutex-protected implementation is preferred. Lock-free structures or elaborate snapshot/commit schemes are unjustified without measured contention and a proof that they preserve the same atomic semantics.

## 13. Failure and exception safety

Ordinary invalid rule input must be reported through the documented boolean rejection result, not an exception or silent coercion.

The implementation must preserve invariants under allocation failure according to the library's C++ exception policy. In particular, it must not leave a rule without state, state without a rule, or a partially reset engine.

Evaluation must not invent events when a metric is missing or invalid. It must not convert errors into healthy observations. Any exceptional failure that prevents evaluation must be handled consistently with the owning library's exception policy and must not leave a half-applied state transition.

No I/O, formatting pipeline, filesystem operation, network request, notification, or logging sink call belongs inside the evaluator's critical section.

## 14. Resource, performance, and security expectations

- State is bounded to one compact state record per registered rule.
- The engine retains no unbounded event history; events are returned to the caller.
- Evaluation should scale linearly with the number of rules, with expected constant-time lookup in the supplied metric map.
- Rule IDs and metric names are untrusted configuration input and must be length-bounded.
- Identifiers are data, never paths, format strings, executable expressions, or network destinations.
- Events contain only the metric identity, numeric observation, relevant threshold, severity, state, and timestamp required for diagnosis.
- Events must not embed project content, credentials, personal data, or arbitrary high-cardinality payloads.
- The engine never performs automatic destructive remediation.

Performance claims require measurements with representative rule counts, snapshot sizes, and contention patterns. They must not be inferred from the small size of this source file.

## 15. Integration and build contract

The owning library is `GPlatformDiagnostics`, exposed to consumers as `GPlatform::Diagnostics`. The Level 1 aggregate interface is `GPlatform::Level1::LoggingDiagnostics`. The implementation is compiled exactly once by:

`Levels/Level_1_Foundation/LoggingDiagnostics/CMakeLists.txt`

The public include is:

`#include <GPlatform/Diagnostics/Alerts/Alerts.hpp>`

The implementation must not be compiled directly by consumers or test executables. Tests and external consumers link the exported owning target. The project uses C++20.

Expected data flow:

```text
Metric producers
      |
      v
MetricRegistry / Aggregation
      |
      v
MetricSnapshot
      |
      v
AlertEngine::Evaluate(snapshot, evaluationTime)
      |
      v
AlertEvent values returned to caller
      |
      +----> logging / status UI / notification adapter / persistence
              (all handled outside AlertEngine)
```

The caller chooses when evaluation occurs and how to process returned events. Delivery failure does not roll back an already completed in-memory transition. A consumer requiring durable delivery must own an explicit outbox/retry mechanism.

## 16. Verification and acceptance matrix

The owning LoggingDiagnostics test suite must establish the following behavior. A single activation-and-recovery example is only a smoke check, not sufficient proof.

| Test area | Required evidence |
|---|---|
| Rule validation | Empty and overlong IDs/names, invalid comparison/severity, non-finite thresholds, invalid hysteresis, zero breach count, and negative cooldown are rejected. |
| Registration | New ID succeeds; duplicate ID fails without replacing definition or state. |
| Removal | Existing rule and state disappear; unknown ID is harmless; re-registration starts fresh. |
| Comparisons | All four operators are tested below, equal to, and above threshold. |
| Hysteresis | Active state persists inside the hysteresis band and resolves only at the recovery boundary. |
| Consecutive breaches | Exact required count activates; every valid non-breach resets the count. |
| Missing metric | Missing key causes no activation, recovery, or counter reset. |
| Invalid metric | NaN and both infinities cause no transition. |
| Cooldown | First activation, blocked reactivation, expiry, non-breach during cooldown, and recovery during cooldown use a controllable clock. |
| Event fields | Correct identity, observed value, effective threshold, severity, active flag, and timestamp. |
| Event cardinality | Exactly one event per transition; no repeated active or recovery events. |
| Reset | Definitions remain; all runtime state and activation timing return to baseline; no synthetic events. |
| Rule isolation | Multiple rules with different metrics, counters, severities, and cooldowns remain independent. |
| Ordering | Events are returned in the documented stable order regardless of insertion order. |
| Concurrency | Concurrent registration, removal, evaluation, and reset preserve invariants and complete within bounded time. |
| Repeated lifecycle | Repeated add/evaluate/remove/reset sequences do not reuse stale state. |
| Integration | A real Metrics snapshot can be evaluated and the caller can consume returned events. |
| Packaging | A clean C++20 consumer includes the public header and links the installed Diagnostics target. |

Unit tests belong under the LoggingDiagnostics owner. Deterministic policy cases belong in the unit suite; synchronization/race cases belong in the concurrency suite; sustained-load cases belong in the stress suite; cross-owner data-path cases belong in the integration suite. These classifications follow `Levels/TEST_OWNERSHIP.md`.

Tests must use explicit logical times or a controllable clock seam. Concurrency tests should use barriers/latches and bounded completion timeouts, not arbitrary sleeps. Do not claim a test passed merely because a test source or CMake target exists.

## 17. Recommended consumer pattern

The intended usage is to register policy once, periodically obtain a coherent metric snapshot from the owning Metrics service, evaluate it, and process the returned values after the call:

```cpp
#include <GPlatform/Diagnostics/Alerts/Alerts.hpp>

using namespace GPlatform::Diagnostics;

AlertEngine alerts;

AlertRule frameBudget{
    "frame-budget",
    "frame.ms",
    AlertComparison::Greater,
    16.0,
    14.0,
    2,
    std::chrono::milliseconds{5000},
    DiagnosticSeverity::Warning
};

if (!alerts.AddRule(frameBudget)) {
    // The owning service reports a configuration error.
}

MetricSnapshot snapshot;
// The Metrics owner supplies a coherent snapshot.
const auto events = alerts.Evaluate(
    snapshot,
    std::chrono::system_clock::now());

for (const AlertEvent& event : events) {
    // Handle activation or recovery here, outside AlertEngine.
}
```

This example illustrates the ownership boundary only. The actual threshold, cadence, severity, and delivery behavior are application policy and must be selected by the owning consumer.

## 18. Change discipline

Any future modification to this file must:

1. Preserve one authoritative AlertEngine in Level 1 LoggingDiagnostics.
2. Preserve the public API or document and review any intentional compatibility change.
3. Keep metric collection, aggregation, scheduling, delivery, persistence, UI, and remediation outside this implementation.
4. Preserve per-rule isolation and atomic state transitions.
5. Preserve exact comparison, hysteresis, consecutive-breach, and cooldown semantics.
6. Keep cooldown based on activation time and monotonic elapsed time.
7. Keep event timestamps tied to the supplied wall-clock evaluation time.
8. Keep event ordering deterministic.
9. Update unit, concurrency, integration, and packaging tests according to the changed behavior.
10. Update this document and the public-header contract together when semantics change.
11. Avoid exposing internal state or executing external code while synchronized.
12. Record evidence for builds and tests actually executed; never infer runtime correctness from compilation alone.

## 19. Related files and contracts

- `include/GPlatform/Diagnostics/Alerts/Alerts.hpp` — public rule, event, and engine declarations.
- `include/GPlatform/Diagnostics/Alerts/Alerts.hpp.README.md` — public API contract and broader alert policy specification.
- `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp` — authoritative `DiagnosticSeverity` and `MetricSnapshot` definitions.
- `src/Metrics/Metrics.cpp` — metric registry snapshot production.
- `src/Aggregation/Aggregation.cpp` — rolling aggregation, a separate owner.
- `tests/Unit/ObservabilityTests.cpp` — existing observability test entry point for alert behavior.
- `tests/CMakeLists.txt` — registration of the owning diagnostics test executables.
- `CMakeLists.txt` — compilation of this translation unit into `GPlatformDiagnostics`.
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — cross-level ownership and dependency direction.
- `Levels/TEST_OWNERSHIP.md` — authoritative test classification and placement.

---

**Acceptance principle:** `Alerts.cpp` is fit for production only when it evaluates coherent metric snapshots deterministically, maintains isolated per-rule state under concurrency, emits exactly one value event per actual transition, preserves hysteresis and activation-only cooldown semantics, and remains a side-effect-free policy engine inside the owning Diagnostics library.
