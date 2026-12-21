#include "GPlatform/Core/JobSystem.hpp"

#include <algorithm>
#include <limits>

namespace
{
    thread_local const GPlatform::Core::JobSystem* g_currentJobSystem = nullptr;
    thread_local std::size_t g_currentWorkerIndex = GPlatform::Core::JobSystem::ExternalThreadIndex;
}


namespace GPlatform::Core
{
    void JobSystem::Enqueue(QueuedJob job)
    {
        if (job.allowedWorkers == 0 || static_cast<std::size_t>(job.priority) >= 5) throw std::invalid_argument("invalid job affinity or priority");
        std::unique_lock lock(m_mutex);
        if (!m_accepting || m_stopping) throw std::logic_error("cannot submit to a stopped JobSystem");
        const auto active=m_activeWorkerCount.load(std::memory_order_acquire);
        const auto mask=active>=32?0xffffffffu:((std::uint32_t{1}<<active)-1);
        if ((job.allowedWorkers&mask)==0) throw std::invalid_argument("job affinity does not include an active worker");
        if(m_maxPendingJobs!=static_cast<std::size_t>(-1)&&m_pendingJobs.load(std::memory_order_relaxed)>=m_maxPendingJobs){
            // A worker must never block while producing work for the same pool:
            // every worker could otherwise wait for queue space that only those
            // blocked workers can create. Use TrySubmit or handle this rejection.
            if(g_currentJobSystem==this)
                throw std::runtime_error("JobSystem worker submission would block at queue capacity; use TrySubmit");
            m_blockedProducers.fetch_add(1,std::memory_order_relaxed);
            m_spaceCondition.wait(lock,[this]{return !m_accepting||m_stopping||m_pendingJobs.load(std::memory_order_acquire)<m_maxPendingJobs;});
            m_blockedProducers.fetch_sub(1,std::memory_order_relaxed);
            if(!m_accepting||m_stopping)throw std::logic_error("JobSystem stopped while producer was waiting");
        }
        const auto index=m_nextQueue.fetch_add(1,std::memory_order_relaxed)%active;
        job.enqueuedAt = std::chrono::steady_clock::now();
        {
            std::scoped_lock queueLock(m_queues[index]->mutex);
            std::scoped_lock fairnessLock(m_tenantFairnessMutex);
            auto [tenantPending, inserted] = m_tenantPendingCount.try_emplace(job.tenantId, 0);
            if (tenantPending->second >= m_maxPendingPerTenant)
            {
                if (inserted)
                    m_tenantPendingCount.erase(tenantPending);
                throw std::runtime_error("JobSystem tenant pending-job quota exceeded");
            }
            bool serviceInserted = false;
            try
            {
                const auto serviceResult = m_tenantServiceCount.try_emplace(job.tenantId, 0);
                serviceInserted = serviceResult.second;
                m_queues[index]->jobs[static_cast<std::size_t>(job.priority)].push_back(std::move(job));
            }
            catch (...)
            {
                if (inserted)
                    m_tenantPendingCount.erase(tenantPending);
                if (serviceInserted)
                    m_tenantServiceCount.erase(job.tenantId);
                throw;
            }
            ++tenantPending->second;
        }
        const auto pending=m_pendingJobs.fetch_add(1,std::memory_order_acq_rel)+1;UpdateBackpressureState(pending);
        lock.unlock();m_condition.notify_all();MaybeScaleUp();
    }

    bool JobSystem::TryEnqueue(QueuedJob job)
    {
        if (job.allowedWorkers == 0 || static_cast<std::size_t>(job.priority) >= 5)
            throw std::invalid_argument("invalid job affinity or priority");

        std::unique_lock lock(m_mutex);
        if (!m_accepting || m_stopping)
            throw std::logic_error("cannot submit to a stopped JobSystem");

        const auto active = m_activeWorkerCount.load(std::memory_order_acquire);
        const auto mask = active >= 32 ? 0xffffffffu : ((std::uint32_t{1} << active) - 1);
        if (active == 0 || (job.allowedWorkers & mask) == 0)
            throw std::invalid_argument("job affinity does not include an active worker");

        if (m_maxPendingJobs != static_cast<std::size_t>(-1) &&
            m_pendingJobs.load(std::memory_order_relaxed) >= m_maxPendingJobs)
        {
            m_rejectedSubmissions.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        const auto index = m_nextQueue.fetch_add(1, std::memory_order_relaxed) % active;
        job.enqueuedAt = std::chrono::steady_clock::now();
        {
            std::scoped_lock queueLock(m_queues[index]->mutex);
            std::scoped_lock fairnessLock(m_tenantFairnessMutex);
            auto [tenantPending, inserted] = m_tenantPendingCount.try_emplace(job.tenantId, 0);
            if (tenantPending->second >= m_maxPendingPerTenant)
            {
                if (inserted)
                    m_tenantPendingCount.erase(tenantPending);
                m_rejectedSubmissions.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            const auto [tenantService, serviceInserted] =
                m_tenantServiceCount.try_emplace(job.tenantId, 0);
            (void)tenantService;
            try
            {
                m_queues[index]->jobs[static_cast<std::size_t>(job.priority)].push_back(std::move(job));
            }
            catch (...)
            {
                if (inserted)
                    m_tenantPendingCount.erase(tenantPending);
                if (serviceInserted)
                    m_tenantServiceCount.erase(job.tenantId);
                throw;
            }
            ++tenantPending->second;
        }
        const auto pending = m_pendingJobs.fetch_add(1, std::memory_order_acq_rel) + 1;
        UpdateBackpressureState(pending);
        lock.unlock();
        m_condition.notify_all();
        MaybeScaleUp();
        return true;
    }

    JobSystem::~JobSystem()
    {
        (void)Shutdown();
    }

    bool JobSystem::ConfigureWorkerScaling(const std::size_t minimumWorkers,
        const std::size_t maximumWorkers, const std::size_t pendingJobsPerWorker,
        const std::chrono::milliseconds idleRetirementTimeout) noexcept
    {
        if (minimumWorkers == 0 || maximumWorkers < minimumWorkers ||
            maximumWorkers > 32 || pendingJobsPerWorker == 0 ||
            idleRetirementTimeout <= std::chrono::milliseconds::zero())
            return false;

        std::scoped_lock lifecycleLock(m_lifecycleMutex);
        std::scoped_lock lock(m_mutex);
        if (m_accepting || !m_workers.empty())
            return false;
        m_minWorkerCount = minimumWorkers;
        m_maxWorkerCount = maximumWorkers;
        m_pendingJobsPerWorker = pendingJobsPerWorker;
        m_idleRetirementTimeout = idleRetirementTimeout;
        return true;
    }

    bool JobSystem::WorkerScalingEnabled() const noexcept
    {
        std::scoped_lock lock(m_mutex);
        return m_maxWorkerCount > m_minWorkerCount;
    }

    bool JobSystem::ConfigurePriorityAging(
        const std::chrono::milliseconds promotionInterval) noexcept
    {
        if (promotionInterval <= std::chrono::milliseconds::zero())
            return false;

        std::scoped_lock lifecycleLock(m_lifecycleMutex);
        std::scoped_lock lock(m_mutex);
        if (m_accepting || !m_workers.empty())
            return false;

        m_priorityAgingInterval = promotionInterval;
        return true;
    }

    bool JobSystem::ConfigureTenantQueueQuota(const std::size_t maxPendingPerTenant) noexcept
    {
        if (maxPendingPerTenant == 0)
            return false;

        std::scoped_lock lifecycleLock(m_lifecycleMutex);
        std::scoped_lock lock(m_mutex);
        if (m_accepting || !m_workers.empty())
            return false;

        m_maxPendingPerTenant = maxPendingPerTenant;
        return true;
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
        const auto count = std::clamp(requestedCount, m_minWorkerCount, m_maxWorkerCount);

        try
        {
            m_queues.clear();
            m_queues.reserve(m_maxWorkerCount);
            for (std::size_t index = 0; index < m_maxWorkerCount; ++index)
                m_queues.push_back(std::make_unique<WorkerQueue>());
            m_workers.clear();
            m_workers.reserve(m_maxWorkerCount);
        }
        catch (...)
        {
            m_queues.clear();
            return false;
        }

        m_stopping = false;
        m_exitedWorkers = 0;
        m_totalStartedWorkers = 0;
        m_activeWorkerCount.store(count, std::memory_order_release);
        for (auto& exited : m_workerExited) exited.store(true, std::memory_order_relaxed);
        m_nextQueue.store(0, std::memory_order_relaxed);
        {
            std::scoped_lock fairnessLock(m_tenantFairnessMutex);
            m_tenantServiceCount.clear();
            m_tenantPendingCount.clear();
        }
        m_pendingJobs.store(0, std::memory_order_relaxed);
        m_blockedProducers.store(0, std::memory_order_relaxed);
        m_backpressureActive.store(false, std::memory_order_relaxed);
        m_stealCount.store(0, std::memory_order_relaxed);
        m_accepting = true;
        try
        {
            for (std::size_t index = 0; index < count; ++index)
            {
                m_workerExited[index].store(false, std::memory_order_relaxed);
                m_workers.emplace_back([this, index] { WorkerLoop(index); });
                ++m_totalStartedWorkers;
            }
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
            m_activeWorkerCount.store(0, std::memory_order_release);
            m_totalStartedWorkers = 0;
            m_stopping = false;
            m_exitedWorkers = 0;
            return false;
        }
        return true;
    }

    void JobSystem::RequestShutdown() noexcept
    {
        {
            std::scoped_lock lock(m_mutex);
            m_accepting = false;
            if (!m_workers.empty())
                m_stopping = true;
        }
        m_condition.notify_all();
        m_spaceCondition.notify_all();
    }

    JobSystemShutdownReport JobSystem::Shutdown(const std::chrono::milliseconds timeout) noexcept
    {
        JobSystemShutdownReport report;

        // A worker must be able to request shutdown even while an external
        // caller owns the lifecycle mutex and waits for that worker to exit.
        // Waiting for m_lifecycleMutex here would deadlock the joiner.
        if (g_currentJobSystem == this)
        {
            RequestShutdown();
            report.pendingJobsAtTimeout = m_pendingJobs.load(std::memory_order_acquire);
            report.activeWorkersAtTimeout = m_activeWorkerCount.load(std::memory_order_acquire);
            return report;
        }

        std::unique_lock lifecycleLock(m_lifecycleMutex);
        std::unique_lock lock(m_mutex);
        if (m_workers.empty())
        {
            m_accepting = false;
            m_stopping = false;
            m_activeWorkerCount.store(0, std::memory_order_release);
            report.completed = true;
            return report;
        }

        m_accepting = false;
        m_stopping = true;
        m_condition.notify_all();
        m_spaceCondition.notify_all();

        const auto current = std::this_thread::get_id();
        const bool calledFromWorker = std::any_of(m_workers.begin(), m_workers.end(),
            [current](const std::thread& worker)
            {
                return worker.joinable() && worker.get_id() == current;
            });
        if (calledFromWorker)
        {
            report.pendingJobsAtTimeout = m_pendingJobs.load(std::memory_order_acquire);
            report.activeWorkersAtTimeout = m_activeWorkerCount.load(std::memory_order_acquire);
            return report;
        }

        const auto allWorkersExited = [this] { return m_exitedWorkers == m_totalStartedWorkers; };
        if (!m_condition.wait_for(lock, timeout, allWorkersExited))
        {
            report.exceededTimeout = true;
            report.pendingJobsAtTimeout = m_pendingJobs.load(std::memory_order_acquire);
            report.activeWorkersAtTimeout = m_activeWorkerCount.load(std::memory_order_acquire);
        }

        // A timeout is diagnostic only: arbitrary C++ jobs cannot be safely
        // force-terminated, so every worker is still joined before destruction.
        lock.unlock();
        for (auto& worker : m_workers)
            if (worker.joinable()) worker.join();

        lock.lock();
        m_workers.clear();
        m_queues.clear();
        m_activeWorkerCount.store(0, std::memory_order_release);
        m_totalStartedWorkers = 0;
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
        return m_activeWorkerCount.load(std::memory_order_acquire);
    }

    std::size_t JobSystem::StealCount() const noexcept
    {
        return m_stealCount.load(std::memory_order_relaxed);
    }

    bool JobSystem::ConfigureQueueBackpressure(const std::size_t maxPendingJobs,
        const std::size_t highWatermarkPercent, const std::size_t lowWatermarkPercent) noexcept
    {
        if (maxPendingJobs == 0 || highWatermarkPercent == 0 ||
            highWatermarkPercent > 100 || lowWatermarkPercent >= highWatermarkPercent)
            return false;
        std::scoped_lock lifecycleLock(m_lifecycleMutex);
        std::scoped_lock lock(m_mutex);
        if (m_accepting || !m_workers.empty())
            return false;
        m_maxPendingJobs = maxPendingJobs;
        m_highWatermarkPercent = highWatermarkPercent;
        m_lowWatermarkPercent = lowWatermarkPercent;
        m_backpressureActive.store(false, std::memory_order_release);
        m_blockedProducers.store(0, std::memory_order_relaxed);
        m_rejectedSubmissions.store(0, std::memory_order_relaxed);
        return true;
    }

    QueueBackpressureSnapshot JobSystem::BackpressureSnapshot() const noexcept
    {
        QueueBackpressureSnapshot snapshot;
        snapshot.pendingJobs = m_pendingJobs.load(std::memory_order_acquire);
        {
            std::scoped_lock lock(m_mutex);
            snapshot.capacity = m_maxPendingJobs;
        }
        snapshot.blockedProducers = m_blockedProducers.load(std::memory_order_relaxed);
        snapshot.rejectedSubmissions = m_rejectedSubmissions.load(std::memory_order_relaxed);
        snapshot.backpressured = m_backpressureActive.load(std::memory_order_acquire);
        return snapshot;
    }

    std::vector<TenantQueueSnapshot> JobSystem::TenantSnapshots() const
    {
        std::vector<TenantQueueSnapshot> snapshots;
        std::scoped_lock lock(m_tenantFairnessMutex);
        snapshots.reserve(m_tenantPendingCount.size());
        for (const auto& [tenantId, pending] : m_tenantPendingCount)
        {
            const auto service = m_tenantServiceCount.find(tenantId);
            snapshots.push_back(TenantQueueSnapshot{
                tenantId,
                pending,
                service == m_tenantServiceCount.end() ? 0 : service->second
            });
        }
        std::sort(snapshots.begin(), snapshots.end(),
            [](const TenantQueueSnapshot& left, const TenantQueueSnapshot& right)
            {
                return left.tenantId < right.tenantId;
            });
        return snapshots;
    }

    void JobSystem::UpdateBackpressureState(const std::size_t pending) noexcept
    {
        const auto capacity = m_maxPendingJobs;
        const auto highThreshold = (capacity * m_highWatermarkPercent + 99) / 100;
        const auto lowThreshold = (capacity * m_lowWatermarkPercent) / 100;
        const bool active = m_backpressureActive.load(std::memory_order_relaxed);
        if (!active && pending >= highThreshold)
            m_backpressureActive.store(true, std::memory_order_release);
        else if (active && pending <= lowThreshold)
            m_backpressureActive.store(false, std::memory_order_release);
    }

    void JobSystem::SetFailureHandler(FailureHandler handler)
    {
        std::scoped_lock lock(m_failureMutex);
        m_failureHandler = std::move(handler);
    }

    std::uint64_t JobSystem::FailureCount() const noexcept
    {
        return m_failureCount.load(std::memory_order_acquire);
    }

    void JobSystem::ReportFailure(const std::uint64_t jobId, const JobPriority priority,
        const std::uint64_t tenantId, const JobServiceClass serviceClass,
        std::exception_ptr exception) noexcept
    {
        m_failureCount.fetch_add(1, std::memory_order_acq_rel);
        try
        {
            FailureHandler handler;
            {
                std::scoped_lock lock(m_failureMutex);
                handler = m_failureHandler;
            }
            if (handler)
                handler(JobFailure{jobId, priority, CurrentWorkerIndex(), std::move(exception),
                    tenantId, serviceClass});
        }
        catch (...)
        {
            // Includes handler-copy/allocation failures and exceptions thrown by the handler.
            // Reporting is best-effort and must never terminate a worker.
        }
    }

    std::size_t JobSystem::CurrentWorkerIndex() const noexcept
    {
        return g_currentJobSystem == this ? g_currentWorkerIndex : ExternalThreadIndex;
    }

    bool JobSystem::TryTakeJob(const std::size_t workerIndex,
        std::function<void()>& job) noexcept
    {
        const auto count = m_activeWorkerCount.load(std::memory_order_acquire);
        if (count == 0 || workerIndex >= count || workerIndex >= m_queues.size())
            return false;

        const auto workerBit = std::uint32_t{1} << workerIndex;
        const auto now = std::chrono::steady_clock::now();
        const auto interval = m_priorityAgingInterval;

        const auto effectivePriority = [now, interval](const QueuedJob& queued) noexcept
        {
            const auto base = static_cast<std::size_t>(queued.priority);
            const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - queued.enqueuedAt).count();
            const auto promotions = waited > 0
                ? static_cast<std::size_t>(waited / interval.count()) : 0;
            return promotions >= base ? std::size_t{0} : base - promotions;
        };
        const auto effectiveServiceClass = [now, interval](const QueuedJob& queued) noexcept
        {
            const auto base = static_cast<std::size_t>(queued.serviceClass);
            const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - queued.enqueuedAt).count();
            const auto promotions = waited > 0
                ? static_cast<std::size_t>(waited / interval.count()) : 0;
            return promotions >= base ? std::size_t{0} : base - promotions;
        };

        const auto takeBest = [&](WorkerQueue& queue) -> bool
        {
            std::scoped_lock lock(queue.mutex);
            std::scoped_lock fairnessLock(m_tenantFairnessMutex);
            std::size_t bestPriority = 5;
            auto bestDeadline = std::chrono::steady_clock::time_point::max();
            std::size_t bestServiceClass = 4;
            std::uint64_t bestTenantService = std::numeric_limits<std::uint64_t>::max();
            auto bestTime = std::chrono::steady_clock::time_point::max();
            std::size_t bestQueue = queue.jobs.size();
            std::deque<QueuedJob>::iterator bestIterator;

            for (std::size_t queueIndex = 0; queueIndex < queue.jobs.size(); ++queueIndex)
            {
                auto& candidates = queue.jobs[queueIndex];
                for (auto iterator = candidates.begin(); iterator != candidates.end(); ++iterator)
                {
                    if ((iterator->allowedWorkers & workerBit) == 0)
                        continue;

                    const auto promotedPriority = effectivePriority(*iterator);
                    const auto deadline = iterator->startDeadline.value_or(
                        std::chrono::steady_clock::time_point::max());
                    const auto promotedServiceClass = effectiveServiceClass(*iterator);
                    const auto tenant = m_tenantServiceCount.find(iterator->tenantId);
                    const auto tenantService = tenant == m_tenantServiceCount.end() ? 0 : tenant->second;
                    if (promotedPriority < bestPriority ||
                        (promotedPriority == bestPriority && deadline < bestDeadline) ||
                        (promotedPriority == bestPriority && deadline == bestDeadline &&
                            promotedServiceClass < bestServiceClass) ||
                        (promotedPriority == bestPriority && deadline == bestDeadline &&
                            promotedServiceClass == bestServiceClass && tenantService < bestTenantService) ||
                        (promotedPriority == bestPriority && deadline == bestDeadline &&
                            promotedServiceClass == bestServiceClass && tenantService == bestTenantService &&
                            iterator->enqueuedAt < bestTime))
                    {
                        bestPriority = promotedPriority;
                        bestDeadline = deadline;
                        bestServiceClass = promotedServiceClass;
                        bestTenantService = tenantService;
                        bestTime = iterator->enqueuedAt;
                        bestQueue = queueIndex;
                        bestIterator = iterator;
                    }
                }
            }

            if (bestQueue == queue.jobs.size())
                return false;

            auto& selectedQueue = queue.jobs[bestQueue];
            const auto selectedTenant = bestIterator->tenantId;
            job = std::move(bestIterator->execute);
            selectedQueue.erase(bestIterator);
            auto tenant = m_tenantServiceCount.find(selectedTenant);
            if (tenant != m_tenantServiceCount.end() &&
                tenant->second != std::numeric_limits<std::uint64_t>::max())
                ++tenant->second;
            auto tenantPending = m_tenantPendingCount.find(selectedTenant);
            if (tenantPending != m_tenantPendingCount.end() && tenantPending->second > 0)
            {
                --tenantPending->second;
                if (tenantPending->second == 0)
                {
                    m_tenantPendingCount.erase(tenantPending);
                    m_tenantServiceCount.erase(selectedTenant);
                }
            }
            const auto pending = m_pendingJobs.fetch_sub(1, std::memory_order_acq_rel) - 1;
            UpdateBackpressureState(pending);
            m_spaceCondition.notify_one();
            return true;
        };

        // The owner first drains its local queue. Aging promotes long-waiting
        // work one priority level per interval; equal effective priorities use
        // enqueue age (FIFO), so newer high-priority arrivals cannot leapfrog
        // an already-aged task indefinitely.
        if (takeBest(*m_queues[workerIndex]))
            return true;

        // Stealing remains affinity-safe and uses the same effective-priority
        // calculation as local dequeue.
        for (std::size_t offset = 1; offset < count; ++offset)
        {
            const auto victimIndex = (workerIndex + offset) % count;
            if (takeBest(*m_queues[victimIndex]))
            {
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

    void JobSystem::MaybeScaleUp() noexcept
    {
        // Serialize thread-handle reuse with Start/Shutdown. Queue submission and
        // retirement use m_mutex, so the active prefix cannot change mid-enqueue.
        std::scoped_lock lifecycleLock(m_lifecycleMutex);
        std::unique_lock lock(m_mutex);
        if (!m_accepting || m_stopping)
            return;

        const auto active = m_activeWorkerCount.load(std::memory_order_acquire);
        const auto pending = m_pendingJobs.load(std::memory_order_acquire);
        if (active >= m_maxWorkerCount ||
            pending <= active * m_pendingJobsPerWorker)
            return;

        const auto index = active;
        if (index < m_workers.size())
        {
            if (!m_workerExited[index].load(std::memory_order_acquire))
                return;
            lock.unlock();
            if (m_workers[index].joinable())
                m_workers[index].join();
            lock.lock();
            if (!m_accepting || m_stopping ||
                m_activeWorkerCount.load(std::memory_order_acquire) != index)
                return;
        }
        else if (index != m_workers.size())
        {
            return;
        }

        m_workerExited[index].store(false, std::memory_order_release);
        m_activeWorkerCount.store(index + 1, std::memory_order_release);
        try
        {
            if (index == m_workers.size())
                m_workers.emplace_back([this, index] { WorkerLoop(index); });
            else
                m_workers[index] = std::thread([this, index] { WorkerLoop(index); });
            ++m_totalStartedWorkers;
        }
        catch (...)
        {
            m_activeWorkerCount.store(index, std::memory_order_release);
            m_workerExited[index].store(true, std::memory_order_release);
            return;
        }
        lock.unlock();
        m_condition.notify_all();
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
            const auto exitWorker = [this, workerIndex]
            {
                m_workerExited[workerIndex].store(true, std::memory_order_release);
                ++m_exitedWorkers;
                m_condition.notify_all();
                g_currentJobSystem = nullptr;
                g_currentWorkerIndex = ExternalThreadIndex;
            };

            if (workerIndex >= m_activeWorkerCount.load(std::memory_order_acquire))
            {
                exitWorker();
                return;
            }

            const bool signalled = m_condition.wait_for(lock, m_idleRetirementTimeout,
                [this, workerIndex]
                {
                    return HasRunnableJob(workerIndex) ||
                        (m_stopping && !HasPendingJobs()) ||
                        workerIndex >= m_activeWorkerCount.load(std::memory_order_acquire);
                });

            if (m_stopping && !HasPendingJobs())
            {
                exitWorker();
                return;
            }

            if (!signalled &&
                workerIndex + 1 == m_activeWorkerCount.load(std::memory_order_acquire) &&
                m_activeWorkerCount.load(std::memory_order_relaxed) > m_minWorkerCount &&
                !HasRunnableJob(workerIndex))
            {
                // Only the highest worker slot retires. Any job pinned to this
                // worker keeps HasRunnableJob true, so affinity work is drained first.
                m_activeWorkerCount.store(workerIndex, std::memory_order_release);
                exitWorker();
                return;
            }

            lock.unlock();
            if (!signalled)
                std::this_thread::yield();
        }
    }
}
