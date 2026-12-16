#include "GPlatform/Core/JobSynchronization.hpp"
#include "GPlatform/Core/JobSystem.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <mutex>
#include <shared_mutex>
#include <stop_token>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace
{
    void Require(bool value) { if (!value) std::abort(); }
}

int main()
{
    using namespace GPlatform::Core;

    JobMutex mutex;
    int protectedValue = 0;
    std::vector<std::thread> writers;
    for (int i = 0; i < 8; ++i)
        writers.emplace_back([&] {
            for (int n = 0; n < 1000; ++n) {
                std::lock_guard lock(mutex);
                ++protectedValue;
            }
        });
    for (auto& writer : writers) writer.join();
    Require(protectedValue == 8000);

    JobSharedMutex sharedMutex;
    int sharedValue = 0;
    {
        std::unique_lock lock(sharedMutex);
        sharedValue = 42;
    }
    {
        std::shared_lock lock(sharedMutex);
        Require(sharedValue == 42);
    }

    JobEvent manual(true);
    auto manualWaiter = std::async(std::launch::async, [&] { return manual.WaitFor(2s); });
    std::this_thread::sleep_for(10ms);
    manual.Signal();
    Require(manualWaiter.get());
    Require(manual.WaitFor(1ms));
    manual.Reset();
    Require(!manual.WaitFor(1ms));

    JobEvent automatic(false);
    automatic.Signal();
    Require(automatic.WaitFor(1ms));
    Require(!automatic.WaitFor(1ms));

    JobSemaphore semaphore(0, 3);
    auto consumer = std::async(std::launch::async, [&] { return semaphore.Acquire(); });
    std::this_thread::sleep_for(10ms);
    semaphore.Release();
    Require(consumer.get());
    Require(semaphore.Available() == 0);
    semaphore.Release(2);
    Require(semaphore.TryAcquire());
    Require(semaphore.TryAcquire());
    Require(!semaphore.TryAcquire());
    bool overflowRejected = false;
    try { semaphore.Release(4); } catch (const std::overflow_error&) { overflowRejected = true; }
    Require(overflowRejected);

    JobLatch latch(3);
    std::atomic<int> arrived{0};
    std::vector<std::thread> participants;
    for (int i = 0; i < 3; ++i)
        participants.emplace_back([&] { ++arrived; latch.Arrive(); });
    Require(latch.WaitFor(2s));
    for (auto& participant : participants) participant.join();
    Require(arrived == 3 && latch.Remaining() == 0);

    JobBarrier barrier(3);
    std::atomic<int> phases{0};
    participants.clear();
    for (int i = 0; i < 3; ++i)
        participants.emplace_back([&] {
            for (int phase = 0; phase < 4; ++phase) {
                ++phases;
                barrier.ArriveAndWait();
            }
        });
    for (auto& participant : participants) participant.join();
    Require(phases == 12 && barrier.Phase() == 4);

    JobBarrier droppingBarrier(3);
    droppingBarrier.ArriveAndDrop();
    std::thread remainingA([&] { droppingBarrier.ArriveAndWait(); });
    std::thread remainingB([&] { droppingBarrier.ArriveAndWait(); });
    remainingA.join();
    remainingB.join();
    Require(droppingBarrier.Phase() == 1);

    JobSemaphore cancellableSemaphore(0, 1);
    std::stop_source semaphoreCancellation;
    auto cancelledAcquire = std::async(std::launch::async, [&] {
        return cancellableSemaphore.Acquire(semaphoreCancellation.get_token());
    });
    semaphoreCancellation.request_stop();
    Require(!cancelledAcquire.get());

    std::stop_source cancellation;
    JobEvent cancellable;
    auto cancelledWait = std::async(std::launch::async, [&] { return cancellable.Wait(cancellation.get_token()); });
    cancellation.request_stop();
    Require(!cancelledWait.get());


    // Exercise the primitives from actual JobSystem workers, not only raw threads.
    JobSystem jobs;
    Require(jobs.Start(4));
    JobLatch jobLatch(12);
    std::vector<std::future<void>> jobFutures;
    for (int i = 0; i < 12; ++i)
        jobFutures.push_back(jobs.Submit([&] { jobLatch.Arrive(); }));
    Require(jobLatch.WaitFor(2s));
    for (auto& future : jobFutures) future.get();

    JobSemaphore permits(2, 2);
    std::atomic<int> active{0};
    std::atomic<int> peak{0};
    jobFutures.clear();
    for (int i = 0; i < 12; ++i)
        jobFutures.push_back(jobs.Submit([&] {
            Require(permits.Acquire());
            const int now = active.fetch_add(1) + 1;
            int observed = peak.load();
            while (observed < now && !peak.compare_exchange_weak(observed, now)) {}
            std::this_thread::sleep_for(2ms);
            active.fetch_sub(1);
            permits.Release();
        }));
    for (auto& future : jobFutures) future.get();
    Require(peak == 2);
    Require(jobs.Shutdown().completed);

    return 0;
}
