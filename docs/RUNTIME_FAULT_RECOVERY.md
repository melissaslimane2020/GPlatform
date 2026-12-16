# Runtime Fault Recovery

GPlatform exposes fault reporting and recovery through `EngineRuntime::Faults()`.

## Runtime behavior

- `RuntimeTaskCoordinator` catches task exceptions, forwards the task name and diagnostic message to the configured fault handler, and rethrows the original exception so the frame coordinator can abort the failed batch.
- `RuntimeFaultRecovery::ReportFault` records a timestamped fault, marks the subsystem faulted, and activates safe mode for critical faults.
- `Recover(name, attempts)` must be called by the runtime owner at a safe point (after the task batch has joined), never from a worker-thread fault callback. It stops the failed subsystem and its transitive dependents in reverse dependency order, then restarts the affected set in dependency order.
- A failed stop or exhausted restart attempts leaves affected subsystems isolated and activates safe mode. `IsFaulted`, `IsIsolated`, and `IsSafeMode` expose the resulting state.
- EngineRuntime registers real stop/restart callbacks for `frame-memory` and `job-system`. The job system depends on frame memory, so recovering frame memory quiesces and restarts workers around the arena recreation.
- Fault records are appended to `Logs/runtime-faults.log`. The in-memory history is available through `History()` while the runtime is active.

## Registering another subsystem

Register a subsystem with callbacks that actually stop and recreate its resources. Its name must match the runtime task name if task exceptions should be attributed automatically.

```cpp
runtime.Faults().RegisterSubsystem(
    "physics",
    {"job-system"},
    [&physics] { physics.Stop(); return true; },
    [&physics] { return physics.Start(); }
);
```

After `Tasks().Execute(...)` has returned/raised on the owner thread, inspect the recorded fault and call `Faults().Recover("physics")`. Do not attempt to restart the job system from inside a worker callback.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
