#include "GPlatform/Core/JobSystem.hpp"

#include <atomic>
#include <cstdlib>
#include <stdexcept>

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
