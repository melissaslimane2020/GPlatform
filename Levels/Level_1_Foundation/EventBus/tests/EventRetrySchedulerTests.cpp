#include <GPlatform/Events/EventRetryScheduler.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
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
}
