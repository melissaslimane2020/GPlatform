# EventRetryPolicy — Retry Timing and Attempt-Budget Contract

## 1. Purpose

`EventRetryPolicy` is the value-type configuration contract for calculating bounded retry delays in the Level 1 EventBus. It describes **when a caller may try again**, and how many attempts a retrying workflow is permitted to make. It does not perform a retry, execute a callback, persist an event, classify an error, acknowledge a delivery, or own a worker lifecycle.

The policy is intentionally independent of the delivery mechanism. A caller may use its delay calculation with a local scheduler or with a durable delivery workflow, but the caller remains responsible for the mechanism-specific guarantees described below.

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

    std::chrono::milliseconds DelayFor(std::uint32_t attempt) const noexcept;
    std::chrono::milliseconds DelayFor(
        std::uint32_t attempt,
        std::uint64_t seed) const noexcept;
    std::chrono::milliseconds DelayForJittered(
        std::uint32_t attempt,
        std::uint64_t seed) const noexcept;
};

}
```

The header is self-contained and exposes only standard-library types. It is part of the public EventBus interface exported by the `GPlatformLevel1EventBus` target.

## 2. Ownership and responsibility boundaries

The policy belongs to **Level 1 Foundation / EventBus** because retry timing is a foundational event-delivery concern.

| Concern | Owner | Contract |
|---|---|---|
| Retry parameters and delay calculation | `EventRetryPolicy` | Validates configuration and calculates deterministic delay values. |
| Scheduling an in-memory callback | `EventRetryScheduler` | Owns task IDs, due times, cancellation, worker thread and shutdown behavior. |
| Durable pending-event state | `EventOutbox` | Persists event identity, attempt metadata, next-attempt time and last error. |
| Durable distributed send loop | `DistributedOutboxRetryWorker` | Applies the policy to Outbox records, invokes the sender, observes deadlines and records outcomes. |
| Delivery result and failure classification | The delivery workflow / caller | Decides whether an outcome is retryable and whether it is terminal. |
| Exhaustion handling | The configured exhaustion handler / owning workflow | Quarantines, dead-letters, parks or otherwise resolves an exhausted event according to its own contract. |

The policy must not absorb responsibilities from these collaborators. In particular, it must not own an event payload, an Outbox, a thread, a timer, a transport, a persistence path, a callback, or an acknowledgement state.

The dependency direction is one-way: retry consumers may depend on this policy. The policy must not depend on `EventRetryScheduler`, `EventOutbox`, transport implementations, higher architecture levels, or Studio/UI code.

## 3. Configuration fields

| Field | Meaning | Required invariant |
|---|---|---|
| `maxAttempts` | Maximum number of send/invocation attempts permitted by the retrying workflow that interprets this policy. | Greater than zero. |
| `initialDelay` | Base delay for attempt ordinal 1. | Non-negative. |
| `maxDelay` | Upper bound for the calculated delay, including jitter. | Greater than or equal to `initialDelay`. |
| `multiplier` | Exponential growth factor applied between attempt ordinals. | Finite and greater than or equal to 1. |
| `jitterRatio` | Symmetric proportional jitter applied to the capped base delay. | Finite and in the inclusive range [0, 1]. |

Defaults are deliberately conservative and deterministic: three attempts, a 10 ms initial delay, a 1000 ms maximum delay, a 2.0 growth multiplier and a 0.2 jitter ratio. Production callers should select values from their latency budget, remote service limits, retryability rules and shutdown budget rather than assuming that the defaults suit every transport.

A policy is a plain value configuration. It has no hidden clock, random-number generator, mutable counter, global state, I/O or resource ownership.

## 4. Validity contract

`Valid()` must return true if and only if all of the following hold:

1. `maxAttempts > 0`.
2. `initialDelay.count() >= 0`.
3. `maxDelay >= initialDelay`.
4. `multiplier >= 1.0`.
5. `multiplier` is finite.
6. `jitterRatio` is finite.
7. `0.0 <= jitterRatio <= 1.0`.

NaN and positive or negative infinity are invalid for floating-point configuration. A caller must validate a policy before starting a worker or accepting externally supplied configuration. Invalid configuration must be rejected at the owning workflow boundary; it must not silently be replaced by unrelated defaults.

The delay methods are `noexcept`. For an invalid policy, their safe failure value is a zero-millisecond duration. This value is not a substitute for validation: zero can also be a legitimate configured delay. Callers must use `Valid()` to distinguish invalid configuration from a valid zero-delay policy.

## 5. Attempt numbering and budget semantics

Attempt ordinals are **one-based**:

- Attempt 1 uses `initialDelay` as its unjittered base.
- Attempt 2 uses one multiplication by `multiplier`.
- Attempt 3 uses two multiplications.
- Each later ordinal applies one additional multiplication, until the base reaches `maxDelay`.
- The calculated base never exceeds `maxDelay`.

The caller must not pass zero as an attempt ordinal. The policy calculates a delay; it does not maintain or increment an attempt counter.

`maxAttempts` is an attempt-budget setting, not an input to the delay formula. The workflow that owns the attempt counter must enforce the budget and define whether its count includes the initial send. For `DistributedOutboxRetryWorker`, the persisted `retryAttempts` count is incremented by `EventOutbox::RecordAttempt` before each sender invocation managed by that worker. The worker checks the budget before scheduling another invocation. Do not independently increment the same attempt in a caller and in the worker.

The policy does not decide whether a particular failure is retryable. A timeout, transport failure, remote rejection, cancellation, validation error and authorization failure may have different retryability rules. Those rules belong to the operation and its error contract, not to a timing calculator.

## 6. Exponential backoff calculation

For a one-based attempt ordinal (n), define the unjittered base delay:

[
B(n) = minleft(D_{max}, D_0 	imes M^{n-1}ight)
]

where:

- (D_0) is `initialDelay`;
- (D_{max}) is `maxDelay`;
- (M) is `multiplier`;
- (n) is the positive attempt ordinal.

The implementation must use an intermediate representation with sufficient range to avoid integer overflow during multiplication, cap the value before converting it back to milliseconds, and return a duration no greater than `maxDelay`.

When `multiplier == 1.0`, the base delay remains constant. When `initialDelay == 0`, the base delay remains zero for every attempt. When `initialDelay == maxDelay`, the base is already capped. These are valid configurations, not special error states.

`DelayFor(attempt)` returns this base delay without jitter. It is useful when the caller needs a stable exponential schedule with no randomization.

## 7. Deterministic jitter

Jitter spreads retry traffic so that many clients that fail together do not all retry at the same instant. The policy accepts an explicit 64-bit seed instead of consulting a process-global random generator.

For a positive base delay (B), the jitter calculation derives a deterministic normalized value (u) in [0, 1] from the seed and attempt ordinal, then applies:

[
F = 1 + (2u - 1)J
]

[
D = minleft(D_{max}, max(0, B 	imes F)ight)
]

where (J) is `jitterRatio`.

Consequences:

- `jitterRatio == 0` disables jitter and produces the same result as `DelayFor(attempt)`.
- A positive ratio spreads the delay around the base value.
- `jitterRatio == 1` permits a factor from 0 through 2 before the final bounds are applied.
- The final result is never negative and never exceeds `maxDelay`.
- A zero base delay remains zero.
- The same policy, seed and attempt ordinal must produce the same delay, regardless of call order or unrelated activity in the process.

The seed should be derived from stable, non-secret event or operation identity when reproducibility across retries/restarts is required. It should not be a credential, access token, private key or other secret. A stable event identifier is a suitable choice for a durable event workflow, provided the workflow also includes the attempt ordinal in the calculation as the policy does.

The deterministic mixing used to derive jitter is for distribution and reproducibility, **not cryptographic randomness**. It must never be used for authentication, authorization, key generation, nonce generation, security tokens or any security-sensitive purpose.

The two-argument `DelayFor(attempt, seed)` overload is the seeded/jittered calculation and is semantically equivalent to `DelayForJittered(attempt, seed)`. The explicitly named method is preferable where call-site readability matters.

## 8. Relationship to local scheduling

`EventRetryPolicy` does not schedule work. `EventRetryScheduler` is a separate in-memory scheduler that accepts a delay and a callback, returns a `RetryTaskId`, supports cancellation, and exposes a runtime snapshot.

A typical local integration is:

```cpp
using namespace std::chrono_literals;
using namespace GPlatform::Events;

EventRetryPolicy policy;
if (!policy.Valid()) {
    // Reject the owning component's configuration.
}

EventRetryScheduler scheduler;

const std::uint32_t nextAttempt = 1;
const std::uint64_t stableSeed = operationId;
const auto delay = policy.DelayForJittered(nextAttempt, stableSeed);

const RetryTaskId taskId = scheduler.Schedule(delay, [] {
    // Re-evaluate operation state and perform one permitted retry.
});
if (taskId == 0) {
    // Scheduling was rejected; report this to the owning workflow.
}
```

This example illustrates the separation of responsibilities; it is not a durable-delivery recipe. A successful `Schedule` means the callback was accepted by the in-memory scheduler, not that it ran, that an event was delivered, or that the retry survives process termination.

The caller must retain and cancel task IDs when the operation is superseded, acknowledged, expired or shut down. It must also prevent stale callbacks from retrying an operation whose state has changed. A scheduler task is not an event acknowledgement.

## 9. Relationship to durable Outbox delivery

For distributed at-least-once delivery, the retry policy is consumed by `DistributedOutboxRetryWorker` together with `EventOutbox`.

The durable workflow is responsible for the complete state transition:

1. Recover pending Outbox records and their persisted retry metadata.
2. Ignore records whose `nextAttemptAtUnixMs` is still in the future.
3. Check the attempt budget before invoking the sender again.
4. Calculate a delay using the one-based next attempt ordinal and a stable seed.
5. Persist the attempt and acknowledgement deadline before invoking the sender.
6. Invoke the sender with a cancellation token and a steady-clock deadline.
7. On send failure, persist the next retry time and bounded diagnostic error text.
8. On successful transport send, retain the pending record until the delivery protocol's acknowledgement path confirms it.
9. On exhaustion, invoke the configured exhaustion handler; acknowledge/remove the record only if that handler confirms successful quarantine. If exhaustion handling does not confirm success, park the record rather than silently discarding it.
10. On restart, reconstruct the pending work from the Outbox journal instead of relying on an in-memory timer.

The worker uses an acknowledgement timeout independently from the policy's backoff delay. The next eligible send time is not merely the backoff duration after the previous send: the worker also accounts for the acknowledgement deadline. The policy itself has no knowledge of acknowledgements, wall-clock timestamps, transport health, persistence or process restart.

A successful sender return is not equivalent to a remote acknowledgement. A transport may have accepted bytes while the peer or acknowledgement was lost. The event remains subject to the delivery protocol and its idempotency/duplicate-handling contract.

The durable worker's `maxAttempts` must be interpreted together with its persisted attempt count. Operators must understand whether a configuration change increases or decreases the remaining budget for already-persisted events. The policy does not migrate, reset or rewrite persisted attempt metadata. An intentional redrive/reset is an Outbox/workflow operation and must be auditable.

## 10. Time domains, deadlines and overflow

The policy returns a relative `std::chrono::milliseconds` duration. It does not produce an absolute timestamp and must not read the system clock.

For in-process scheduling, convert the duration to a `std::chrono::steady_clock` deadline. A monotonic clock is required for elapsed-time scheduling because wall-clock corrections must not make a task run early or late.

For durable scheduling, persist an explicitly defined timestamp using the owning persistence contract. On recovery, validate persisted values and convert the remaining delay into a fresh monotonic deadline. Do not persist a `steady_clock::time_point` as a cross-process timestamp.

Every caller that adds a delay to a timestamp or deadline must check for overflow before addition. A saturated or unrepresentable due time must be handled explicitly; it must not wrap into an immediate retry. The policy's delay cap does not remove the caller's responsibility to check timestamp arithmetic, acknowledgement-timeout arithmetic or scheduler clock-range limits.

## 11. Thread safety, lifetime and error handling

The policy contains only configuration values and its query methods are `const` and `noexcept`. Concurrent reads are safe when the object is not being mutated concurrently. A caller must not mutate a shared policy while a worker is using it.

The policy does not invoke callbacks and therefore has no callback reentrancy or callback-lifetime contract. Those concerns belong to the scheduler or worker that executes the operation.

Callers must surface, rather than disguise:

- invalid policy configuration;
- a rejected or failed scheduling request;
- exhausted attempt budgets;
- persistence failures while recording attempt state;
- sender exceptions or transport failures;
- acknowledgement timeouts;
- cancellation and shutdown outcomes;
- failed exhaustion/quarantine handling.

A delay value alone is never proof that a retry was scheduled or executed.

## 12. Configuration guidance

Choose retry settings from measured service behavior and the operation's total time budget.

- Keep `maxAttempts` finite and consistent with the operation's idempotency and business semantics.
- Set `initialDelay` high enough to avoid immediate retry storms when the remote service is known to need recovery time.
- Set `maxDelay` to a deliberate ceiling that respects the caller's latency objective.
- Use `multiplier > 1` when progressive backoff is appropriate; use 1 for a fixed interval.
- Use jitter for fleets of independent producers that may fail simultaneously.
- Use zero jitter in deterministic tests.
- Ensure the cumulative retry schedule, acknowledgement timeouts, sender deadlines and shutdown budget fit the operation's actual service-level objective.
- Do not retry permanent failures such as invalid schemas or unauthorized operations merely because the policy can calculate a delay.
- Do not retry non-idempotent side effects unless the operation has a deduplication or reconciliation strategy.

The policy does not provide a maximum elapsed retry duration, a retryable-error predicate, per-destination rate limiting, a circuit breaker, server-directed `Retry-After` handling or a distributed coordination mechanism. If a workflow needs one of these, it must add that behavior at its owning boundary without changing the meaning of this value type.

## 13. Public API compatibility

The following are part of the public contract:

- Namespace: `GPlatform::Events`.
- Type: `EventRetryPolicy`.
- Field names and default values.
- `Valid()` and the three delay-calculation signatures.
- Millisecond return type and `noexcept` behavior.
- The deterministic relationship between a policy, attempt ordinal and seed.

Changes to field types, defaults, validity rules, attempt numbering, jitter range, seed derivation or delay rounding can change retry timing for existing consumers. Treat such changes as behavioral API changes. Preserve source compatibility where possible, document intentional behavior changes and add regression tests. Persisted Outbox records must remain readable independently of policy changes; a policy change must not silently reinterpret the serialized event format.

## 14. Required verification matrix

The policy's focused tests should cover at least:

| Area | Required cases |
|---|---|
| Defaults | Default policy is valid and its first base delay is 10 ms. |
| Validity | Zero attempts, negative delays, maximum below initial, multiplier below 1, NaN/infinite multiplier, and jitter outside [0, 1] are rejected. |
| Boundaries | Zero initial delay, equal initial/maximum delay, multiplier 1, and maximum reached after growth. |
| Exponential sequence | Exact expected base delays for several one-based attempt ordinals. |
| Large ordinals | Delay remains capped without integer overflow or undefined conversion. |
| Jitter bounds | Results remain in [0, maxDelay] for jitter ratios 0, fractional and 1. |
| Determinism | Identical policy/seed/ordinal produces identical output; different ordinals are calculated independently. |
| Seed extremes | Seeds 0, 1 and `UINT64_MAX` are safe and deterministic. |
| Overloads | Seeded `DelayFor` and `DelayForJittered` return identical values. |
| Integration | Durable worker persists attempts and next-attempt time, recovers them after restart, enforces exhaustion and does not lose an event when quarantine fails. |
| Lifecycle | Retry work responds to cancellation, sender deadline and orderly shutdown. |

Integration tests must use temporary journals and deterministic policy values (typically zero jitter) so they do not depend on random timing. Timing tests should use generous synchronization bounds and assert state transitions, not fragile exact wall-clock execution instants.

## 15. Build and test integration

The EventBus CMake target compiles `src/EventRetryPolicy.cpp` into `GPlatformLevel1EventBus`, exports the public `include/` directory and installs the `include/GPlatform/Events` header tree. Consumers should link the owner target rather than copy the header or implementation into another level.

The EventBus test suite is registered through `tests/CMakeLists.txt`. The policy's integration with the durable retry worker is exercised by `DistributedOutboxRetryWorkerTests`; the local scheduler has its own `EventRetrySchedulerTests`. A dedicated policy unit test is the appropriate place for exhaustive validity, formula, boundary and deterministic-jitter assertions.

Typical focused verification after configuring the repository with EventBus tests enabled:

```sh
ctest --test-dir <build-directory> --output-on-failure -R 'GPlatform\\.Events\\.(DistributedOutboxRetryWorkerTests|EventRetrySchedulerTests)'
```

Run the dedicated policy test as well once it is registered. Do not report a test as passed merely because its source exists or because the target appears in CMake. Record the actual compiler, configuration, command and exit status.

## 16. Non-goals

`EventRetryPolicy` is not:

- a retry executor or timer;
- a queue, worker pool or scheduler;
- an event delivery guarantee;
- a transport acknowledgement protocol;
- a durable journal or persistence format;
- an error classifier or exception policy;
- a dead-letter queue or quarantine store;
- a rate limiter, circuit breaker or congestion controller;
- a source of cryptographic randomness;
- a guarantee that a retry will eventually succeed.

Its contract is deliberately narrow: validate retry configuration and calculate a bounded, reproducible delay for a specified attempt ordinal.
