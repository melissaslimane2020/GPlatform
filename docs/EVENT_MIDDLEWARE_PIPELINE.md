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
