#include "GPlatform/Core/JobSystem.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <thread>
#include <vector>

namespace
{
    constexpr std::size_t ProducerCount = 4;
    constexpr std::size_t JobsPerProducer = 3000;
    constexpr std::size_t TotalJobs = ProducerCount * JobsPerProducer;

    void Require(const bool condition)
    {
        if (!condition)
            std::abort();
    }
}

int main()
{
    using namespace GPlatform::Core;

    JobSystem jobs;
    Require(jobs.Start(4));
    Require(jobs.IsRunning());
    Require(jobs.WorkerCount() == 4);

    // Submit from several producer threads to exercise concurrent admission,
    // worker dequeue, completion delivery, and result/future ownership.
    std::array<std::vector<std::future<std::uint64_t>>, ProducerCount> batches;
    std::atomic<std::size_t> executed{0};
    std::vector<std::thread> producers;
    producers.reserve(ProducerCount);

    for (std::size_t producer = 0; producer < ProducerCount; ++producer)
    {
        batches[producer].reserve(JobsPerProducer);
        producers.emplace_back([&, producer]
        {
            auto& batch = batches[producer];
            for (std::size_t index = 0; index < JobsPerProducer; ++index)
            {
                const auto jobId = static_cast<std::uint64_t>(
                    producer * JobsPerProducer + index);
                batch.push_back(jobs.Submit([&, jobId]
                {
                    executed.fetch_add(1, std::memory_order_relaxed);
                    return jobId;
                }));
            }
        });
    }

    for (auto& producer : producers)
        producer.join();

    // Every accepted job must produce its own result exactly once.
    std::uint64_t observedResultSum = 0;
    for (std::size_t producer = 0; producer < ProducerCount; ++producer)
    {
        const auto& batch = batches[producer];
        Require(batch.size() == JobsPerProducer);
        for (std::size_t index = 0; index < batch.size(); ++index)
        {
            const auto expectedJobId = static_cast<std::uint64_t>(
                producer * JobsPerProducer + index);
            const auto result = batch[index].get();
            Require(result == expectedJobId);
            observedResultSum += result;
        }
    }

    constexpr auto ExpectedResultSum =
        static_cast<std::uint64_t>(TotalJobs) *
        static_cast<std::uint64_t>(TotalJobs - 1) / 2;

    Require(executed.load(std::memory_order_relaxed) == TotalJobs);
    Require(observedResultSum == ExpectedResultSum);
    Require(jobs.PendingCount() == 0);

    const auto shutdown = jobs.Shutdown();
    Require(shutdown.completed);
    Require(!jobs.IsRunning());
    Require(jobs.PendingCount() == 0);

    return 0;
}
