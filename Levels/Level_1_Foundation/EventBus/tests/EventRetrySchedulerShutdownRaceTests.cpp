#include <GPlatform/Events/EventRetryScheduler.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <future>
#include <thread>

using namespace GPlatform::Events;
using namespace std::chrono_literals;

int main() {
    EventRetryScheduler scheduler;
    std::promise<void> callbackEnteredPromise;
    std::promise<void> releaseCallbackPromise;
    auto callbackEntered = callbackEnteredPromise.get_future();
    auto releaseCallback = releaseCallbackPromise.get_future().share();

    assert(scheduler.Schedule(0ms, [&] {
        callbackEnteredPromise.set_value();
        releaseCallback.wait();
    }) != 0);
    assert(callbackEntered.wait_for(2s) == std::future_status::ready);

    // A delayed task is still pending when shutdown begins and must be
    // discarded by Shutdown(false).
    assert(scheduler.Schedule(1h, [] {}) != 0);

    std::atomic<bool> shutdownReturned{false};
    std::thread shutdownThread([&] {
        scheduler.Shutdown(false);
        shutdownReturned.store(true, std::memory_order_release);
    });

    // Wait until Shutdown has closed admission before probing Schedule().
    for (int i = 0; i < 1000 && !scheduler.Snapshot().stopping; ++i)
        std::this_thread::sleep_for(1ms);
    const bool shutdownStarted = scheduler.Snapshot().stopping;

    // A rejected task must not execute, and the shutdown caller must remain
    // blocked until the already-running callback is released.
    const auto rejected = scheduler.Schedule(0ms, [] {
        assert(false && "Schedule accepted work after shutdown began");
    });
    const bool waitedForCallback =
        !shutdownReturned.load(std::memory_order_acquire);

    releaseCallbackPromise.set_value();
    shutdownThread.join();

    const auto snapshot = scheduler.Snapshot();
    assert(shutdownStarted);
    assert(rejected == 0);
    assert(waitedForCallback);
    assert(shutdownReturned.load(std::memory_order_acquire));
    assert(snapshot.stopping);
    assert(!snapshot.running);
    assert(snapshot.pending == 0);
    assert(snapshot.executed == 1);
    assert(snapshot.failed == 0);
}
