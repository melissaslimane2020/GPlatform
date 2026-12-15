#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/JobSystem.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <future>
#include <latch>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    using namespace GPlatform::Core;

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    struct ProbeEvent { std::uint64_t value = 0; };

    void TestReentrantPublishAndSelfCancellation()
    {
        EventBus bus;
        std::atomic<int> calls{0};
        const auto subscription = bus.Subscribe<ProbeEvent>([&](const ProbeEvent& event)
        {
            calls.fetch_add(1, std::memory_order_relaxed);
            if (event.value == 1) bus.Publish(ProbeEvent{2});
        });

        bus.Publish(ProbeEvent{1});
        Require(calls.load() == 2, "Re-entrant publish did not complete exactly once per event.");
        Require(bus.Unsubscribe<ProbeEvent>(subscription), "Re-entrant listener could not be unsubscribed.");

        EventBus selfCancelling;
        std::uint64_t self = 0;
        std::atomic<int> selfCalls{0};
        std::atomic<bool> selfCancelSucceeded{false};
        self = selfCancelling.Subscribe<ProbeEvent>([&](const ProbeEvent&)
        {
            selfCalls.fetch_add(1, std::memory_order_relaxed);
            selfCancelSucceeded.store(selfCancelling.Unsubscribe<ProbeEvent>(self),
                std::memory_order_release);
        });
        selfCancelling.Publish(ProbeEvent{1});
        selfCancelling.Publish(ProbeEvent{2});
        Require(selfCalls.load() == 1 && selfCancelSucceeded.load(std::memory_order_acquire),
            "Self-cancelled listener ran after cancellation or could not cancel itself.");
    }

    void TestScopedMoveAndCancellationWaitsForCallback()
    {
        EventBus bus;
        std::latch entered(1);
        std::latch releaseCallback(1);
        auto original = bus.SubscribeScoped<ProbeEvent>([&](const ProbeEvent&)
        {
            entered.count_down();
            releaseCallback.wait();
        });
        auto moved = std::move(original);
        Require(!original.IsActive() && moved.IsActive(),
            "Moving a scoped subscription did not transfer its active lease.");

        std::thread publisher([&] { bus.Publish(ProbeEvent{7}); });
        entered.wait();

        std::promise<void> resetStarted;
        std::promise<void> resetFinished;
        auto finished = resetFinished.get_future();
        std::thread canceller([lease = std::move(moved), &resetStarted, &resetFinished]() mutable
        {
            resetStarted.set_value();
            lease.Reset();
            resetFinished.set_value();
        });
        resetStarted.get_future().wait();
        Require(finished.wait_for(std::chrono::milliseconds(30)) == std::future_status::timeout,
            "Cancellation returned while the listener callback was still executing.");

        releaseCallback.count_down();
        publisher.join();
        canceller.join();
        Require(finished.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready,
            "Cancellation did not finish after callback completion.");
        Require(bus.ActiveSubscriptionCount() == 0,
            "Cancelled scoped listener remained active.");
        bus.Publish(ProbeEvent{8});
    }

    void TestQueuedCancellationAndQueueBackpressure()
    {
        JobSystem jobs;
        Require(jobs.Start(1), "JobSystem failed to start for queued cancellation test.");
        EventBus bus;
        std::atomic<int> calls{0};
        const auto token = bus.Subscribe<ProbeEvent>([&](const ProbeEvent&)
        {
            calls.fetch_add(1, std::memory_order_relaxed);
        });

        std::promise<void> workerEntered;
        std::promise<void> releaseWorker;
        auto release = releaseWorker.get_future().share();
        auto blocker = jobs.Submit([&]
        {
            workerEntered.set_value();
            release.wait();
        });
        workerEntered.get_future().wait();

        auto queued = bus.PublishAsync(jobs, ProbeEvent{9});
        Require(bus.Unsubscribe<ProbeEvent>(token), "Queued listener cancellation failed.");
        releaseWorker.set_value();
        blocker.get();
        queued.get();
        Require(calls.load() == 0, "Queued dispatch invoked a listener cancelled before execution.");

        EventBus bounded;
        Require(bounded.ConfigureQueue(2, EventQueueOverflowPolicy::RejectNewest),
            "Event queue capacity could not be configured.");
        std::promise<void> workerBlockedAgain;
        std::promise<void> blockAgain;
        auto waitAgain = blockAgain.get_future().share();
        auto blocker2 = jobs.Submit([&workerBlockedAgain, waitAgain]
        {
            workerBlockedAgain.set_value();
            waitAgain.wait();
        });
        workerBlockedAgain.get_future().wait();
        auto first = bounded.PublishAsync(jobs, ProbeEvent{1});
        auto second = bounded.PublishAsync(jobs, ProbeEvent{2});
        bool rejected = false;
        try { (void)bounded.PublishAsync(jobs, ProbeEvent{3}); }
        catch (const std::overflow_error&) { rejected = true; }
        const auto snapshot = bounded.QueueSnapshot();
        Require(rejected && snapshot.acceptedEvents == 2 && snapshot.rejectedEvents == 1 &&
                snapshot.pendingEvents == 2 && snapshot.peakPendingEvents == 2,
            "Bounded event queue did not enforce and report backpressure correctly.");
        blockAgain.set_value();
        blocker2.get();
        first.get();
        second.get();
        Require(bounded.QueueSnapshot().pendingEvents == 0,
            "Completed async dispatches did not release queue capacity.");
        const auto shutdown = jobs.Shutdown();
        Require(shutdown.completed, "JobSystem shutdown did not drain accepted event jobs.");
    }

    void TestConcurrentPublishSubscribeAndLifecycle()
    {
        EventBus bus;
        constexpr std::size_t producerCount = 6;
        constexpr std::size_t eventsPerProducer = 2500;
        std::atomic<std::uint64_t> persistentCalls{0};
        std::atomic<std::uint64_t> publications{0};
        const auto persistent = bus.Subscribe<ProbeEvent>([&](const ProbeEvent&)
        {
            persistentCalls.fetch_add(1, std::memory_order_relaxed);
        });

        std::latch ready(static_cast<std::ptrdiff_t>(producerCount + 1));
        std::latch start(1);
        std::vector<std::thread> producers;
        producers.reserve(producerCount);
        for (std::size_t producer = 0; producer < producerCount; ++producer)
        {
            producers.emplace_back([&, producer]
            {
                ready.count_down();
                start.wait();
                for (std::size_t i = 0; i < eventsPerProducer; ++i)
                {
                    bus.Publish(ProbeEvent{producer * eventsPerProducer + i});
                    publications.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        std::atomic<std::uint64_t> churnFailures{0};
        std::thread churn([&]
        {
            ready.count_down();
            start.wait();
            for (std::size_t i = 0; i < eventsPerProducer; ++i)
            {
                const auto id = bus.Subscribe<ProbeEvent>([](const ProbeEvent&) {});
                if (!bus.Unsubscribe<ProbeEvent>(id))
                    churnFailures.fetch_add(1, std::memory_order_relaxed);
            }
        });

        ready.wait();
        start.count_down();
        for (auto& producer : producers) producer.join();
        churn.join();
        const auto expected = producerCount * eventsPerProducer;
        Require(churnFailures.load() == 0, "Concurrent subscription churn failed to cancel a listener.");
        Require(publications.load() == expected, "Concurrent publishers lost accepted publications.");
        Require(persistentCalls.load() == expected, "Persistent listener missed concurrent publications.");
        Require(bus.Unsubscribe<ProbeEvent>(persistent), "Persistent listener could not be removed.");
        Require(bus.PruneExpiredSubscriptions() >= 1, "Inactive subscriptions were not compacted.");

        for (int cycle = 0; cycle < 40; ++cycle)
        {
            EventBus lifecycle;
            std::atomic<int> cycleCalls{0};
            auto scoped = lifecycle.SubscribeScoped<ProbeEvent>(
                [&](const ProbeEvent&) { cycleCalls.fetch_add(1, std::memory_order_relaxed); });
            lifecycle.Publish(ProbeEvent{static_cast<std::uint64_t>(cycle)});
            Require(cycleCalls.load() == 1, "Lifecycle cycle lost a synchronous event.");
            lifecycle.Clear();
            Require(!scoped.IsActive() && lifecycle.ActiveSubscriptionCount() == 0,
                "Clear did not invalidate all scoped subscriptions.");
            lifecycle.Publish(ProbeEvent{});
            Require(cycleCalls.load() == 1, "Cleared EventBus delivered an event to a stale listener.");
        }
    }
}

int main()
{
    TestReentrantPublishAndSelfCancellation();
    TestScopedMoveAndCancellationWaitsForCallback();
    TestQueuedCancellationAndQueueBackpressure();
    TestConcurrentPublishSubscribeAndLifecycle();
    return 0;
}
