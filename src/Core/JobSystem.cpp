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
        std::unique_lock lock(m_mutex);
        if (m_accepting || !m_workers.empty())
            return false;

        const auto hardwareCount = static_cast<std::size_t>(std::thread::hardware_concurrency());
        const auto defaultCount = hardwareCount > 1 ? hardwareCount - 1 : 1;
        const auto requestedCount = workerCount == 0 ? defaultCount : workerCount;
        const auto count = std::clamp(requestedCount, std::size_t{1}, std::size_t{32});

        m_stopping = false;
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

    void JobSystem::Shutdown() noexcept
    {
        {
            std::scoped_lock lock(m_mutex);
            if (m_workers.empty())
            {
                m_accepting = false;
                m_stopping = false;
                return;
            }
            m_accepting = false;
            m_stopping = true;
        }

        m_condition.notify_all();
        for (auto& worker : m_workers)
            if (worker.joinable()) worker.join();

        std::scoped_lock lock(m_mutex);
        m_workers.clear();
        m_stopping = false;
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
                    if (m_stopping) return;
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
