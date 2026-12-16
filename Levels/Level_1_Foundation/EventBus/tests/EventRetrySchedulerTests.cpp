#include <GPlatform/Events/EventRetryScheduler.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>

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
}
