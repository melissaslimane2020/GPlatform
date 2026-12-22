# FoundationHealth

FoundationHealth is the Level 1 operational health registry. It snapshots registrations, executes probes outside the registry lock, enforces per-probe deadlines, propagates cooperative cancellation and creates immutable per-check and aggregate reports.

## Probe contract

Each probe has a stable ID, owning component, criticality and positive timeout (default 2 seconds). The MakeFilesystemHealthCheck factory provides a real directory existence/type and available-capacity probe with a configurable free-space threshold. Existing zero-argument callbacks remain source-compatible for short bounded checks. Long-running probes should use the cancellation-aware callback:

    HealthCheck probe;
    probe.id = "storage.primary";
    probe.component = "Storage";
    probe.critical = true;
    probe.timeout = std::chrono::milliseconds{750};
    probe.runCancellable = [](std::stop_token stop) {
        if (stop.stop_requested())
            return HealthCheckResult{HealthState::Unknown, "cancelled"};
        // Pass stop to cancellable I/O and inspect it during long loops.
        return HealthCheckResult{HealthState::Healthy, "reachable"};
    };
    registry.Register(std::move(probe));

## Deadline and cancellation semantics

- Each probe executes outside the evaluator thread and receives an independent deadline.
- At deadline, evaluation returns a timed-out result and requests cooperative stop.
- Evaluate(stopToken) cancels the active probe and prevents subsequent probes from starting.
- Reports expose timedOut, cancelled, duration, per-check state/message, criticality, aggregate counts, timestamp and registry revision.
- A timeout is Unhealthy for critical probes and Degraded for non-critical probes. Caller cancellation is Unknown; critical Unknown remains fail-closed.
- At most 32 probe workers run concurrently process-wide. Saturation produces a capacity failure instead of unbounded thread creation.
- Portable C++ cannot safely force-terminate arbitrary callbacks. A callback ignoring its stop token may continue after the evaluator returns; its worker state is independently owned and it remains counted against the cap until exit. Production probes must therefore be cancellation-aware, bounded, and must not capture references to short-lived objects.

## Registry consistency and operational scope

Registration/removal are serialized. Evaluation copies a stable registry snapshot and releases the lock before invoking callbacks, so probes may safely register or unregister checks. The report revision identifies the evaluated snapshot.

The registry is an execution and aggregation mechanism, not an automatic OS or fleet monitor. Platform adapters and services must register real probes for process liveness, resource pressure, storage, network peers, dependency readiness and subsystem state. Diagnostics, metrics and tracing remain separate facilities.
