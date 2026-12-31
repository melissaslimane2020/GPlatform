#include <GPlatform/Events/EventDeliveryExecutor.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <future>
#include <thread>

using namespace GPlatform::Events;
using namespace std::chrono_literals;

int main() {
    DeadLetterQueue deadLetters(8);
    EventFailureHandler failures(deadLetters);
    EventDeliveryExecutor executor(failures);

    std::promise<void> deliveryEnteredPromise;
    std::promise<void> releaseDeliveryPromise;
    auto deliveryEntered = deliveryEnteredPromise.get_future();
    auto releaseDelivery = releaseDeliveryPromise.get_future().share();
    std::atomic<int> deliveryCalls{0};
    std::atomic<int> completions{0};

    EventRetryPolicy policy;
    policy.maxAttempts = 1;

    const auto accepted = executor.Submit(
        NextEventId(),
        "ShutdownRace",
        [&] {
            ++deliveryCalls;
            deliveryEnteredPromise.set_value();
            releaseDelivery.wait();
            return EventResult{EventStatus::Delivered, 1, {}};
        },
        policy,
        [&](const EventResult& result, std::uint32_t attempts) {
            assert(result.Accepted());
            assert(attempts == 1);
            ++completions;
        });

    assert(accepted.taskId != 0);
    assert(deliveryEntered.wait_for(2s) == std::future_status::ready);

    std::atomic<bool> shutdownReturned{false};
    std::thread shutdownThread([&] {
        executor.Shutdown();
        shutdownReturned.store(true, std::memory_order_release);
    });

    // Shutdown closes admission immediately, but waits for the active delivery.
    for (int i = 0; i < 1000 && !executor.Snapshot().stopping; ++i)
        std::this_thread::sleep_for(1ms);
    const bool shutdownStarted = executor.Snapshot().stopping;

    const auto rejected = executor.Submit(
        NextEventId(),
        "RejectedAfterShutdown",
        [] { return EventResult{EventStatus::Delivered, 1, {}}; },
        policy);
    const bool waitedForDelivery =
        !shutdownReturned.load(std::memory_order_acquire);

    releaseDeliveryPromise.set_value();
    shutdownThread.join();

    const auto snapshot = executor.Snapshot();
    assert(shutdownStarted);
    assert(rejected.taskId == 0);
    assert(rejected.attemptsScheduled == 0);
    assert(waitedForDelivery);
    assert(shutdownReturned.load(std::memory_order_acquire));
    assert(deliveryCalls == 1);
    assert(completions == 1);
    assert(deadLetters.Size() == 0);
    assert(snapshot.stopping);
    assert(!snapshot.running);
    assert(snapshot.pending == 0);
    assert(snapshot.executed == 1);
    assert(snapshot.failed == 0);
}
