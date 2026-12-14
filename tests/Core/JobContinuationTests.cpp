#include "GPlatform/Core/JobContinuation.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <thread>

namespace
{
    void Require(bool condition)
    {
        if (!condition) std::abort();
    }
}

int main()
{
    using namespace GPlatform::Core;

    JobSystem jobs;
    Require(jobs.Start(2));

    std::atomic<int> stage{0};
    auto continued = SubmitWithContinuation(jobs,
        [&stage]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            stage.store(1, std::memory_order_release);
            return 21;
        },
        [&stage](int value)
        {
            Require(stage.load(std::memory_order_acquire) == 1);
            stage.store(2, std::memory_order_release);
            return value * 2;
        },
        JobPriority::High);

    Require(continued.get() == 42);
    Require(stage.load(std::memory_order_acquire) == 2);

    auto failedParent = SubmitWithContinuation(jobs,
        []() -> int { throw std::runtime_error("prerequisite failed"); },
        [](int value) { return value + 1; });

    bool parentFailurePropagated = false;
    try { (void)failedParent.get(); }
    catch (const std::runtime_error&) { parentFailurePropagated = true; }
    Require(parentFailurePropagated);

    auto failedContinuation = SubmitWithContinuation(jobs,
        [] { return 7; },
        [](int) -> int { throw std::logic_error("continuation failed"); });

    bool continuationFailurePropagated = false;
    try { (void)failedContinuation.get(); }
    catch (const std::logic_error&) { continuationFailurePropagated = true; }
    Require(continuationFailurePropagated);

    auto voidContinuation = SubmitWithContinuation(jobs,
        [] { return 5; },
        [&stage](int value)
        {
            Require(value == 5);
            stage.store(3, std::memory_order_release);
        });
    voidContinuation.get();
    Require(stage.load(std::memory_order_acquire) == 3);


    std::vector<std::function<int(int)>> stages;
    stages.emplace_back([](int value) { return value + 3; });
    stages.emplace_back([](int value) { return value * 4; });
    stages.emplace_back([](int value) { return value - 2; });
    auto chain = SubmitContinuationChain(jobs, [] { return 2; }, std::move(stages), JobPriority::High);
    Require(chain.get() == 18);

    std::vector<std::function<int(int)>> failedStages;
    failedStages.emplace_back([](int) -> int { throw std::runtime_error("chain stage failed"); });
    auto failedChain = SubmitContinuationChain(jobs, [] { return 1; }, std::move(failedStages));
    bool chainFailurePropagated = false;
    try { (void)failedChain.get(); }
    catch (const std::runtime_error&) { chainFailurePropagated = true; }
    Require(chainFailurePropagated);

    Require(jobs.Shutdown().completed);
    return 0;
}
