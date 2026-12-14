#pragma once

#include <atomic>
#include <cstddef>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    struct JobSystemShutdownReport
    {
        bool completed = false;
        bool exceededTimeout = false;
        std::size_t pendingJobsAtTimeout = 0;
        std::size_t activeWorkersAtTimeout = 0;
    };

    // A real work-stealing pool: submissions are distributed across per-worker
    // deques, owners pop from the back (LIFO), and idle workers steal from the
    // front (FIFO). No global job queue serializes normal scheduling.
    class JobSystem final
    {
    public:
        JobSystem() = default;
        ~JobSystem();

        JobSystem(const JobSystem&) = delete;
        JobSystem& operator=(const JobSystem&) = delete;

        // workerCount == 0 selects a conservative count based on hardware concurrency.
        [[nodiscard]] bool Start(std::size_t workerCount = 0);
        JobSystemShutdownReport Shutdown(
            std::chrono::milliseconds timeout = std::chrono::seconds(5)) noexcept;

        [[nodiscard]] bool IsRunning() const noexcept;
        [[nodiscard]] std::size_t PendingCount() const noexcept;
        [[nodiscard]] std::size_t WorkerCount() const noexcept;
        [[nodiscard]] std::size_t StealCount() const noexcept;

        template<class Function, class... Args>
        auto Submit(Function&& function, Args&&... args)
            -> std::future<std::invoke_result_t<Function, Args...>>
        {
            using Result = std::invoke_result_t<Function, Args...>;
            auto task = std::make_shared<std::packaged_task<Result()>>(
                [fn = std::forward<Function>(function),
                 ... captured = std::forward<Args>(args)]() mutable -> Result
                {
                    return std::invoke(std::move(fn), std::move(captured)...);
                });

            auto result = task->get_future();
            {
                std::scoped_lock lock(m_mutex);
                if (!m_accepting || m_queues.empty())
                    throw std::logic_error("JobSystem is not accepting jobs");

                const auto index = m_nextQueue.fetch_add(1, std::memory_order_relaxed)
                    % m_queues.size();
                {
                    std::scoped_lock queueLock(m_queues[index]->mutex);
                    m_queues[index]->jobs.emplace_back([task] { (*task)(); });
                    m_pendingJobs.fetch_add(1, std::memory_order_release);
                }
            }
            m_condition.notify_one();
            return result;
        }

    private:
        struct WorkerQueue
        {
            std::mutex mutex;
            std::deque<std::function<void()>> jobs;
        };

        [[nodiscard]] bool TryTakeJob(std::size_t workerIndex,
            std::function<void()>& job) noexcept;
        [[nodiscard]] bool HasPendingJobs() const noexcept;
        void WorkerLoop(std::size_t workerIndex) noexcept;

        std::mutex m_lifecycleMutex;
        mutable std::mutex m_mutex;
        std::condition_variable m_condition;
        std::vector<std::unique_ptr<WorkerQueue>> m_queues;
        std::vector<std::thread> m_workers;
        std::atomic<std::size_t> m_nextQueue{0};
        std::atomic<std::size_t> m_pendingJobs{0};
        std::atomic<std::size_t> m_stealCount{0};
        bool m_accepting = false;
        bool m_stopping = false;
        std::size_t m_exitedWorkers = 0;
    };
}
