#include "GPlatform/Core/JobSystem.hpp"

#include <atomic>
#include <cstdlib>
#include <future>
#include <stdexcept>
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

    constexpr std::size_t ProducerCount = 8;
    constexpr std::size_t JobsPerProducer = 2000;

    JobSystem jobs;
    Require(jobs.Start(4));

    std::atomic<std::size_t> executed{0};
    std::atomic<std::size_t> producersReady{0};
    std::atomic<bool> beginAdmission{false};
    std::vector<std::future<void>> accepted[ProducerCount];
    std::vector<std::thread> producers;
    producers.reserve(ProducerCount);

    for (std::size_t producer = 0; producer < ProducerCount; ++producer)
    {
        accepted[producer].reserve(JobsPerProducer);
        producers.emplace_back([&, producer]
        {
            producersReady.fetch_add(1, std::memory_order_release);
            while (!beginAdmission.load(std::memory_order_acquire))
                std::this_thread::yield();

            for (std::size_t index = 0; index < JobsPerProducer; ++index)
            {
                try
                {
                    accepted[producer].push_back(jobs.Submit([&executed]
                    {
                        executed.fetch_add(1, std::memory_order_relaxed);
                    }));
                }
                catch (const std::logic_error&)
                {
                    // Shutdown closes admission. A rejected submission must
                    // not create a future or count as accepted work.
                    break;
                }
            }
        });
    }

    while (producersReady.load(std::memory_order_acquire) != ProducerCount)
        std::this_thread::yield();

    beginAdmission.store(true, std::memory_order_release);
    // Race producer admission against shutdown without relying on a specific
    // scheduler interleaving or requiring any submission to be rejected.
    std::this_thread::yield();
    jobs.RequestShutdown();

    for (auto& producer : producers)
        producer.join();

    std::size_t acceptedCount = 0;
    for (auto& producerJobs : accepted)
    {
        acceptedCount += producerJobs.size();
        for (auto& task : producerJobs)
            task.get();
    }

    Require(executed.load(std::memory_order_relaxed) == acceptedCount);
    Require(jobs.PendingCount() == 0);

    const auto shutdown = jobs.Shutdown();
    Require(shutdown.completed);
    Require(!jobs.IsRunning());
    Require(jobs.PendingCount() == 0);
    return 0;
}
