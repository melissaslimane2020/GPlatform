#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"
#include "GPlatform/Runtime/FrameExecutionPipeline.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
    void Require(const bool condition)
    {
        if (!condition) std::abort();
    }
}

int main()
{
    GPlatform::Core::JobSystem jobs;
    const bool firstStart = jobs.Start(2);
    Require(firstStart);
    Require(jobs.IsRunning());
    Require(jobs.WorkerCount() == 2);

    auto sum = jobs.Submit([](int left, int right) { return left + right; }, 19, 23);
    Require(sum.get() == 42);

    // Read/read access to the same runtime resource is safe to execute in parallel.
    GPlatform::Core::RuntimeTaskCoordinator coordinator;
    std::atomic<int> readTasksCompleted{0};
    Require(coordinator.RegisterTask("read-a", {}, {{"scene-snapshot", GPlatform::Core::RuntimeResourceAccessMode::Read}},
        [&] { readTasksCompleted.fetch_add(1, std::memory_order_relaxed); }));
    Require(coordinator.RegisterTask("read-b", {}, {{"scene-snapshot", GPlatform::Core::RuntimeResourceAccessMode::Read}},
        [&] { readTasksCompleted.fetch_add(1, std::memory_order_relaxed); }));
    Require(coordinator.RegisterTask("consume", {"read-a", "read-b"},
        {{"render-packet", GPlatform::Core::RuntimeResourceAccessMode::Write}},
        [&] { Require(readTasksCompleted.load(std::memory_order_relaxed) == 2); }));

    const auto coordinated = coordinator.Execute(jobs);
    Require(coordinated.completedTasks == 3);
    Require(coordinated.executionBatches == 2);
    Require(coordinated.maximumBatchSize == 2);
    Require(readTasksCompleted.load(std::memory_order_relaxed) == 2);
    Require(!coordinator.IsExecuting());

    // A write hazard on a shared resource forces a barrier between the tasks.
    GPlatform::Core::RuntimeTaskCoordinator writerCoordinator;
    std::atomic<int> activeWriters{0};
    std::atomic<int> maximumActiveWriters{0};
    const auto writer = [&]
    {
        const int active = activeWriters.fetch_add(1, std::memory_order_acq_rel) + 1;
        int observed = maximumActiveWriters.load(std::memory_order_relaxed);
        while (observed < active && !maximumActiveWriters.compare_exchange_weak(
            observed, active, std::memory_order_relaxed)) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        activeWriters.fetch_sub(1, std::memory_order_acq_rel);
    };
    Require(writerCoordinator.RegisterTask("writer-a", {},
        {{"world-transform", GPlatform::Core::RuntimeResourceAccessMode::Write}}, writer));
    Require(writerCoordinator.RegisterTask("writer-b", {},
        {{"world-transform", GPlatform::Core::RuntimeResourceAccessMode::Write}}, writer));
    const auto writers = writerCoordinator.Execute(jobs);
    Require(writers.completedTasks == 2);
    Require(writers.executionBatches == 2);
    Require(maximumActiveWriters.load(std::memory_order_relaxed) == 1);

    // The frame pipeline invokes the coordinator between update and simulation.
    GPlatform::Scene::World world;
    GPlatform::Scene::SystemScheduler scheduler;
    GPlatform::Input::InputSystem input;
    GPlatform::Runtime::FrameExecutionPipeline pipeline({1.0 / 60.0, 0.25, 8});
    GPlatform::Core::RuntimeTaskCoordinator frameTasks;
    std::atomic<int> frameTaskRuns{0};
    Require(frameTasks.RegisterTask("prepare-frame-data", {},
        {{"frame-data", GPlatform::Core::RuntimeResourceAccessMode::Write}},
        [&] { frameTaskRuns.fetch_add(1, std::memory_order_relaxed); }));
    const auto frame = pipeline.Execute(1.0 / 60.0, world, scheduler, input,
        [](GPlatform::Input::InputSystem&) { return true; },
        [](double) {},
        [](double) {},
        &frameTasks, &jobs);
    Require(frame.completed);
    Require(frame.parallelTasks.completedTasks == 1);
    Require(frameTaskRuns.load(std::memory_order_relaxed) == 1);
    Require(pipeline.GetCurrentPhase() == GPlatform::Runtime::FramePhase::Complete);

    // Cyclic task dependencies are rejected instead of deadlocking worker threads.
    GPlatform::Core::RuntimeTaskCoordinator cyclic;
    Require(cyclic.RegisterTask("cycle-a", {"cycle-b"}, {}, [] {}));
    Require(cyclic.RegisterTask("cycle-b", {"cycle-a"}, {}, [] {}));
    bool cycleRejected = false;
    try { (void)cyclic.Execute(jobs); }
    catch (const std::logic_error&) { cycleRejected = true; }
    Require(cycleRejected);

    std::atomic<int> completed{0};
    for (int index = 0; index < 128; ++index)
        (void)jobs.Submit([&completed] { completed.fetch_add(1, std::memory_order_relaxed); });

    jobs.Shutdown();
    Require(completed.load(std::memory_order_relaxed) == 128);
    Require(!jobs.IsRunning());

    bool rejected = false;
    try { (void)jobs.Submit([] {}); }
    catch (const std::logic_error&) { rejected = true; }
    Require(rejected);

    const bool restarted = jobs.Start(1);
    Require(restarted);
    auto failure = jobs.Submit([]() -> int { throw std::runtime_error("expected"); });
    bool propagated = false;
    try { (void)failure.get(); }
    catch (const std::runtime_error&) { propagated = true; }
    Require(propagated);
    jobs.Shutdown();
    return 0;
}
