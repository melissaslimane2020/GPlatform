#include "GPlatform/Core/JobSystem.hpp"

#include <algorithm>\n\nnamespace\n{\n    thread_local const GPlatform::Core::JobSystem* g_currentJobSystem = nullptr;\n    thread_local std::size_t g_currentWorkerIndex = GPlatform::Core::JobSystem::ExternalThreadIndex;\n}\n

namespace GPlatform::Core
{
    JobSystem::~JobSystem()
    {
        (void)Shutdown();
    }

    bool JobSystem::Start(const std::size_t workerCount)
    {
        std::scoped_lock lifecycleLock(m_lifecycleMutex);
        std::unique_lock lock(m_mutex);
        if (m_accepting || !m_workers.empty())
            return false;

        const auto hardwareCount = static_cast<std::size_t>(std::thread::hardware_concurrency());
        const auto defaultCount = hardwareCount > 1 ? hardwareCount - 1 : 1;
        const auto requestedCount = workerCount == 0 ? defaultCount : workerCount;
        const auto count = std::clamp(requestedCount, std::size_t{1}, std::size_t{32});

        try
        {
            m_queues.clear();
            m_queues.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
                m_queues.push_back(std::make_unique<WorkerQueue>());
            m_workers.reserve(count);
        }
        catch (...)
        {
            m_queues.clear();
            return false;
        }

        m_stopping = false;
        m_exitedWorkers = 0;
        m_nextQueue.store(0, std::memory_order_relaxed);
        m_pendingJobs.store(0, std::memory_order_relaxed);
        m_stealCount.store(0, std::memory_order_relaxed);
        m_accepting = true;
        try
        {
            for (std::size_t index = 0; index < count; ++index)
                m_workers.emplace_back([this, index] { WorkerLoop(index); });
        }
        catch (...)
        {
            m_accepting = false;
            m_stopping = true;
            lock.unlock();
            m_condition.notify_all();
            for (auto& worker : m_workers)
                if (worker.joinable()) worker.join();
            lock.lock();
            m_workers.clear();
            m_queues.clear();
            m_stopping = false;
            m_exitedWorkers = 0;
            return false;
        }
        return true;
    }

    JobSystemShutdownReport JobSystem::Shutdown(const std::chrono::milliseconds timeout) noexcept
    {
        JobSystemShutdownReport report;
        std::unique_lock lifecycleLock(m_lifecycleMutex);
        std::unique_lock lock(m_mutex);
        if (m_workers.empty())
        {
            m_accepting = false;
            m_stopping = false;
            report.completed = true;
            return report;
        }

        m_accepting = false;
        m_stopping = true;
        m_condition.notify_all();

        const auto current = std::this_thread::get_id();
        const bool calledFromWorker = std::any_of(m_workers.begin(), m_workers.end(),
            [current](const std::thread& worker)
            {
                return worker.joinable() && worker.get_id() == current;
            });
        if (calledFromWorker)
        {
            report.pendingJobsAtTimeout = m_pendingJobs.load(std::memory_order_acquire);
            report.activeWorkersAtTimeout = m_workers.size() - m_exitedWorkers;
            return report;
        }

        const auto allWorkersExited = [this] { return m_exitedWorkers == m_workers.size(); };
        if (!m_condition.wait_for(lock, timeout, allWorkersExited))
        {
            report.exceededTimeout = true;
            report.pendingJobsAtTimeout = m_pendingJobs.load(std::memory_order_acquire);
            report.activeWorkersAtTimeout = m_workers.size() - m_exitedWorkers;
        }

        // A timeout is diagnostic only: arbitrary C++ jobs cannot be safely
        // force-terminated, so every worker is still joined before destruction.
        lock.unlock();
        for (auto& worker : m_workers)
            if (worker.joinable()) worker.join();

        lock.lock();
        m_workers.clear();
        m_queues.clear();
        m_pendingJobs.store(0, std::memory_order_relaxed);
        m_exitedWorkers = 0;
        m_stopping = false;
        report.completed = true;
        return report;
    }

    bool JobSystem::IsRunning() const noexcept
    {
        std::scoped_lock lock(m_mutex);
        return m_accepting;
    }

    std::size_t JobSystem::PendingCount() const noexcept
    {
        return m_pendingJobs.load(std::memory_order_acquire);
    }

    std::size_t JobSystem::WorkerCount() const noexcept
    {
        std::scoped_lock lock(m_mutex);
        return m_workers.size();
    }

    std::size_t JobSystem::StealCount() const noexcept
    {
        return m_stealCount.load(std::memory_order_relaxed);
    }

    std::size_t JobSystem::CurrentWorkerIndex() const noexcept
    {
        return g_currentJobSystem == this ? g_currentWorkerIndex : ExternalThreadIndex;
    }

    bool JobSystem::TryTakeJob(const std::size_t workerIndex,
        std::function<void()>& job) noexcept
    {
        const auto count = m_queues.size();
        if (count == 0 || workerIndex >= count)
            return false;
        const auto workerBit = std::uint32_t{1} << workerIndex;

        // Owners prefer their newest eligible job. Ineligible pinned jobs stay queued.
        {
            auto& queue = *m_queues[workerIndex];
            std::scoped_lock lock(queue.mutex);
            for (auto& priorityQueue : queue.jobs)
                for (auto iterator = priorityQueue.end(); iterator != priorityQueue.begin();)
                {
                    --iterator;
                    if ((iterator->allowedWorkers & workerBit) == 0)
                        continue;
                    job = std::move(iterator->execute);
                    priorityQueue.erase(iterator);
                    m_pendingJobs.fetch_sub(1, std::memory_order_acq_rel);
                    return true;
                }
        }

        // Stealing is legal only when the thief is explicitly allowed by the job mask.
        for (std::size_t offset = 1; offset < count; ++offset)
        {
            const auto victimIndex = (workerIndex + offset) % count;
            auto& victim = *m_queues[victimIndex];
            std::scoped_lock lock(victim.mutex);
            for (auto& priorityQueue : victim.jobs)
                for (auto iterator = priorityQueue.begin(); iterator != priorityQueue.end(); ++iterator)
                {
                    if ((iterator->allowedWorkers & workerBit) == 0)
                        continue;
                    job = std::move(iterator->execute);
                    priorityQueue.erase(iterator);
                    m_pendingJobs.fetch_sub(1, std::memory_order_acq_rel);
                    m_stealCount.fetch_add(1, std::memory_order_relaxed);
                    return true;
                }
        }
        return false;
    }

    bool JobSystem::HasPendingJobs() const noexcept
    {
        return m_pendingJobs.load(std::memory_order_acquire) != 0;
    }

    bool JobSystem::HasRunnableJob(const std::size_t workerIndex) const noexcept
    {
        if (workerIndex >= m_queues.size()) return false;
        const auto workerBit = std::uint32_t{1} << workerIndex;
        for (const auto& queuePointer : m_queues)
        {
            std::scoped_lock lock(queuePointer->mutex);
            for (const auto& priorityQueue : queuePointer->jobs)
                for (const auto& queued : priorityQueue)
                    if ((queued.allowedWorkers & workerBit) != 0)
                        return true;
        }
        return false;
    }

    void JobSystem::WorkerLoop(const std::size_t workerIndex) noexcept
    {
        g_currentJobSystem = this;
        g_currentWorkerIndex = workerIndex;
        for (;;)
        {
            std::function<void()> job;
            if (TryTakeJob(workerIndex, job))
            {
                try { job(); }
                catch (...) { /* packaged_task stores callable exceptions in its future. */ }
                continue;
            }

            std::unique_lock lock(m_mutex);
            m_condition.wait(lock, [this, workerIndex]
            {
                // Do not spin on work pinned to a different worker. Wake only
                // for runnable work or when shutdown has drained the queues.
                return HasRunnableJob(workerIndex) || (m_stopping && !HasPendingJobs());
            });

            if (m_stopping && !HasPendingJobs())
            {
                ++m_exitedWorkers;
                m_condition.notify_all();
                g_currentJobSystem = nullptr;
                g_currentWorkerIndex = ExternalThreadIndex;
                return;
            }
            // A pending item may briefly be locked by another thief. Recheck
            // all queues instead of assuming that the wake-up owns a job.
            lock.unlock();
            std::this_thread::yield();
        }
    }
}
