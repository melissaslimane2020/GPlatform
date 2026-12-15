#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/JobSystem.hpp"

#include <atomic>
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
    return 0;
}
