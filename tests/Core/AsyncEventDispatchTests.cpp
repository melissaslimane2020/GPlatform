#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/JobSystem.hpp"

#include <atomic>
#include <stdexcept>
#include <thread>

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
    return 0;
}
