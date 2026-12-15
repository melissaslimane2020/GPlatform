#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/JobSystem.hpp"

#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    void Require(bool value)
    {
        if (!value) throw std::runtime_error("Event middleware pipeline assertion failed.");
    }

    struct DamageEvent { int amount = 0; };
    struct CancelEvent { bool accepted = true; };
    struct SuppressEvent {};
}

int main()
{
    using namespace GPlatform::Core;

    EventBus bus;
    std::vector<int> order;
    int observedDamage = 0;
    (void)bus.Subscribe<DamageEvent>([&](const DamageEvent& event)
    {
        observedDamage = event.amount;
    });

    bus.Middleware().Add<DamageEvent>("normalize", 20,
        [&](DamageEvent& event, EventMiddlewareContext&, const auto& next)
        {
            order.push_back(2);
            event.amount *= 2;
            next();
        });
    bus.Middleware().Add<DamageEvent>("clamp", 10,
        [&](DamageEvent& event, EventMiddlewareContext&, const auto& next)
        {
            order.push_back(1);
            if (event.amount < 0) event.amount = 0;
            next();
        });
    bus.Publish(DamageEvent{7});
    Require((order == std::vector<int>{1, 2}));
    Require(observedDamage == 14);
    Require(bus.Middleware().StageCount<DamageEvent>() == 2);

    // A stage can stop propagation without invoking downstream stages/listeners.
    EventBus cancelled;
    int cancelListenerCalls = 0;
    (void)cancelled.Subscribe<CancelEvent>([&](const CancelEvent&) { ++cancelListenerCalls; });
    cancelled.Middleware().Add<CancelEvent>("authorization", 0,
        [](CancelEvent& event, EventMiddlewareContext& context, const auto& next)
        {
            if (!event.accepted)
            {
                context.cancelled = true;
                context.cancellationReason = "rejected by authorization middleware";
                return;
            }
            next();
        });
    cancelled.Publish(CancelEvent{false});
    cancelled.Publish(CancelEvent{true});
    Require(cancelListenerCalls == 1);
    Require(cancelled.Middleware().Statistics().cancellations == 1);

    // Omitting next() is a deliberate short-circuit even without cancellation.
    EventBus suppressed;
    int suppressedListenerCalls = 0;
    (void)suppressed.Subscribe<SuppressEvent>([&](const SuppressEvent&) { ++suppressedListenerCalls; });
    suppressed.Middleware().Add<SuppressEvent>("stop-chain", 0,
        [](SuppressEvent&, EventMiddlewareContext&, const auto&) {});
    suppressed.Publish(SuppressEvent{});
    Require(suppressedListenerCalls == 0);
    Require(suppressed.Middleware().Statistics().shortCircuits == 1);

    // Continue policy isolates a failed stage and executes the remaining chain.
    EventBus resilient;
    int resilientCalls = 0;
    (void)resilient.Subscribe<DamageEvent>([&](const DamageEvent&) { ++resilientCalls; });
    resilient.Middleware().Add<DamageEvent>("faulty", 0,
        [](DamageEvent&, EventMiddlewareContext&, const auto&) { throw std::runtime_error("stage failure"); });
    resilient.Middleware().Add<DamageEvent>("recovery", 1,
        [](DamageEvent&, EventMiddlewareContext&, const auto& next) { next(); });
    resilient.Publish(DamageEvent{3});
    Require(resilientCalls == 1);
    Require(resilient.Middleware().Statistics().failures == 1);

    // Abort policy prevents later stages and delivery after a middleware failure.
    resilient.Middleware().SetFailurePolicy(EventMiddlewareFailurePolicy::Abort);
    resilient.Publish(DamageEvent{4});
    Require(resilientCalls == 1);

    // Middleware is also applied to asynchronous dispatch on the worker-owned event.
    JobSystem jobs;
    Require(jobs.Start(1));
    EventBus asynchronous;
    int asyncObserved = 0;
    (void)asynchronous.Subscribe<DamageEvent>([&](const DamageEvent& event) { asyncObserved = event.amount; });
    asynchronous.Middleware().Add<DamageEvent>("async-transform", 0,
        [](DamageEvent& event, EventMiddlewareContext&, const auto& next)
        {
            event.amount += 5;
            next();
        });
    asynchronous.PublishAsync(jobs, DamageEvent{10}).get();
    Require(asyncObserved == 15);
    Require(jobs.Shutdown().completed);

    // Route metadata is provided to middleware before routed delivery.
    EventBus routed;
    std::string observedRoute;
    (void)routed.SubscribeRoute<DamageEvent>("combat.damage", "CombatSystem",
        [&](const DamageEvent&) { observedRoute = "delivered"; });
    routed.Middleware().Add<DamageEvent>("route-audit", 0,
        [](DamageEvent&, EventMiddlewareContext& context, const auto& next)
        {
            if (context.route == "combat.damage" && context.targetSystem.empty())
                context.targetSystem = "CombatSystem";
            next();
        });
    Require(routed.PublishRouted("combat.damage", DamageEvent{1}) == 1);
    Require(observedRoute == "delivered");

    // Removal changes future snapshots but does not invalidate current dispatches.
    const auto removable = routed.Middleware().Add<DamageEvent>("removable", 100,
        [](DamageEvent&, EventMiddlewareContext&, const auto& next) { next(); });
    Require(routed.Middleware().Remove<DamageEvent>(removable));
    Require(!routed.Middleware().Remove<DamageEvent>(removable));
    Require(routed.Middleware().StageCount<DamageEvent>() == 1);

    return 0;
}
