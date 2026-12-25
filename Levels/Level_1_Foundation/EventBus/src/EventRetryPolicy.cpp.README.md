# EventRetryPolicy.cpp — Retry Policy Execution Contract

> **Document status:** Target-state engineering specification.
>
> This document defines what `src/EventRetryPolicy.cpp` must guarantee as the implementation of the public `EventRetryPolicy` contract. It is not a line-by-line description of the current source and does not treat existing implementation shortcuts or omissions as normative behavior. The public API remains declared by `include/GPlatform/Events/EventRetryPolicy.hpp`; this file owns only the implementation of validation and deterministic retry-delay calculation.

## 1. Purpose and architectural position

`EventRetryPolicy.cpp` implements the pure calculation layer used by retry-capable EventBus workflows. Given a validated policy, a one-based attempt ordinal and, where requested, a stable 64-bit seed, it returns a bounded relative delay.

Its responsibility is deliberately narrow:

- Validate the policy's configuration values.
- Calculate an exponential backoff base delay.
- Apply deterministic, bounded jitter when requested.
- Return a safe duration without throwing, reading clocks, mutating shared state or performing I/O.

It does **not** decide whether an error is retryable, execute a callback, schedule a task, persist retry metadata, acknowledge an event, communicate with a peer, or decide what happens after the attempt budget is exhausted.

The implementation belongs to **Level 1 Foundation / EventBus**. Higher-level systems may consume the policy through EventBus contracts, but the policy must not depend on those systems.

## 2. Public contract and source of truth

The public declaration is:

```cpp
namespace GPlatform::Events {

struct EventRetryPolicy {
    std::uint32_t maxAttempts = 3;
    std::chrono::milliseconds initialDelay{10};
    std::chrono::milliseconds maxDelay{1000};
    double multiplier = 2.0;
    double jitterRatio = 0.2;

    bool Valid() const noexcept;

    std::chrono::milliseconds DelayFor(
        std::uint32_t attempt) const noexcept;

    std::chrono::milliseconds DelayFor(
        std::uint32_t attempt,
        std::uint64_t seed) const noexcept;

    std::chrono::milliseconds DelayForJittered(
        std::uint32_t attempt,
        std::uint64_t seed) const noexcept;
};

}
```

The source must implement every declared member exactly once, in namespace `GPlatform::Events`, with signatures and exception guarantees identical to the header. It must not introduce a second public policy type or silently change field defaults.

The header is the public API authority. This source file is the implementation authority for the calculations. The companion header documentation defines the broader consumer contract. If these documents ever disagree, reconcile them with the actual public declaration and an intentional, reviewed API change rather than inventing a second interpretation in this source file.

## 3. Ownership boundaries and collaborators

| Concern | Responsible component | Boundary |
|---|---|---|
| Policy values, validation and delay calculation | `EventRetryPolicy` | Pure value calculation; no execution or persistence |
| In-memory delayed callback execution | `EventRetryScheduler` | Owns task IDs, deadlines, cancellation, worker and shutdown |
| Delivery attempt execution | `EventDeliveryExecutor` and its owning workflow | Owns attempt progression and delivery outcomes |
| Durable pending-event state | `EventOutbox` | Owns persisted attempt count, timestamps and last error |
| Durable distributed retry loop | `DistributedOutboxRetryWorker` | Coordinates policy, Outbox, sender, deadlines and exhaustion |
| Terminal failure and quarantine | Configured failure/exhaustion workflow | Owns terminal disposition and its evidence |

The dependency direction is one-way: retry consumers depend on `EventRetryPolicy`. The policy must not include or instantiate the scheduler, Outbox, journal, transport, failure handler, thread, timer, logger, metrics collector or UI component.

This separation prevents a timing calculator from becoming a second owner of delivery state.

## 4. Configuration invariants

`Valid()` must return `true` if and only if all the following conditions hold:

1. `maxAttempts > 0`.
2. `initialDelay.count() >= 0`.
3. `maxDelay >= initialDelay`.
4. `multiplier >= 1.0`.
5. `multiplier` is finite.
6. `jitterRatio` is finite.
7. `0.0 <= jitterRatio <= 1.0`.

NaN and either infinity are invalid floating-point configuration. A finite value below the permitted range is also invalid. Comparisons must not accidentally accept NaN because ordinary ordered comparisons with NaN are false.

The method must be:

- `const` and `noexcept`;
- free of mutation and external side effects;
- deterministic for an unchanged object;
- safe to call before any retry worker or scheduler is started.

Callers that accept configuration from files, projects, plugins, remote peers or user input must validate it at their configuration boundary. They must reject invalid configuration explicitly rather than silently replacing it with defaults.

The delay methods are also `noexcept`. If the policy is invalid, or the attempt ordinal is zero, the safe calculation result is a zero-millisecond duration. Because zero can also be a legitimate configured delay, callers must use `Valid()` to distinguish valid zero-delay configuration from invalid configuration. A zero attempt ordinal is not a valid retry attempt and must never be treated as attempt one.

## 5. Attempt numbering and budget semantics

Attempt ordinals are one-based:

- Attempt 1 has zero multiplications and uses `initialDelay`.
- Attempt 2 applies the multiplier once.
- Attempt 3 applies it twice.
- Each subsequent ordinal applies one additional growth step until the cap is reached.

The policy does not own an attempt counter. It does not increment, persist, reset or enforce `maxAttempts`. The workflow that owns the operation must decide whether its initial invocation counts toward the configured budget and must enforce that interpretation consistently.

For the durable distributed workflow, the persisted Outbox attempt count is authoritative. The worker must calculate the next ordinal from that persisted count and must not independently increment the same attempt in another layer. A policy calculation must never mutate the event or its retry metadata.

`maxAttempts` is not an input to the delay formula. It is a budget consumed by the caller. A delay can be mathematically calculable even when the workflow has no remaining attempts; the caller must not schedule it in that case.

## 6. Exponential backoff

For a valid policy and positive attempt ordinal (n), the unjittered base delay is:

\[
B(n) = \min(D_{max}, D_0 \times M^{n-1})
\]

where:

- (D_0) is `initialDelay`;
- (D_{max}) is `maxDelay`;
- (M) is `multiplier`;
- (n) is the one-based attempt ordinal.

The result must satisfy:

\[
0 \le B(n) \le D_{max}
\]

The calculation must avoid integer overflow and undefined or implementation-dependent floating-point-to-integer conversion. Intermediate arithmetic must have sufficient range, and the value must be bounded before conversion to the integral millisecond representation.

### Required boundary behavior

| Configuration | Required result |
|---|---|
| `initialDelay == 0` | Every base delay is zero |
| `multiplier == 1` | Every base delay equals `initialDelay` |
| `initialDelay == maxDelay` | Every base delay is already capped |
| `maxDelay == initialDelay` | No growth beyond that value |
| Large attempt ordinal | Return the cap once reached; never overflow |
| Attempt ordinal zero | Return the safe failure value, zero |

The implementation should stop doing growth work as soon as the cap is reached. It must also handle zero initial delay and a multiplier of one without iterating once per attempt. Runtime must be bounded independently of an arbitrarily large attempt ordinal; a caller must not be able to force billions of loop iterations by passing a large `uint32_t` value.

The calculation should use a documented rounding rule when converting a fractional intermediate duration to integral milliseconds. The rule must be stable and covered by tests. It must not produce a negative duration or a value above the configured cap.

## 7. Deterministic jitter

Jitter prevents many producers that fail together from synchronizing their retries. The policy receives an explicit seed; it must not use a process-global random generator, hidden mutable state or the current time.

For base delay (B), normalized deterministic value (u \in [0,1]), and jitter ratio (J), calculate:

\[
F = 1 + (2u - 1)J
\]

\[
D = \min(D_{max}, \max(0, B \times F))
\]

The final value must be converted using the same documented rounding rule as the base calculation.

Required properties:

- `jitterRatio == 0` produces the unjittered base delay.
- A zero base delay remains zero.
- The final delay is never negative and never exceeds `maxDelay`.
- `jitterRatio == 1` remains within the defined lower and upper bounds.
- The same policy, seed and attempt ordinal always produce the same result.
- The result is independent of call order, thread scheduling and unrelated process activity.
- Seed values including zero and `UINT64_MAX` are handled without undefined behavior.

The seed/attempt mixing must use well-defined unsigned arithmetic. Unsigned wraparound is permitted where deliberately part of the mixing algorithm; signed overflow is not. The implementation must document the mixing algorithm sufficiently to preserve deterministic behavior across supported builds.

The mixing function is **not cryptographic**. It must not be used to generate keys, nonces, credentials, authorization tokens or any security-sensitive random value. A stable, non-secret event or operation identifier is appropriate when reproducibility across retries and restarts is required.

The seeded overload `DelayFor(attempt, seed)` and `DelayForJittered(attempt, seed)` must have identical semantics. One should delegate to the other so the two public entry points cannot drift.

## 8. Numerical safety and resource bounds

The implementation must treat configuration values and attempt ordinals as inputs that may be adversarially large even when their types are valid.

It must guarantee:

- no signed integer overflow;
- no out-of-range floating-point-to-integer conversion;
- no negative duration;
- no duration greater than `maxDelay`;
- no undefined shifts or invalid bit operations in seed mixing;
- no unbounded work proportional to the attempt ordinal;
- no allocation, blocking operation or external call in the calculation path.

Floating-point checks must explicitly reject non-finite values. Intermediate multiplication must be capped safely. If a calculation reaches or exceeds the maximum, it should saturate at the configured maximum rather than continue growing.

The policy's cap only bounds the relative delay it returns. It does not protect callers from overflow when adding that duration to a clock time point or persisted timestamp. Each caller must check its own deadline/timestamp addition and handle an unrepresentable deadline explicitly. A wrapped timestamp must never turn a distant retry into an immediate retry.

## 9. Time-domain contract

The policy returns a relative `std::chrono::milliseconds` value. It must not:

- read `system_clock` or `steady_clock`;
- return an absolute deadline;
- persist a timestamp;
- assume a wall-clock epoch;
- wait or sleep.

For local scheduling, the caller converts the relative duration into a `steady_clock` deadline. For durable retry state, the owning workflow persists a well-defined wall-clock timestamp under the Outbox contract and reconstructs a fresh monotonic deadline after recovery.

A `steady_clock::time_point` is process-local and must not be serialized as a cross-process or cross-restart timestamp.

## 10. Thread safety, purity and lifetime

The policy is a value type with no owned resources. Its query methods must not mutate fields, cache results in shared mutable state, call callbacks or acquire synchronization primitives.

Concurrent reads are safe when the object is not being mutated concurrently. Concurrent mutation and calculation on the same instance is a caller data race and must be prevented by the owner.

The implementation must not retain references, pointers or views to the policy or its inputs after returning. It must not expose internal helper state through the public API.

Because the methods are `noexcept`, they must not perform operations that can propagate exceptions. The implementation should remain allocation-free so exception safety does not depend on allocation behavior.

## 11. Integration with EventRetryScheduler

`EventRetryPolicy` calculates a delay; `EventRetryScheduler` executes an accepted callback after a relative delay. These are separate responsibilities.

A local retry flow should:

1. Validate the policy before accepting work.
2. Let the delivery owner classify the result and decide whether another attempt is permitted.
3. Calculate the delay using the next one-based attempt ordinal.
4. Submit the callback and delay to `EventRetryScheduler::Schedule`.
5. Treat a zero task ID as scheduling rejection and report it through the owning failure path.
6. Retain the task ID so the owning operation can cancel stale pending work.
7. Re-check operation state inside the callback before performing the retry.

Successful scheduling means only that an in-memory callback was accepted. It does not prove delivery success and does not survive process termination. Cancellation of a pending task is not an event acknowledgement, and cancellation cannot be assumed to stop a callback that has already started.

The scheduler must not reimplement exponential backoff or maintain a competing attempt counter.

## 12. Integration with durable Outbox delivery

For distributed at-least-once delivery, `DistributedOutboxRetryWorker` consumes the policy together with `EventOutbox`.

The durable workflow, not this source file, is responsible for:

1. Recovering pending records and persisted retry metadata.
2. Enforcing the persisted attempt budget.
3. Choosing the next one-based attempt ordinal.
4. Deriving a stable, non-secret seed from the event identity.
5. Combining the policy delay with acknowledgement timeout and polling constraints.
6. Checking timestamp arithmetic before calculating deadlines.
7. Persisting attempt metadata before invoking the sender.
8. Invoking the sender with its cancellation token and monotonic deadline.
9. Recording failures and the next eligible retry time.
10. Retaining an event until the protocol's acknowledgement path confirms delivery.
11. Handling exhausted attempts through an explicit quarantine/exhaustion contract.
12. Reconstructing pending work from durable state after restart.

A successful sender return is not necessarily a remote acknowledgement. A transport can accept bytes while the peer or acknowledgement is lost. The event remains subject to the protocol's acknowledgement, idempotency and duplicate-handling rules.

The policy must not know about Outbox record formats, journal sequence numbers, retry timestamps, acknowledgement state, sender exceptions, peer identity or quarantine outcomes. Those belong to the durable workflow.

## 13. Error and failure semantics

The calculation API returns a duration rather than a rich result type. Therefore:

- Callers must validate the policy separately with `Valid()`.
- Callers must reject attempt ordinal zero.
- A zero result must not be interpreted as proof that the configuration is valid.
- The policy must not decide whether an error is transient or permanent.
- The policy must not swallow or rewrite delivery errors because it never receives them.
- The policy must not claim that a retry was scheduled, executed or delivered.

Permanent failures such as invalid schemas or authorization rejection must not be retried merely because a delay can be calculated. Retryability and idempotency are properties of the owning operation and its error contract.

## 14. Diagnostics and observability

The policy is intentionally silent. It must not log, emit events, increment global counters or create tracing spans.

The caller may record policy metadata when diagnosing a retry decision, but it should avoid logging full event payloads, credentials, tokens or sensitive identifiers. Useful caller-side fields include:

- operation/event correlation identifier in its approved redacted form;
- attempt ordinal and configured maximum attempts;
- selected base delay and final jittered delay;
- policy validity result;
- next deadline and the time domain used;
- retryability decision and bounded error classification.

Metrics for attempts, send failures, storage failures, exhausted events and retry latency belong to the delivery worker or delivery subsystem, not to this calculation file.

## 15. API and compatibility requirements

The following are behavioral public-contract elements:

- Namespace and type name.
- Public field names and default values.
- Validity rules and accepted numeric ranges.
- One-based attempt semantics.
- Delay return type and millisecond unit.
- Zero-result behavior for invalid input.
- Exponential growth and cap semantics.
- Jitter bounds and deterministic seed behavior.
- `noexcept` guarantees.

Changes to rounding, seed mixing, jitter interpretation, attempt numbering, defaults or cap behavior can change retry timing for existing consumers. Treat them as behavioral API changes: document them, add regression tests and review their effect on durable workflows. Do not alter Outbox serialization merely because the timing algorithm changes.

The source must remain compatible with the repository's C++20 target and must not add a third-party dependency for basic arithmetic or deterministic mixing.

## 16. Required test and verification matrix

A focused `EventRetryPolicyTests` target should exercise the public contract directly. Tests must use deterministic inputs and must not depend on sleeping or wall-clock timing.

| Area | Required cases |
|---|---|
| Defaults | Default policy is valid; first base delay is 10 ms; cap is 1000 ms |
| Attempt numbering | Attempt 1, 2 and 3 match the documented sequence |
| Zero ordinal | Attempt zero returns the safe failure duration and is never treated as attempt one |
| Attempt budget | Zero `maxAttempts` is invalid; budget is not confused with the delay ordinal |
| Delay validation | Negative initial delay; negative maximum; maximum below initial |
| Multiplier validation | Values below 1; NaN; positive and negative infinity |
| Jitter validation | Negative; above 1; NaN; positive and negative infinity |
| Growth | Multiplier 1; initial zero; initial equal to maximum; cap reached |
| Large ordinals | Maximum supported ordinal returns safely in bounded work |
| Numerical boundaries | Very large finite multiplier; maximum representable millisecond values |
| Rounding | Fractional intermediate values follow the documented rounding rule |
| Jitter disabled | Ratio zero equals the base delay |
| Jitter bounds | Ratios between zero and one, including exactly one, remain in range |
| Determinism | Same policy/seed/ordinal produces the same value across repeated calls |
| Seed extremes | Seeds zero, one and `UINT64_MAX` are safe |
| Overload equivalence | Seeded `DelayFor` equals `DelayForJittered` |
| Purity | Repeated calculations do not mutate policy fields |
| Concurrency | Concurrent read-only calls produce deterministic results |
| Integration | Consumer enforces budget, persists attempts and recovers durable work independently of the policy |

Integration tests for `DistributedOutboxRetryWorker` must use temporary journals and controlled sender outcomes. They should prove that persisted attempts, acknowledgement deadlines, next-attempt times and exhaustion behavior remain the responsibility of the worker and Outbox. They must not infer durability from a successful in-memory scheduler submission.

Timing-related integration tests should assert state transitions with synchronization bounds, not brittle exact wall-clock instants. The policy's unit tests should remain pure and fast.

## 17. Build and repository integration

- Public declaration: `include/GPlatform/Events/EventRetryPolicy.hpp`.
- Implementation: `src/EventRetryPolicy.cpp`.
- Owning target: `GPlatformLevel1EventBus`.
- Public link aliases include `GPlatform::Events`.
- Language level: C++20.
- The EventBus CMake source list must compile this implementation into the owning library.
- The public Events include tree is installed by the EventBus CMake target.
- A focused policy test, when added, must be registered in `tests/CMakeLists.txt` under the EventBus test options and link against the owning EventBus target.

The implementation must not be built as a separate competing library, copied into a consumer target, or reimplemented by higher levels. The source should compile under the repository's supported compiler warning settings without suppressing diagnostics for this file.

## 18. Non-goals

This file must not grow into any of the following:

- A retry scheduler or timer service.
- A thread pool or worker lifecycle manager.
- A retryable-error classifier.
- A circuit breaker or rate limiter.
- A server-directed `Retry-After` parser.
- A persistence or journal implementation.
- An Outbox or dead-letter manager.
- A distributed consensus or coordination mechanism.
- An acknowledgement tracker.
- A cryptographic random-number generator.
- A metrics, logging or tracing subsystem.
- A policy editor or user-interface configuration layer.

If one of these capabilities is needed, it must be implemented by its owning EventBus component or by the appropriate higher-level owner, while preserving the policy's pure calculation boundary.

## 19. Definition of done

`EventRetryPolicy.cpp` is complete only when:

1. Every public method implements the documented contract.
2. Invalid configuration and zero attempt ordinals have explicit safe behavior.
3. Backoff is bounded, numerically safe and efficient for large ordinals.
4. Jitter is deterministic, bounded and independent of global state.
5. The implementation is pure, allocation-free, thread-safe for concurrent reads and `noexcept`.
6. It does not duplicate scheduling, delivery, persistence or exhaustion ownership.
7. Focused tests cover validation, boundaries, determinism, overflow and concurrency.
8. The EventBus target compiles and links the implementation through its canonical CMake path.
9. Durable retry integration remains owned by the Outbox/worker workflow and is tested there.
10. Public behavior changes are documented and reviewed for compatibility.

**Architectural rule:** this file answers only one question: *given a valid retry policy and a specific attempt, how long should the caller wait before it may try again?* Every decision about whether to retry, what to execute, how to persist it and what to do when retries are exhausted belongs elsewhere.
