# FoundationHealth

FoundationHealth provides a thread-safe registry for non-destructive operational probes and immutable evaluation snapshots.

## Contract

- Registration validates stable non-empty IDs, component names and callable probes.
- Duplicate IDs are rejected; successful registration/removal increments a monotonic registry revision.
- Evaluation copies the registry under lock and invokes probes after releasing the lock, allowing callbacks to mutate registration safely.
- Standard and non-standard exceptions are converted into unhealthy results.
- Critical checks reporting Unknown fail closed to Unhealthy; an empty registry reports Unknown rather than a misleading Healthy state.
- Reports preserve per-check state, criticality, elapsed duration, message, aggregate counts, evaluation timestamp and registry revision.

## Limits

Probe execution is synchronous and currently has no enforced deadline or cancellation. Callbacks must therefore be bounded and non-blocking. This registry does not claim to monitor OS resources, remote dependencies, process liveness or distributed fleet health automatically; production components must register real probes for those capabilities. Diagnostics HealthMonitor remains available as the lower-level diagnostics API; this module supplies a richer Level 1 health contract rather than replacing logging, metrics or tracing.
