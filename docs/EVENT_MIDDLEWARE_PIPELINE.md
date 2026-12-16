# Event Middleware Pipeline

`EventBus` owns a typed `EventMiddlewarePipeline` and runs it for synchronous, asynchronous, and routed publications.

## Registration and execution

Register a stage with `bus.Middleware().Add<Event>(name, order, callback)`. Stages are ordered by ascending `order`; equal-order stages retain registration order. The callback receives a mutable event, an `EventMiddlewareContext`, and a continuation:

```cpp
bus.Middleware().Add<DamageEvent>("normalize", 10,
    [](DamageEvent& event, EventMiddlewareContext& context, const auto& next)
    {
        event.amount = (std::max)(0, event.amount);
        next();
    });
```

Calling `next()` advances exactly once. Not calling it intentionally short-circuits later middleware and listener delivery. A stage can also set `context.cancelled` and `context.cancellationReason` to reject the event. Routed publications populate `context.route` and `context.targetSystem` before the chain runs.

## Validation and failure policy

The EventBus validates the typed schema before middleware and validates the possibly modified event again before filtering and delivery. Middleware therefore cannot silently bypass the registered schema contract.

`EventMiddlewareFailurePolicy::Continue` (default) isolates a failing stage and continues with the next stage. `Abort` cancels the publication when a stage throws. Listener error isolation remains independent and still applies after the middleware chain.

## Lifecycle and diagnostics

- `Remove<Event>(id)` and `RemoveByName<Event>(name)` remove stages from future snapshots.
- `StageCount<Event>()` reports the currently registered stage count.
- `Clear()` removes all registered stages.
- `Statistics()` reports executed stages, failures, cancellations, and short-circuits.
- Each publication takes a stable stage snapshot. Concurrent add/remove operations affect subsequent publications and do not invalidate a chain already running.

The focused test target is `GPlatform.EventMiddlewarePipeline` and is included when `GPLATFORM_BUILD_TESTS=ON`.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
