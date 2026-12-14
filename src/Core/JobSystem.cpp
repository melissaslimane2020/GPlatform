#include "GPlatform/Core/JobSystem.hpp"

#include <algorithm>

namespace GPlatform::Core
{
    JobSystem::~JobSystem()
    {
        Shutdown();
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

        m_stopping = false;
        m_exitedWorkers = 0;
        m_accepting = true;
        try
        {
            m_workers.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
                m_workers.emplace_back([this] { WorkerLoop(); });
        }
        catch (...)
        {
            m_accepting = false;
            m_stopping = true;
            m_condition.notify_all();
            lock.unlock();
            for (auto& worker : m_workers)
                if (worker.joinable()) worker.join();
            lock.lock();
            m_workers.clear();
            m_stopping = false;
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
            report.pendingJobsAtTimeout = m_jobs.size();
            report.activeWorkersAtTimeout = m_workers.size() - m_exitedWorkers;
            return report;
        }

        const auto allWorkersExited = [this] { return m_exitedWorkers == m_workers.size(); };
        if (!m_condition.wait_for(lock, timeout, allWorkersExited))
        {
            report.exceededTimeout = true;
            report.pendingJobsAtTimeout = m_jobs.size();
            report.activeWorkersAtTimeout = m_workers.size() - m_exitedWorkers;
        }

        lock.unlock();
        for (auto& worker : m_workers)
            if (worker.joinable()) worker.join();

        lock.lock();
        m_workers.clear();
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
        std::scoped_lock lock(m_mutex);
        return m_jobs.size();
    }

    std::size_t JobSystem::WorkerCount() const noexcept
    {
        std::scoped_lock lock(m_mutex);
        return m_workers.size();
    }

    void JobSystem::WorkerLoop() noexcept
    {
        for (;;)
        {
            std::function<void()> job;
            {
                std::unique_lock lock(m_mutex);
                m_condition.wait(lock, [this] { return m_stopping || !m_jobs.empty(); });
                if (m_jobs.empty())
                {
                    if (m_stopping)
                    {
                        ++m_exitedWorkers;
                        m_condition.notify_all();
                        return;
                    }
                    continue;
                }
                job = std::move(m_jobs.front());
                m_jobs.pop();
            }

            try { job(); }
            catch (...) { /* packaged_task stores callable exceptions in its future. */ }
        }
    }
}
