#include "GPlatform/Core/JobGroup.hpp"
#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    void Require(bool condition)
    {
        if (!condition)
            std::abort();
    }
}

int main()
{
    using namespace GPlatform::Core;
    using namespace std::chrono_literals;

    JobSystem jobs;
    Require(jobs.Start(3));

    // A group accounts for successful work and closes admission after draining.
    JobGroup group(jobs);
    std::atomic<int> groupTotal{0};
    std::vector<std::future<int>> groupResults;
    for (int value = 1; value <= 6; ++value)
        groupResults.push_back(group.Submit([&groupTotal, value]
        {
            groupTotal.fetch_add(value, std::memory_order_relaxed);
            return value * 2;
        }));
    for (int value = 1; value <= 6; ++value)
        Require(groupResults[static_cast<std::size_t>(value - 1)].get() == value * 2);
    group.Wait();
    auto groupSnapshot = group.Snapshot();
    Require(groupTotal.load(std::memory_order_relaxed) == 21);
    Require(groupSnapshot.submitted == 6 && groupSnapshot.succeeded == 6);
    Require(groupSnapshot.failed == 0 && groupSnapshot.outstanding == 0);
    group.CloseAndWait();
    groupSnapshot = group.Snapshot();
    Require(!groupSnapshot.accepting && groupSnapshot.completed);
    bool closedGroupRejectedSubmission = false;
    try { (void)group.Submit([] {}); }
    catch (const std::logic_error&) { closedGroupRejectedSubmission = true; }
    Require(closedGroupRejectedSubmission);

    // Batch submission reports every accepted future and executes each item.
    JobGroup batchGroup(jobs);
    std::atomic<int> batchTotal{0};
    std::vector<std::function<void(std::stop_token)>> batch;
    for (int index = 0; index < 5; ++index)
        batch.emplace_back([&batchTotal](std::stop_token) { batchTotal.fetch_add(1); });
    auto batchResult = batchGroup.SubmitBatch(std::move(batch));
    Require(batchResult.fullySubmitted && batchResult.jobs.size() == 5);
    for (auto& future : batchResult.jobs)
        future.get();
    batchGroup.CloseAndWait();
    Require(batchTotal.load() == 5);
    Require(batchGroup.Snapshot().succeeded == 5);

    // Cancellation is cooperative and is reflected in the terminal snapshot.
    JobGroup cancellableGroup(jobs);
    std::promise<void> cancellationTaskStarted;
    auto cancellationStarted = cancellationTaskStarted.get_future();
    auto cancellable = cancellableGroup.Submit(
        [&cancellationTaskStarted](std::stop_token token)
        {
            cancellationTaskStarted.set_value();
            while (!token.stop_requested())
                std::this_thread::yield();
        });
    Require(cancellationStarted.wait_for(2s) == std::future_status::ready);
    Require(cancellableGroup.Cancel());
    cancellable.get();
    cancellableGroup.CloseAndWait();
    const auto cancelledSnapshot = cancellableGroup.Snapshot();
    Require(cancelledSnapshot.stopRequested && cancelledSnapshot.cancelled == 1);
    Require(cancelledSnapshot.outstanding == 0 && cancelledSnapshot.completed);

    // A worker must not synchronously wait for outstanding work in its group.
    JobGroup workerWaitGroup(jobs);
    auto workerWait = workerWaitGroup.Submit([&workerWaitGroup]
    {
        try { workerWaitGroup.Wait(); }
        catch (const std::logic_error&) { return true; }
        return false;
    });
    Require(workerWait.get());
    workerWaitGroup.CloseAndWait();
    Require(workerWaitGroup.Snapshot().failed == 0);

    // RuntimeTaskCoordinator executes dependency layers in parallel batches.
    RuntimeTaskCoordinator coordinator;
    std::atomic<int> sequence{0};
    Require(coordinator.RegisterTask("root", {}, {}, [&sequence]
    {
        sequence.store(1, std::memory_order_release);
    }));
    Require(coordinator.RegisterTask("dependent", {"root"}, {}, [&sequence]
    {
        Require(sequence.load(std::memory_order_acquire) == 1);
        sequence.store(2, std::memory_order_release);
    }));
    Require(coordinator.RegisterTask("independent", {}, {}, [] {}));
    Require(!coordinator.RegisterTask("root", {}, {}, [] {}));
    Require(!coordinator.RegisterTask("", {}, {}, [] {}));

    std::atomic<int> wrappedTasks{0};
    std::vector<std::string> wrappedNames;
    std::mutex wrappedMutex;
    const auto report = coordinator.Execute(jobs,
        [&wrappedTasks, &wrappedNames, &wrappedMutex](
            const std::string& name, std::function<void()> task)
        {
            {
                std::scoped_lock lock(wrappedMutex);
                wrappedNames.push_back(name);
            }
            return [task = std::move(task), &wrappedTasks]
            {
                task();
                wrappedTasks.fetch_add(1, std::memory_order_relaxed);
            };
        });
    Require(report.completedTasks == 3);
    Require(report.executionBatches == 2 && report.maximumBatchSize == 2);
    Require(sequence.load(std::memory_order_acquire) == 2);
    Require(wrappedTasks.load(std::memory_order_relaxed) == 3);
    Require(wrappedNames.size() == 3 && !coordinator.IsExecuting());

    // Conflicting resource access is serialized in registration order.
    RuntimeTaskCoordinator resourceCoordinator;
    std::atomic<int> resourceState{0};
    Require(resourceCoordinator.RegisterTask("resource-writer", {}, {{"shared", RuntimeResourceAccessMode::Write}},
        [&resourceState] { resourceState.store(7, std::memory_order_release); }));
    Require(resourceCoordinator.RegisterTask("resource-reader", {}, {{"shared", RuntimeResourceAccessMode::Read}},
        [&resourceState] { Require(resourceState.load(std::memory_order_acquire) == 7); }));
    const auto resourceReport = resourceCoordinator.Execute(jobs);
    Require(resourceReport.completedTasks == 2 && resourceReport.executionBatches == 2);
    Require(resourceReport.maximumBatchSize == 1);

    // Invalid graphs and task exceptions propagate while restoring coordinator state.
    RuntimeTaskCoordinator invalidDependency;
    Require(invalidDependency.RegisterTask("orphan", {"missing"}, {}, [] {}));
    bool unknownDependencyRejected = false;
    try { (void)invalidDependency.Execute(jobs); }
    catch (const std::logic_error&) { unknownDependencyRejected = true; }
    Require(unknownDependencyRejected && !invalidDependency.IsExecuting());

    RuntimeTaskCoordinator cycle;
    Require(cycle.RegisterTask("cycle-a", {"cycle-b"}, {}, [] {}));
    Require(cycle.RegisterTask("cycle-b", {"cycle-a"}, {}, [] {}));
    bool cycleRejected = false;
    try { (void)cycle.Execute(jobs); }
    catch (const std::logic_error&) { cycleRejected = true; }
    Require(cycleRejected && !cycle.IsExecuting());

    RuntimeTaskCoordinator failing;
    Require(failing.RegisterTask("failure", {}, {}, []
    {
        throw std::runtime_error("coordinated task failure");
    }));
    bool taskFailurePropagated = false;
    try { (void)failing.Execute(jobs); }
    catch (const std::runtime_error& error)
    {
        taskFailurePropagated = std::string(error.what()) == "coordinated task failure";
    }
    Require(taskFailurePropagated && !failing.IsExecuting());

    Require(jobs.Shutdown().completed);
    return 0;
}
