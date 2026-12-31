#include <GPlatform/Events/EventRetryScheduler.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

using namespace GPlatform::Events;
using namespace std::chrono_literals;

int main() {
    EventRetryScheduler scheduler;
    std::atomic<int> calls{0};

    const auto delayed = scheduler.Schedule(20ms, [&] { ++calls; });
    assert(delayed != 0);
    for (int i = 0; i < 100 && calls.load() == 0; ++i)
        std::this_thread::sleep_for(2ms);
    assert(calls.load() == 1);

    const auto cancelled = scheduler.Schedule(5s, [&] { calls += 100; });
    assert(cancelled != 0);
    assert(scheduler.Cancel(cancelled));
    assert(!scheduler.Cancel(cancelled));

    const auto throwing = scheduler.Schedule(0ms, [] {
        throw 1;
    });
    assert(throwing != 0);
    for (int i = 0; i < 100 && scheduler.Snapshot().failed == 0; ++i)
        std::this_thread::sleep_for(2ms);
    const auto snapshot = scheduler.Snapshot();
    assert(snapshot.executed == 1);
    assert(snapshot.failed == 1);
    assert(snapshot.pending == 0);

    const auto pending = scheduler.Schedule(5s, [&] { ++calls; });
    assert(pending != 0);
    scheduler.Shutdown(false);
    assert(scheduler.Snapshot().stopping);
    assert(scheduler.Snapshot().pending == 0);
    assert(calls.load() == 1);
    EventRetryScheduler selfStopping;
    std::atomic<bool> selfCallbackFinished{false};
    assert(selfStopping.Schedule(0ms,[&]{selfStopping.Shutdown(false);selfCallbackFinished.store(true,std::memory_order_release);})!=0);
    for(int i=0;i<200&&!selfCallbackFinished.load(std::memory_order_acquire);++i)std::this_thread::sleep_for(2ms);
    assert(selfCallbackFinished.load(std::memory_order_acquire));
    for(int i=0;i<200&&selfStopping.Snapshot().running;++i)std::this_thread::sleep_for(2ms);
    selfStopping.Shutdown(false);
    assert(selfStopping.Snapshot().stopping);

    EventRetryScheduler concurrentShutdown;
    std::atomic<int> drained{0};
    for(int i=0;i<100;++i)assert(concurrentShutdown.Schedule(0ms,[&]{drained.fetch_add(1,std::memory_order_relaxed);})!=0);
    std::vector<std::thread> shutdownCallers;
    for(int i=0;i<4;++i)shutdownCallers.emplace_back([&]{concurrentShutdown.Shutdown(false);});
    for(auto& caller:shutdownCallers)caller.join();
    assert(concurrentShutdown.Snapshot().stopping);
    assert(concurrentShutdown.Snapshot().pending==0);


    // Invalid scheduling requests must not enter the queue.
    EventRetryScheduler validation;
    assert(validation.Schedule(-1ms, [] {}) == 0);
    assert(validation.Schedule(0ms, {}) == 0);
    assert(validation.Snapshot().pending == 0);
    validation.Shutdown(false);

    // Cancel must report false once the worker has claimed a task, even while
    // the callback is still running.
    EventRetryScheduler inFlight;
    std::promise<void> enteredPromise;
    std::promise<void> releasePromise;
    auto entered = enteredPromise.get_future();
    auto release = releasePromise.get_future().share();
    const auto inFlightId = inFlight.Schedule(0ms, [&] {
        enteredPromise.set_value();
        release.wait();
    });
    assert(inFlightId != 0);
    assert(entered.wait_for(2s) == std::future_status::ready);
    assert(!inFlight.Cancel(inFlightId));
    assert(inFlight.Snapshot().pending == 0);
    releasePromise.set_value();
    inFlight.Shutdown(false);
    assert(inFlight.Snapshot().executed == 1);

    // Shutdown(true) drains every accepted task immediately, rather than
    // waiting for the original retry delays to elapse.
    EventRetryScheduler draining;
    std::atomic<int> drainedCount{0};
    for (int i = 0; i < 32; ++i) {
        assert(draining.Schedule(5s, [&] {
            drainedCount.fetch_add(1, std::memory_order_relaxed);
        }) != 0);
    }
    draining.Shutdown(true);
    const auto drainedSnapshot = draining.Snapshot();
    assert(drainedCount.load(std::memory_order_relaxed) == 32);
    assert(drainedSnapshot.executed == 32);
    assert(drainedSnapshot.failed == 0);
    assert(drainedSnapshot.pending == 0);
    assert(drainedSnapshot.stopping);

    // A failed callback must not terminate the worker or discard tasks that
    // were accepted while that callback was in flight.
    EventRetryScheduler failureIsolation;
    std::promise<void> failureEnteredPromise;
    std::promise<void> allowFailurePromise;
    auto failureEntered = failureEnteredPromise.get_future();
    auto allowFailure = allowFailurePromise.get_future().share();
    std::atomic<int> laterCalls{0};
    assert(failureIsolation.Schedule(0ms, [&] {
        failureEnteredPromise.set_value();
        allowFailure.wait();
        throw std::runtime_error("expected callback failure");
    }) != 0);
    assert(failureEntered.wait_for(2s) == std::future_status::ready);
    assert(failureIsolation.Schedule(0ms, [&] {
        laterCalls.fetch_add(1, std::memory_order_relaxed);
    }) != 0);
    allowFailurePromise.set_value();
    for (int i = 0; i < 200 &&
         (failureIsolation.Snapshot().failed != 1 ||
          failureIsolation.Snapshot().executed != 1); ++i) {
        std::this_thread::sleep_for(2ms);
    }
    const auto failureSnapshot = failureIsolation.Snapshot();
    assert(laterCalls.load(std::memory_order_relaxed) == 1);
    assert(failureSnapshot.failed == 1);
    assert(failureSnapshot.executed == 1);
    assert(failureSnapshot.pending == 0);
    failureIsolation.Shutdown(false);

}
