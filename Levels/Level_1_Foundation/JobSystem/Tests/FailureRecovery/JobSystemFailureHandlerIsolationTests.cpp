#include "GPlatform/Core/JobSystem.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <stdexcept>
#include <string>
#include <thread>

namespace
{
    void Require(const bool condition)
    {
        if (!condition)
            std::abort();
    }
}

int main()
{
    using namespace GPlatform::Core;
    using namespace std::chrono_literals;

    // A faulty diagnostics callback must not terminate a worker or prevent
    // the packaged task's exception from reaching its future.
    JobSystem jobs;
    Require(jobs.Start(2));

    std::atomic<int> throwingHandlerCalls{0};
    jobs.SetFailureHandler([&](const JobFailure&)
    {
        throwingHandlerCalls.fetch_add(1, std::memory_order_relaxed);
        throw std::runtime_error("diagnostics callback failed");
    });

    auto firstFailure = jobs.Submit([]() -> int
    {
        throw std::runtime_error("job failure");
    });
    bool originalExceptionPropagated = false;
    try
    {
        (void)firstFailure.get();
    }
    catch (const std::runtime_error& error)
    {
        originalExceptionPropagated = error.what() == std::string("job failure");
    }
    Require(originalExceptionPropagated);
    Require(throwingHandlerCalls.load(std::memory_order_relaxed) == 1);
    Require(jobs.FailureCount() == 1);

    // The worker remains usable after the handler itself throws.
    auto afterHandlerFailure = jobs.Submit([] { return 73; });
    Require(afterHandlerFailure.get() == 73);

    // Failure metadata must preserve the tenant, service class, priority,
    // and the worker that actually executed the failed task.
    std::atomic<int> metadataCalls{0};
    std::atomic<std::uint64_t> observedTenant{0};
    std::atomic<std::size_t> observedWorker{JobSystem::ExternalThreadIndex};
    std::atomic<int> observedPriority{-1};
    std::atomic<int> observedServiceClass{-1};
    std::atomic<bool> observedException{false};

    jobs.SetFailureHandler([&](const JobFailure& failure)
    {
        observedTenant.store(failure.tenantId, std::memory_order_relaxed);
        observedWorker.store(failure.workerIndex, std::memory_order_relaxed);
        observedPriority.store(static_cast<int>(failure.priority), std::memory_order_relaxed);
        observedServiceClass.store(static_cast<int>(failure.serviceClass), std::memory_order_relaxed);
        observedException.store(static_cast<bool>(failure.exception), std::memory_order_relaxed);
        metadataCalls.fetch_add(1, std::memory_order_release);
    });

    auto tenantFailure = jobs.SubmitForTenant(
        0xA17u,
        JobServiceClass::Maintenance,
        JobPriority::High,
        []() -> void { throw std::logic_error("tenant job failed"); });

    bool tenantExceptionPropagated = false;
    try
    {
        tenantFailure.get();
    }
    catch (const std::logic_error& error)
    {
        tenantExceptionPropagated = error.what() == std::string("tenant job failed");
    }

    Require(tenantExceptionPropagated);
    Require(metadataCalls.load(std::memory_order_acquire) == 1);
    Require(observedTenant.load(std::memory_order_relaxed) == 0xA17u);
    Require(observedWorker.load(std::memory_order_relaxed) < jobs.WorkerCount());
    Require(observedPriority.load(std::memory_order_relaxed) == static_cast<int>(JobPriority::High));
    Require(observedServiceClass.load(std::memory_order_relaxed) == static_cast<int>(JobServiceClass::Maintenance));
    Require(observedException.load(std::memory_order_relaxed));
    Require(jobs.FailureCount() == 2);

    Require(jobs.Shutdown().completed);

    // Shutdown timeout is diagnostic rather than forceful cancellation:
    // it reports the blocked work, then joins after the task is released.
    JobSystem timedJobs;
    Require(timedJobs.Start(1));

    std::promise<void> taskStartedPromise;
    auto taskStarted = taskStartedPromise.get_future();
    std::promise<void> releasePromise;
    auto release = releasePromise.get_future().share();

    auto blockedTask = timedJobs.Submit([&]
    {
        taskStartedPromise.set_value();
        release.wait();
        return 91;
    });
    Require(taskStarted.wait_for(2s) == std::future_status::ready);

    auto shutdown = std::async(std::launch::async, [&]
    {
        return timedJobs.Shutdown(1ms);
    });

    // Keep the worker occupied well beyond the configured shutdown timeout.
    std::this_thread::sleep_for(25ms);
    releasePromise.set_value();

    const auto report = shutdown.get();
    Require(blockedTask.get() == 91);
    Require(report.exceededTimeout);
    Require(report.completed);
    Require(report.pendingJobsAtTimeout >= 1);
    Require(report.activeWorkersAtTimeout == 1);
    Require(!timedJobs.IsRunning());
    Require(timedJobs.PendingCount() == 0);
    Require(timedJobs.Shutdown().completed);

    return 0;
}
