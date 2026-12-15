#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/JobSystem.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
    void Require(bool condition)
    {
        if (!condition) throw std::runtime_error("Asynchronous event dispatch assertion failed.");
    }

    struct ProbeEvent { int value = 0; };
    struct OtherEvent { int value = 0; };
}

int main()
{
    using namespace GPlatform::Core;

    JobSystem jobs;
    Require(jobs.Start(2));

    EventBus events;
    const auto callerThread = std::this_thread::get_id();
    std::thread::id observerThread;
    std::atomic<int> observedValue{0};
    std::atomic<int> laterObserverCalls{0};

    const auto first = events.Subscribe<ProbeEvent>([&](const ProbeEvent& event)
    {
        observerThread = std::this_thread::get_id();
        observedValue.store(event.value, std::memory_order_release);
    });
    (void)events.Subscribe<ProbeEvent>([](const ProbeEvent&)
    {
        throw std::runtime_error("A faulty observer must not abort dispatch.");
    });
    (void)events.Subscribe<ProbeEvent>([&](const ProbeEvent&)
    {
        laterObserverCalls.fetch_add(1, std::memory_order_acq_rel);
    });

    auto dispatched = events.PublishAsync(jobs, ProbeEvent{73});
    dispatched.get();
    Require(observedValue.load(std::memory_order_acquire) == 73);
    Require(observerThread != callerThread);
    Require(laterObserverCalls.load(std::memory_order_acquire) == 1);

    Require(events.Unsubscribe<ProbeEvent>(first));
    auto secondDispatch = events.PublishAsync(jobs, ProbeEvent{91});
    secondDispatch.get();
    Require(observedValue.load(std::memory_order_acquire) == 73);
    Require(laterObserverCalls.load(std::memory_order_acquire) == 2);

    // Real event-type filtering: only the selected event type reaches its observers.
    std::atomic<int> probeCalls{0};
    std::atomic<int> otherCalls{0};
    EventBus filtered;
    (void)filtered.Subscribe<ProbeEvent>([&](const ProbeEvent&) { ++probeCalls; });
    (void)filtered.Subscribe<OtherEvent>([&](const OtherEvent&) { ++otherCalls; });
    filtered.Filters().SetTypeEnabled<OtherEvent>(false);
    filtered.Publish(ProbeEvent{1});
    filtered.Publish(OtherEvent{1});
    Require(probeCalls.load() == 1);
    Require(otherCalls.load() == 0);

    // Conditions are conjunctive, named, removable and fail closed on exceptions.
    Require(filtered.Filters().AddRule<ProbeEvent>("positive-value",
        [](const ProbeEvent& event) { return event.value > 0; }));
    Require(filtered.Filters().AddRule<ProbeEvent>("bounded-value",
        [](const ProbeEvent& event) { return event.value < 10; }));
    Require(!filtered.Filters().AddRule<ProbeEvent>("positive-value",
        [](const ProbeEvent&) { return true; }));
    filtered.Publish(ProbeEvent{0});
    filtered.Publish(ProbeEvent{10});
    filtered.Publish(ProbeEvent{7});
    Require(probeCalls.load() == 2);
    Require(filtered.Filters().AcceptedCount() == 2);
    Require(filtered.Filters().RejectedCount() == 3);

    Require(filtered.Filters().RemoveRule<ProbeEvent>("bounded-value"));
    filtered.Publish(ProbeEvent{10});
    Require(probeCalls.load() == 3);
    Require(!filtered.Filters().RemoveRule<ProbeEvent>("missing-rule"));

    Require(filtered.Filters().AddRule<ProbeEvent>("throwing-condition",
        [](const ProbeEvent&) -> bool { throw std::runtime_error("filter failure"); }));
    filtered.Publish(ProbeEvent{2});
    Require(probeCalls.load() == 3);
    Require(filtered.Filters().RejectedCount() == 4);

    // Global disable applies to every type; re-enable restores normal evaluation.
    filtered.Filters().SetEnabled(false);
    filtered.Publish(ProbeEvent{2});
    filtered.Filters().SetEnabled(true);
    filtered.Filters().ClearRules<ProbeEvent>();
    filtered.Publish(ProbeEvent{2});
    Require(probeCalls.load() == 4);

    // Asynchronous delivery evaluates the same filter on the worker before callbacks.
    std::atomic<int> asyncCalls{0};
    EventBus asyncFiltered;
    (void)asyncFiltered.Subscribe<ProbeEvent>([&](const ProbeEvent&) { ++asyncCalls; });
    Require(asyncFiltered.Filters().AddRule<ProbeEvent>("async-even",
        [](const ProbeEvent& event) { return event.value % 2 == 0; }));
    auto rejected = asyncFiltered.PublishAsync(jobs, ProbeEvent{3});
    auto accepted = asyncFiltered.PublishAsync(jobs, ProbeEvent{4});
    rejected.get();
    accepted.get();
    Require(asyncCalls.load() == 1);
    Require(asyncFiltered.Filters().AcceptedCount() == 1);
    Require(asyncFiltered.Filters().RejectedCount() == 1);

    // Explicit routing: a route can fan out to its registered systems,
    // while strict targeting delivers to only the requested system/listener set.
    EventBus routed;
    std::atomic<int> combatCalls{0};
    std::atomic<int> uiCalls{0};
    std::atomic<int> audioCalls{0};
    const auto combatRoute = routed.SubscribeRoute<ProbeEvent>(
        "game.damage", "CombatSystem",
        [&](const ProbeEvent& event) { if (event.value == 42) ++combatCalls; });
    (void)routed.SubscribeRoute<ProbeEvent>(
        "game.damage", "UISystem",
        [&](const ProbeEvent&) { ++uiCalls; });
    (void)routed.SubscribeRoute<ProbeEvent>(
        "game.damage", "AudioSystem",
        [&](const ProbeEvent&) { ++audioCalls; });
    (void)routed.SubscribeRoute<ProbeEvent>(
        "ui.damage", "UISystem",
        [&](const ProbeEvent&) { uiCalls.fetch_add(10); });

    Require(routed.PublishRouted("game.damage", ProbeEvent{42}) == 3);
    Require(combatCalls.load() == 1 && uiCalls.load() == 1 && audioCalls.load() == 1);
    Require(routed.PublishToTarget("game.damage", "CombatSystem", ProbeEvent{42}) == 1);
    Require(combatCalls.load() == 2 && uiCalls.load() == 1 && audioCalls.load() == 1);
    Require(routed.PublishToSystem("UISystem", ProbeEvent{7}) == 2);
    Require(uiCalls.load() == 12);

    // Route delivery honours the same fail-closed EventFilter as normal dispatch.
    Require(routed.Filters().AddRule<ProbeEvent>("routed-positive",
        [](const ProbeEvent& event) { return event.value > 0; }));
    Require(routed.PublishToTarget("game.damage", "CombatSystem", ProbeEvent{0}) == 0);
    Require(combatCalls.load() == 2);

    // Async route targeting uses the real JobSystem queue and reports completed deliveries.
    auto routedAsync = routed.PublishToTargetAsync(
        jobs, "game.damage", "AudioSystem", ProbeEvent{42}, EventPriority::High);
    Require(routedAsync.get() == 1);
    Require(audioCalls.load() == 2);

    // Unsubscribe prevents a routed callback from firing on subsequent publications.
    Require(routed.UnsubscribeRoute<ProbeEvent>(combatRoute));
    Require(routed.PublishToTarget("game.damage", "CombatSystem", ProbeEvent{42}) == 0);
    Require(combatCalls.load() == 2);
    bool emptyRouteRejected = false;
    try
    {
        (void)routed.SubscribeRoute<ProbeEvent>("", "CombatSystem",
            [](const ProbeEvent&) {});
    }
    catch (const std::invalid_argument&)
    {
        emptyRouteRejected = true;
    }
    Require(emptyRouteRejected);


    // RAII subscription lifecycle: scope exit deactivates listeners immediately,
    // then normal bus maintenance physically removes the inactive registration.
    EventBus lifecycle;
    std::atomic<int> lifecycleCalls{0};
    {
        auto scoped = lifecycle.SubscribeScoped<ProbeEvent>(
            [&](const ProbeEvent&) { ++lifecycleCalls; });
        Require(scoped.IsActive());
        Require(lifecycle.ActiveSubscriptionCount() == 1);
        lifecycle.Publish(ProbeEvent{1});
        Require(lifecycleCalls.load() == 1);

        auto moved = std::move(scoped);
        Require(!scoped.IsActive());
        Require(moved.IsActive());
        lifecycle.Publish(ProbeEvent{2});
        Require(lifecycleCalls.load() == 2);
    }
    Require(lifecycle.ActiveSubscriptionCount() == 0);
    Require(lifecycle.PruneExpiredSubscriptions() == 1);
    lifecycle.Publish(ProbeEvent{3});
    Require(lifecycleCalls.load() == 2);
    Require(lifecycle.PruneExpiredSubscriptions() == 0);

    // Scoped route registrations follow the same lifetime rules and are not
    // delivered after their owner releases the subscription handle.
    {
        auto routeLease = lifecycle.SubscribeRouteScoped<ProbeEvent>(
            "lifecycle.route", "LifecycleSystem",
            [&](const ProbeEvent&) { ++lifecycleCalls; });
        Require(routeLease.IsActive());
        Require(lifecycle.PublishToTarget("lifecycle.route", "LifecycleSystem", ProbeEvent{4}) == 1);
    }
    Require(lifecycle.PruneExpiredSubscriptions() == 1);
    Require(lifecycle.PublishToTarget("lifecycle.route", "LifecycleSystem", ProbeEvent{5}) == 0);
    Require(lifecycle.PruneExpiredSubscriptions() == 0);
    Require(lifecycle.ActiveSubscriptionCount() == 0);

    // Explicit Reset is idempotent and prevents callbacks without waiting for
    // a later prune pass; a token also becomes inactive after the bus is cleared.
    auto resetLease = lifecycle.SubscribeScoped<ProbeEvent>(
        [&](const ProbeEvent&) { ++lifecycleCalls; });
    resetLease.Reset();
    resetLease.Reset();
    Require(!resetLease.IsActive());
    lifecycle.Publish(ProbeEvent{6});
    Require(lifecycle.PruneExpiredSubscriptions() == 1);
    auto clearLease = lifecycle.SubscribeScoped<ProbeEvent>(
        [&](const ProbeEvent&) { ++lifecycleCalls; });
    lifecycle.Clear();
    Require(!clearLease.IsActive());

    const auto shutdown = jobs.Shutdown();
    Require(shutdown.completed);

    // Hold the only worker while events of every priority are queued. This makes
    // the observed execution order deterministic and verifies real queue scheduling.
    JobSystem priorityJobs;
    Require(priorityJobs.Start(1));
    EventBus priorityEvents;
    std::vector<int> executionOrder;
    (void)priorityEvents.Subscribe<ProbeEvent>([&](const ProbeEvent& event)
    {
        executionOrder.push_back(event.value);
    });

    std::promise<void> workerStarted;
    std::promise<void> releaseWorker;
    auto releaseSignal = releaseWorker.get_future().share();
    auto blocker = priorityJobs.Submit([&]
    {
        workerStarted.set_value();
        releaseSignal.wait();
    });
    workerStarted.get_future().wait();

    std::vector<std::future<void>> queued;
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{10}, EventPriority::Low));
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{20}, EventPriority::Critical));
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{30}, EventPriority::Normal));
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{40}, EventPriority::Background));
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{50}, EventPriority::High));

    releaseWorker.set_value();
    blocker.get();
    for (auto& completion : queued) completion.get();

    const std::vector<int> expectedOrder{20, 50, 30, 10, 40};
    Require(executionOrder == expectedOrder);

    bool invalidPriorityRejected = false;
    try
    {
        (void)priorityEvents.PublishAsync(priorityJobs, ProbeEvent{60},
            static_cast<EventPriority>(255));
    }
    catch (const std::invalid_argument&)
    {
        invalidPriorityRejected = true;
    }
    Require(invalidPriorityRejected);

    const auto priorityShutdown = priorityJobs.Shutdown();
    Require(priorityShutdown.completed);

    // EventBus admission is bounded independently of the worker-pool capacity.
    // Hold the worker so both accepted dispatches remain queued deterministically.
    JobSystem boundedJobs;
    Require(boundedJobs.Start(1));
    std::promise<void> boundedWorkerStarted;
    std::promise<void> releaseBoundedWorker;
    auto boundedRelease = releaseBoundedWorker.get_future().share();
    auto boundedBlocker = boundedJobs.Submit([&]
    {
        boundedWorkerStarted.set_value();
        boundedRelease.wait();
    });
    boundedWorkerStarted.get_future().wait();

    EventBus boundedEvents;
    Require(boundedEvents.ConfigureQueue(2, EventQueueOverflowPolicy::RejectNewest));
    std::atomic<int> boundedCalls{0};
    (void)boundedEvents.Subscribe<ProbeEvent>([&](const ProbeEvent&) { ++boundedCalls; });
    auto boundedFirst = boundedEvents.PublishAsync(boundedJobs, ProbeEvent{1});
    auto boundedSecond = boundedEvents.PublishAsync(boundedJobs, ProbeEvent{2});
    bool overflowRejected = false;
    try
    {
        (void)boundedEvents.PublishAsync(boundedJobs, ProbeEvent{3});
    }
    catch (const std::overflow_error&)
    {
        overflowRejected = true;
    }
    Require(overflowRejected);
    auto fullSnapshot = boundedEvents.QueueSnapshot();
    Require(fullSnapshot.pendingEvents == 2);
    Require(fullSnapshot.capacity == 2);
    Require(fullSnapshot.acceptedEvents == 2);
    Require(fullSnapshot.rejectedEvents == 1);
    Require(fullSnapshot.peakPendingEvents == 2);
    Require(fullSnapshot.atCapacity);
    Require(!boundedEvents.ConfigureQueue(1)); // Cannot shrink below in-flight work.

    releaseBoundedWorker.set_value();
    boundedBlocker.get();
    boundedFirst.get();
    boundedSecond.get();
    const auto drainedSnapshot = boundedEvents.QueueSnapshot();
    Require(drainedSnapshot.pendingEvents == 0);
    Require(!drainedSnapshot.atCapacity);
    Require(boundedCalls.load() == 2);
    Require(boundedJobs.Shutdown().completed);

    // BlockProducer applies backpressure to external producers, but never blocks
    // a JobSystem worker (which could deadlock the pool).
    JobSystem blockingJobs;
    Require(blockingJobs.Start(1));
    std::promise<void> blockingWorkerStarted;
    std::promise<void> releaseBlockingWorker;
    auto blockingRelease = releaseBlockingWorker.get_future().share();
    auto blockingTask = blockingJobs.Submit([&]
    {
        blockingWorkerStarted.set_value();
        blockingRelease.wait();
    });
    blockingWorkerStarted.get_future().wait();

    EventBus blockingEvents;
    Require(blockingEvents.ConfigureQueue(1, EventQueueOverflowPolicy::BlockProducer));
    (void)blockingEvents.Subscribe<ProbeEvent>([](const ProbeEvent&) {});
    auto blockingFirst = blockingEvents.PublishAsync(blockingJobs, ProbeEvent{1});
    auto blockedProducer = std::async(std::launch::async, [&]
    {
        return blockingEvents.PublishAsync(blockingJobs, ProbeEvent{2});
    });
    bool producerWasBlocked = false;
    for (int attempt = 0; attempt < 100000; ++attempt)
    {
        if (blockingEvents.QueueSnapshot().blockedProducers == 1)
        {
            producerWasBlocked = true;
            break;
        }
        std::this_thread::yield();
    }
    releaseBlockingWorker.set_value();
    Require(producerWasBlocked);
    blockingTask.get();
    blockingFirst.get();
    auto blockingSecond = blockedProducer.get();
    blockingSecond.get();
    const auto blockingSnapshot = blockingEvents.QueueSnapshot();
    Require(blockingSnapshot.pendingEvents == 0);
    Require(blockingSnapshot.acceptedEvents == 2);
    Require(blockingSnapshot.blockedProducers == 0);
    Require(blockingJobs.Shutdown().completed);

    // Thread-safe dispatch: concurrent publishers may not race the stored
    // callable object. Each listener is invoked serially even when many
    // publisher threads publish the same event type.
    EventBus concurrent;
    std::atomic<int> concurrentCalls{0};
    std::atomic<int> activeCallbacks{0};
    std::atomic<int> maximumConcurrentCallbacks{0};
    (void)concurrent.Subscribe<ProbeEvent>([&](const ProbeEvent&)
    {
        const int active = activeCallbacks.fetch_add(1, std::memory_order_acq_rel) + 1;
        int observed = maximumConcurrentCallbacks.load(std::memory_order_relaxed);
        while (observed < active && !maximumConcurrentCallbacks.compare_exchange_weak(
            observed, active, std::memory_order_relaxed)) {}
        concurrentCalls.fetch_add(1, std::memory_order_relaxed);
        activeCallbacks.fetch_sub(1, std::memory_order_acq_rel);
    });
    std::vector<std::thread> publishers;
    for (int threadIndex = 0; threadIndex < 8; ++threadIndex)
    {
        publishers.emplace_back([&, threadIndex]
        {
            for (int eventIndex = 0; eventIndex < 250; ++eventIndex)
                concurrent.Publish(ProbeEvent{threadIndex * 250 + eventIndex});
        });
    }
    for (auto& publisher : publishers) publisher.join();
    Require(concurrentCalls.load() == 2000);
    Require(maximumConcurrentCallbacks.load() == 1);

    // Unsubscribe is a synchronization boundary: it waits for an invocation
    // already in progress and guarantees no callback can begin after it returns.
    EventBus cancellation;
    std::promise<void> callbackEntered;
    std::promise<void> releaseCallback;
    auto callbackRelease = releaseCallback.get_future().share();
    std::atomic<int> cancellationCalls{0};
    const auto cancellable = cancellation.Subscribe<ProbeEvent>([&](const ProbeEvent&)
    {
        cancellationCalls.fetch_add(1, std::memory_order_relaxed);
        callbackEntered.set_value();
        callbackRelease.wait();
    });
    std::thread inFlightPublisher([&] { cancellation.Publish(ProbeEvent{1}); });
    callbackEntered.get_future().wait();
    std::promise<void> unsubscribeStarted;
    std::promise<void> unsubscribeFinished;
    std::thread unsubscriber([&]
    {
        unsubscribeStarted.set_value();
        Require(cancellation.Unsubscribe<ProbeEvent>(cancellable));
        unsubscribeFinished.set_value();
    });
    unsubscribeStarted.get_future().wait();
    Require(unsubscribeFinished.get_future().wait_for(std::chrono::milliseconds(20)) ==
        std::future_status::timeout);
    releaseCallback.set_value();
    inFlightPublisher.join();
    unsubscriber.join();
    cancellation.Publish(ProbeEvent{2});
    Require(cancellationCalls.load() == 1);

    // Registration, scoped cancellation, pruning and publication are safe
    // while performed concurrently from independent application threads.
    EventBus churn;
    std::atomic<int> churnCallbacks{0};
    std::vector<std::thread> churnThreads;
    for (int threadIndex = 0; threadIndex < 6; ++threadIndex)
    {
        churnThreads.emplace_back([&]
        {
            for (int iteration = 0; iteration < 300; ++iteration)
            {
                auto subscription = churn.SubscribeScoped<ProbeEvent>(
                    [&](const ProbeEvent&) { churnCallbacks.fetch_add(1, std::memory_order_relaxed); });
                churn.Publish(ProbeEvent{iteration});
                subscription.Reset();
                if ((iteration % 7) == 0) (void)churn.PruneExpiredSubscriptions();
            }
        });
    }
    for (auto& worker : churnThreads) worker.join();
    Require(churn.ActiveSubscriptionCount() == 0);
    Require(churn.PruneExpiredSubscriptions() == 0);

    // Self-unsubscription is re-entrant and does not deadlock the dispatch thread.
    EventBus selfRemoving;
    std::uint64_t selfRemovingId = 0;
    std::atomic<int> selfRemovingCalls{0};
    selfRemovingId = selfRemoving.Subscribe<ProbeEvent>([&](const ProbeEvent&)
    {
        selfRemovingCalls.fetch_add(1, std::memory_order_relaxed);
        Require(selfRemoving.Unsubscribe<ProbeEvent>(selfRemovingId));
    });
    selfRemoving.Publish(ProbeEvent{1});
    selfRemoving.Publish(ProbeEvent{2});
    Require(selfRemovingCalls.load() == 1);

    const auto shutdown = jobs.Shutdown();
    Require(shutdown.completed);

    // Hold the only worker while events of every priority are queued. This makes
    // the observed execution order deterministic and verifies real queue scheduling.
    JobSystem priorityJobs;
    Require(priorityJobs.Start(1));
    EventBus priorityEvents;
    std::vector<int> executionOrder;
    (void)priorityEvents.Subscribe<ProbeEvent>([&](const ProbeEvent& event)
    {
        executionOrder.push_back(event.value);
    });

    std::promise<void> workerStarted;
    std::promise<void> releaseWorker;
    auto releaseSignal = releaseWorker.get_future().share();
    auto blocker = priorityJobs.Submit([&]
    {
        workerStarted.set_value();
        releaseSignal.wait();
    });
    workerStarted.get_future().wait();

    std::vector<std::future<void>> queued;
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{10}, EventPriority::Low));
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{20}, EventPriority::Critical));
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{30}, EventPriority::Normal));
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{40}, EventPriority::Background));
    queued.push_back(priorityEvents.PublishAsync(priorityJobs, ProbeEvent{50}, EventPriority::High));

    releaseWorker.set_value();
    blocker.get();
    for (auto& completion : queued) completion.get();

    const std::vector<int> expectedOrder{20, 50, 30, 10, 40};
    Require(executionOrder == expectedOrder);

    bool invalidPriorityRejected = false;
    try
    {
        (void)priorityEvents.PublishAsync(priorityJobs, ProbeEvent{60},
            static_cast<EventPriority>(255));
    }
    catch (const std::invalid_argument&)
    {
        invalidPriorityRejected = true;
    }
    Require(invalidPriorityRejected);

    const auto priorityShutdown = priorityJobs.Shutdown();
    Require(priorityShutdown.completed);

    // EventBus admission is bounded independently of the worker-pool capacity.
    // Hold the worker so both accepted dispatches remain queued deterministically.
    JobSystem boundedJobs;
    Require(boundedJobs.Start(1));
    std::promise<void> boundedWorkerStarted;
    std::promise<void> releaseBoundedWorker;
    auto boundedRelease = releaseBoundedWorker.get_future().share();
    auto boundedBlocker = boundedJobs.Submit([&]
    {
        boundedWorkerStarted.set_value();
        boundedRelease.wait();
    });
    boundedWorkerStarted.get_future().wait();

    EventBus boundedEvents;
    Require(boundedEvents.ConfigureQueue(2, EventQueueOverflowPolicy::RejectNewest));
    std::atomic<int> boundedCalls{0};
    (void)boundedEvents.Subscribe<ProbeEvent>([&](const ProbeEvent&) { ++boundedCalls; });
    auto boundedFirst = boundedEvents.PublishAsync(boundedJobs, ProbeEvent{1});
    auto boundedSecond = boundedEvents.PublishAsync(boundedJobs, ProbeEvent{2});
    bool overflowRejected = false;
    try
    {
        (void)boundedEvents.PublishAsync(boundedJobs, ProbeEvent{3});
    }
    catch (const std::overflow_error&)
    {
        overflowRejected = true;
    }
    Require(overflowRejected);
    auto fullSnapshot = boundedEvents.QueueSnapshot();
    Require(fullSnapshot.pendingEvents == 2);
    Require(fullSnapshot.capacity == 2);
    Require(fullSnapshot.acceptedEvents == 2);
    Require(fullSnapshot.rejectedEvents == 1);
    Require(fullSnapshot.peakPendingEvents == 2);
    Require(fullSnapshot.atCapacity);
    Require(!boundedEvents.ConfigureQueue(1));

    releaseBoundedWorker.set_value();
    boundedBlocker.get();
    boundedFirst.get();
    boundedSecond.get();
    const auto drainedSnapshot = boundedEvents.QueueSnapshot();
    Require(drainedSnapshot.pendingEvents == 0);
    Require(!drainedSnapshot.atCapacity);
    Require(boundedCalls.load() == 2);
    Require(boundedJobs.Shutdown().completed);

    // BlockProducer applies backpressure to external producers, but never blocks
    // a JobSystem worker (which could deadlock the pool).
    JobSystem blockingJobs;
    Require(blockingJobs.Start(1));
    std::promise<void> blockingWorkerStarted;
    std::promise<void> releaseBlockingWorker;
    auto blockingRelease = releaseBlockingWorker.get_future().share();
    auto blockingTask = blockingJobs.Submit([&]
    {
        blockingWorkerStarted.set_value();
        blockingRelease.wait();
    });
    blockingWorkerStarted.get_future().wait();

    EventBus blockingEvents;
    Require(blockingEvents.ConfigureQueue(1, EventQueueOverflowPolicy::BlockProducer));
    (void)blockingEvents.Subscribe<ProbeEvent>([](const ProbeEvent&) {});
    auto blockingFirst = blockingEvents.PublishAsync(blockingJobs, ProbeEvent{1});
    auto blockedProducer = std::async(std::launch::async, [&]
    {
        return blockingEvents.PublishAsync(blockingJobs, ProbeEvent{2});
    });
    bool producerWasBlocked = false;
    for (int attempt = 0; attempt < 100000; ++attempt)
    {
        if (blockingEvents.QueueSnapshot().blockedProducers == 1)
        {
            producerWasBlocked = true;
            break;
        }
        std::this_thread::yield();
    }
    releaseBlockingWorker.set_value();
    Require(producerWasBlocked);
    blockingTask.get();
    blockingFirst.get();
    auto blockingSecond = blockedProducer.get();
    blockingSecond.get();
    const auto blockingSnapshot = blockingEvents.QueueSnapshot();
    Require(blockingSnapshot.pendingEvents == 0);
    Require(blockingSnapshot.acceptedEvents == 2);
    Require(blockingSnapshot.blockedProducers == 0);
    Require(blockingJobs.Shutdown().completed);
    return 0;
}
