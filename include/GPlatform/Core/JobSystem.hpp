#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstddef>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <exception>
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

    struct QueueBackpressureSnapshot
    {
        std::size_t pendingJobs = 0;
        std::size_t capacity = 0;
        std::size_t blockedProducers = 0;
        std::uint64_t rejectedSubmissions = 0;
        bool backpressured = false;
    };

    struct JobFailure
    {
        std::uint64_t jobId = 0;
        JobPriority priority = JobPriority::Normal;
        std::size_t workerIndex = static_cast<std::size_t>(-1);
        std::exception_ptr exception;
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
        // Configure automatic scaling before Start. Queued pressure adds workers;
        // idle tail workers retire after the configured grace period.
        [[nodiscard]] bool ConfigureWorkerScaling(std::size_t minimumWorkers,
            std::size_t maximumWorkers, std::size_t pendingJobsPerWorker = 2,
            std::chrono::milliseconds idleRetirementTimeout = std::chrono::milliseconds(750)) noexcept;
        [[nodiscard]] bool WorkerScalingEnabled() const noexcept;
        JobSystemShutdownReport Shutdown(
            std::chrono::milliseconds timeout = std::chrono::seconds(5)) noexcept;

        [[nodiscard]] bool IsRunning() const noexcept;
        [[nodiscard]] std::size_t PendingCount() const noexcept;
        [[nodiscard]] std::size_t WorkerCount() const noexcept;
        [[nodiscard]] std::size_t StealCount() const noexcept;
        // Must be configured before Start. Submit blocks external producers at
        // capacity; worker-originated submissions execute inline when necessary
        // to avoid exhausting every worker while waiting for queue space.
        [[nodiscard]] bool ConfigureQueueBackpressure(std::size_t maxPendingJobs,
            std::size_t highWatermarkPercent = 80,
            std::size_t lowWatermarkPercent = 50) noexcept;
        [[nodiscard]] QueueBackpressureSnapshot BackpressureSnapshot() const noexcept;
        using FailureHandler = std::function<void(const JobFailure&)>;
        void SetFailureHandler(FailureHandler handler);
        [[nodiscard]] std::uint64_t FailureCount() const noexcept;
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
            const auto jobId = m_nextJobId.fetch_add(1, std::memory_order_relaxed);
            auto task = std::make_shared<std::packaged_task<Result()>>(
                [this, jobId, priority, fn = std::forward<Function>(function),
                 ... captured = std::forward<Args>(args)]() mutable -> Result
                {
                    try { return std::invoke(std::move(fn), std::move(captured)...); }
                    catch (...) { ReportFailure(jobId, priority, std::current_exception()); throw; }
                });
            auto result = task->get_future();
            {
                std::unique_lock lock(m_mutex);
                if (!m_accepting || m_queues.empty())
                {
                    m_rejectedSubmissions.fetch_add(1, std::memory_order_relaxed);
                    throw std::logic_error("JobSystem is not accepting jobs");
                }
                const auto activeCount = m_activeWorkerCount.load(std::memory_order_acquire);
                const auto capacity = m_maxWorkerCount;
                const auto capacityMask = capacity == 32
                    ? UINT32_MAX : ((std::uint32_t{1} << capacity) - 1u);
                const auto activeMask = activeCount == 32
                    ? UINT32_MAX : ((std::uint32_t{1} << activeCount) - 1u);
                const auto allowedMask = affinity.workerMask & capacityMask;
                const auto eligibleMask = allowedMask & activeMask;
                if (allowedMask == 0 || eligibleMask == 0)
                {
                    m_rejectedSubmissions.fetch_add(1, std::memory_order_relaxed);
                    throw std::invalid_argument("Job affinity does not include an active worker");
                }

                bool executeInline = false;
                if (m_pendingJobs.load(std::memory_order_acquire) >= m_maxPendingJobs)
                {
                    const auto currentWorker = CurrentWorkerIndex();
                    if (currentWorker < activeCount &&
                        (eligibleMask & (std::uint32_t{1} << currentWorker)) != 0)
                    {
                        // A worker must never block waiting for work that only
                        // this saturated pool can execute.
                        executeInline = true;
                    }
                    else
                    {
                        m_blockedProducers.fetch_add(1, std::memory_order_relaxed);
                        UpdateBackpressureState(m_pendingJobs.load(std::memory_order_acquire));
                        m_spaceCondition.wait(lock, [this]
                        {
                            return !m_accepting ||
                                m_pendingJobs.load(std::memory_order_acquire) < m_maxPendingJobs;
                        });
                        m_blockedProducers.fetch_sub(1, std::memory_order_relaxed);
                        if (!m_accepting)
                        {
                            m_rejectedSubmissions.fetch_add(1, std::memory_order_relaxed);
                            throw std::logic_error("JobSystem stopped while waiting for queue capacity");
                        }
                    }
                }
                if (executeInline)
                {
                    lock.unlock();
                    (*task)();
                    return result;
                }
                const auto start = m_nextQueue.fetch_add(1, std::memory_order_relaxed) % activeCount;
                std::size_t target = activeCount;
                for (std::size_t offset = 0; offset < activeCount; ++offset)
                {
                    const auto candidate = (start + offset) % activeCount;
                    if ((eligibleMask & (std::uint32_t{1} << candidate)) != 0)
                    {
                        target = candidate;
                        break;
                    }
                }
                {
                    std::scoped_lock queueLock(m_queues[target]->mutex);
                    m_queues[target]->jobs[priorityIndex].emplace_back(
                        ScheduledJob{[task] { (*task)(); }, allowedMask});
                    const auto pending = m_pendingJobs.fetch_add(1, std::memory_order_acq_rel) + 1;
                    UpdateBackpressureState(pending);
                }
            }
            MaybeScaleUp();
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
        void MaybeScaleUp() noexcept;
        void UpdateBackpressureState(std::size_t pending) noexcept;
        void ReportFailure(std::uint64_t jobId, JobPriority priority,
            std::exception_ptr exception) noexcept;
        void WorkerLoop(std::size_t workerIndex) noexcept;

        std::mutex m_lifecycleMutex;
        mutable std::mutex m_mutex;
        std::condition_variable m_condition;
        std::condition_variable m_spaceCondition;
        // Queue slots remain stable for the entire Start cycle, even when their
        // worker threads retire, so queued affinity masks cannot dangle.
        std::vector<std::unique_ptr<WorkerQueue>> m_queues;
        // Retired thread handles are joined before their worker slot is reused.
        std::vector<std::thread> m_workers;
        std::array<std::atomic<bool>, 32> m_workerExited{};
        std::atomic<std::size_t> m_activeWorkerCount{0};
        std::size_t m_totalStartedWorkers = 0;
        std::size_t m_minWorkerCount = 1;
        std::size_t m_maxWorkerCount = 32;
        std::size_t m_pendingJobsPerWorker = 2;
        std::chrono::milliseconds m_idleRetirementTimeout{750};
        std::atomic<std::size_t> m_nextQueue{0};
        std::atomic<std::size_t> m_pendingJobs{0};
        std::size_t m_maxPendingJobs = 4096;
        std::size_t m_highWatermarkPercent = 80;
        std::size_t m_lowWatermarkPercent = 50;
        std::atomic<std::size_t> m_blockedProducers{0};
        std::atomic<std::uint64_t> m_rejectedSubmissions{0};
        std::atomic<bool> m_backpressureActive{false};
        std::atomic<std::size_t> m_stealCount{0};
        std::atomic<std::uint64_t> m_nextJobId{1};
        std::atomic<std::uint64_t> m_failureCount{0};
        mutable std::mutex m_failureMutex;
        FailureHandler m_failureHandler;
        bool m_accepting = false;
        bool m_stopping = false;
        std::size_t m_exitedWorkers = 0;
    };
}
