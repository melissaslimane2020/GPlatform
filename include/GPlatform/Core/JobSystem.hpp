#pragma once

#include <array>
#include <atomic>
#include <cstdint>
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
    enum class JobPriority : std::uint8_t { Critical = 0, High = 1, Normal = 2, Low = 3, Background = 4 };

    // A worker bit mask. Worker indices are stable for one JobSystem::Start cycle.
    // Any() permits all workers; Worker(n) pins a job to exactly one worker.
    struct JobAffinity
    {
        std::uint32_t workerMask = UINT32_MAX;

        [[nodiscard]] static constexpr JobAffinity Any() noexcept { return {UINT32_MAX}; }
        [[nodiscard]] static constexpr JobAffinity Worker(const std::size_t index) noexcept
        {
            return {index < 32 ? (std::uint32_t{1} << index) : 0u};
        }
        [[nodiscard]] static constexpr JobAffinity Workers(const std::uint32_t mask) noexcept
        {
            return {mask};
        }
    };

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
        // Returns the executing worker index, or ExternalThreadIndex outside this pool.
        [[nodiscard]] std::size_t CurrentWorkerIndex() const noexcept;
        static constexpr std::size_t ExternalThreadIndex = static_cast<std::size_t>(-1);

        template<class Function, class... Args>
        auto Submit(Function&& function, Args&&... args)
            -> std::future<std::invoke_result_t<Function, Args...>>
        {
            return Submit(JobPriority::Normal, JobAffinity::Any(),
                std::forward<Function>(function), std::forward<Args>(args)...);
        }

        template<class Function, class... Args>
        auto Submit(JobPriority priority, Function&& function, Args&&... args)
            -> std::future<std::invoke_result_t<Function, Args...>>
        {
            return Submit(priority, JobAffinity::Any(),
                std::forward<Function>(function), std::forward<Args>(args)...);
        }

        template<class Function, class... Args>
        auto Submit(JobAffinity affinity, Function&& function, Args&&... args)
            -> std::future<std::invoke_result_t<Function, Args...>>
        {
            return Submit(JobPriority::Normal, affinity,
                std::forward<Function>(function), std::forward<Args>(args)...);
        }

        template<class Function, class... Args>
        auto Submit(JobPriority priority, JobAffinity affinity,
            Function&& function, Args&&... args)
            -> std::future<std::invoke_result_t<Function, Args...>>
        {
            const auto priorityIndex = static_cast<std::size_t>(priority);
            if (priorityIndex >= PriorityCount) throw std::invalid_argument("Invalid job priority");
            using Result = std::invoke_result_t<Function, Args...>;
            auto task = std::make_shared<std::packaged_task<Result()>>(
                [fn = std::forward<Function>(function),
                 ... captured = std::forward<Args>(args)]() mutable -> Result
                { return std::invoke(std::move(fn), std::move(captured)...); });
            auto result = task->get_future();
            {
                std::scoped_lock lock(m_mutex);
                if (!m_accepting || m_queues.empty())
                    throw std::logic_error("JobSystem is not accepting jobs");
                const auto count = m_queues.size();
                const auto availableMask = count == 32
                    ? UINT32_MAX : ((std::uint32_t{1} << count) - 1u);
                const auto allowedMask = affinity.workerMask & availableMask;
                if (allowedMask == 0)
                    throw std::invalid_argument("Job affinity does not include an available worker");
                const auto start = m_nextQueue.fetch_add(1, std::memory_order_relaxed) % count;
                std::size_t target = count;
                for (std::size_t offset = 0; offset < count; ++offset)
                {
                    const auto candidate = (start + offset) % count;
                    if ((allowedMask & (std::uint32_t{1} << candidate)) != 0)
                    {
                        target = candidate;
                        break;
                    }
                }
                {
                    std::scoped_lock queueLock(m_queues[target]->mutex);
                    m_queues[target]->jobs[priorityIndex].emplace_back(
                        ScheduledJob{[task] { (*task)(); }, allowedMask});
                    m_pendingJobs.fetch_add(1, std::memory_order_release);
                }
            }
            m_condition.notify_all();
            return result;
        }

    private:
        static constexpr std::size_t PriorityCount = 5;
        struct ScheduledJob
        {
            std::function<void()> execute;
            std::uint32_t allowedWorkers = UINT32_MAX;
        };
        struct WorkerQueue
        {
            std::mutex mutex;
            std::array<std::deque<ScheduledJob>, PriorityCount> jobs;
        };

        [[nodiscard]] bool TryTakeJob(std::size_t workerIndex,
            std::function<void()>& job) noexcept;
        [[nodiscard]] bool HasPendingJobs() const noexcept;
        [[nodiscard]] bool HasRunnableJob(std::size_t workerIndex) const noexcept;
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
