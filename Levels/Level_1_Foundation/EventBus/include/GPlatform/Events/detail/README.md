# EventBus internal ownership

The public include remains `GPlatform/Events/EventBus.hpp`. It exposes the stable
`GPlatform::Events::EventBus` facade and the public result/snapshot types.

The implementation is isolated behind `detail/EventBusCore.hpp`. Internal state
is grouped by ownership rather than being declared directly in the facade:

- `SubscriptionRegistry`: subscription slots, per-consumer budgets and registry lock.
- `DispatchEngine`: queue, worker threads, in-flight counters and drain coordination.
- `DurableDelivery`: durable retry-worker ownership and synchronization.
- `DistributedGateway`: route-policy evaluation used by distributed and local dispatch.
- `LifecycleCoordinator`: the stopping transition and shutdown serialization.

`EventBusCore::State` retains narrow reference aliases for the existing algorithms
while the owning component controls each group. This keeps the existing API and
delivery behavior stable during the internal extraction. New responsibilities
should be added to the owning component rather than expanding the facade.
