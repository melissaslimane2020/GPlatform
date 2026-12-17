#include "GPlatform/Renderer/ResourceRuntimeCache.hpp"

#include <algorithm>
#include <exception>
#include <limits>
#include <utility>

namespace GPlatform::Resources
{
    struct ResourceRequest::Entry
    {
        mutable std::mutex mutex;
        ResourceKey key;
        ResourceState state = ResourceState::Queued;
        ResourceError error = ResourceError::None;
        std::string message;
        std::uint64_t requestId = 0;
        std::uint64_t estimatedBytes = 0;
        std::uint64_t lastUse = 0;
        std::shared_ptr<const void> payload;
        std::promise<ResourceStatus> promise;
        std::shared_future<ResourceStatus> future = promise.get_future().share();
        bool completed = false;
        bool abandoned = false;
        std::size_t activeConsumers = 0;
        std::stop_source consumerStop;
    };

    bool ResourceRuntimeCache::WorkOrder::operator()(const WorkItem& a, const WorkItem& b) const noexcept
    {
        if (a.priority != b.priority) return a.priority > b.priority;
        return a.sequence > b.sequence;
    }

    std::size_t ResourceKeyHash::operator()(const ResourceKey& key) const noexcept
    {
        std::size_t seed = std::hash<std::string>{}(key.assetId);
        const auto combine = [&seed](std::size_t value)
        { seed ^= value + static_cast<std::size_t>(0x9e3779b9U) + (seed << 6U) + (seed >> 2U); };
        combine(std::hash<std::uint64_t>{}(key.assetRevision));
        combine(std::hash<std::uint64_t>{}(key.importerVersion));
        combine(std::hash<std::uint64_t>{}(key.projectEpoch));
        combine(std::hash<unsigned>{}(static_cast<unsigned>(key.kind)));
        combine(std::hash<std::string>{}(key.variant));
        return seed;
    }

    bool ResourceRequest::IsReady() const noexcept
    {
        return m_status.valid() &&
            m_status.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }

    std::optional<ResourceStatus> ResourceRequest::TryStatus() const
    {
        if (!IsReady()) return std::nullopt;
        return m_status.get();
    }

    ResourceStatus ResourceRequest::Status() const
    {
        if (!m_status.valid()) return {ResourceState::Failed, ResourceError::InvalidKey, "Invalid resource request."};
        return m_status.get();
    }

    ResourceLease ResourceRequest::TryAcquire() const noexcept
    {
        if (!m_consumerToken) return {};
        const auto entry = m_entry.lock();
        if (!entry) return {};
        std::lock_guard lock(entry->mutex);
        if (entry->state != ResourceState::Resident || !entry->payload) return {};
        return ResourceLease(entry->payload);
    }

    ResourceRuntimeCache::ResourceRuntimeCache(ResourceCacheConfig config)
        : m_config(config)
    {
        if (m_config.workerCount == 0) m_config.workerCount = 1;
        if (m_config.maxQueuedRequests == 0) m_config.maxQueuedRequests = 1;
        m_stats.cpuBudgetBytes = m_config.cpuBudgetBytes;
        m_workers.reserve(m_config.workerCount);
        for (std::size_t i = 0; i < m_config.workerCount; ++i)
            m_workers.emplace_back([this] { WorkerLoop(); });
    }

    ResourceRuntimeCache::~ResourceRuntimeCache() { Shutdown(); }

    ResourceRequest ResourceRuntimeCache::Request(ResourceKey key, std::uint64_t estimatedCpuBytes,
        Loader loader, ResourcePriority priority)
    {
        std::lock_guard lock(m_mutex);
        const auto failedRequest = [](ResourceError error, const char* message)
        {
            std::promise<ResourceStatus> promise;
            auto future = promise.get_future().share();
            promise.set_value({ResourceState::Failed, error, message});
            return ResourceRequest({}, std::move(future), 0, {});
        };
        const auto makeConsumerToken = [](const std::shared_ptr<ResourceRequest::Entry>& entry)
        {
            const std::weak_ptr<ResourceRequest::Entry> weakEntry = entry;
            return std::shared_ptr<void>(entry.get(), [weakEntry](void*)
            {
                if (const auto value = weakEntry.lock())
                {
                    bool stopWork = false;
                    {
                        std::lock_guard entryLock(value->mutex);
                        if (value->activeConsumers > 0) --value->activeConsumers;
                        if (value->activeConsumers == 0 &&
                            (value->state == ResourceState::Queued || value->state == ResourceState::Loading))
                        {
                            value->abandoned = true;
                            stopWork = true;
                        }
                    }
                    // stop callbacks are user code; never invoke them while holding
                    // the entry mutex or cache mutex.
                    if (stopWork) value->consumerStop.request_stop();
                }
            });
        };
        if (m_stopping)
            return failedRequest(ResourceError::ShuttingDown, "Resource cache is shutting down.");
        if (!key.IsValid() || key.projectEpoch != m_projectEpoch || !loader)
            return failedRequest(key.projectEpoch != m_projectEpoch ? ResourceError::StaleProject : ResourceError::InvalidKey,
                "Resource key, project epoch, or loader is invalid.");
        if (const auto found = m_entries.find(key); found != m_entries.end())
        {
            const auto& entry = found->second;
            ResourceState state;
            bool abandoned = false;
            {
                std::lock_guard entryLock(entry->mutex);
                state = entry->state;
                abandoned = entry->abandoned || entry->consumerStop.stop_requested();
                if (!abandoned && state != ResourceState::Failed &&
                    state != ResourceState::Cancelled && state != ResourceState::Stale &&
                    state != ResourceState::Evicted)
                    ++entry->activeConsumers;
            }
            if (abandoned || state == ResourceState::Failed || state == ResourceState::Cancelled ||
                state == ResourceState::Stale || state == ResourceState::Evicted)
                m_entries.erase(found); // Transient failures are retryable; old request futures remain immutable.
            else
            {
                if (state == ResourceState::Resident) ++m_stats.cacheHits;
                else ++m_stats.deduplicatedRequests;
                auto consumerToken = makeConsumerToken(entry);
                return ResourceRequest(entry, entry->future, entry->requestId,
                    std::move(consumerToken));
            }
        }
        if (m_queue.size() >= m_config.maxQueuedRequests)
            return failedRequest(ResourceError::QueueFull, "Resource request queue is full.");

        auto entry = std::make_shared<ResourceRequest::Entry>();
        entry->key = std::move(key);
        entry->requestId = m_nextRequestId++;
        entry->estimatedBytes = estimatedCpuBytes;
        entry->lastUse = ++m_sequence;
        entry->activeConsumers = 1;
        m_entries.emplace(entry->key, entry);
        m_queue.push(WorkItem{priority, ++m_sequence, entry, std::move(loader)});
        ++m_stats.queued;
        auto consumerToken = makeConsumerToken(entry);
        m_wake.notify_one();
        return ResourceRequest(entry, entry->future, entry->requestId,
            std::move(consumerToken));
    }

    bool ResourceRuntimeCache::SetProjectEpoch(std::uint64_t epoch) noexcept
    {
        if (epoch == 0) return false;
        std::vector<std::shared_ptr<ResourceRequest::Entry>> stopEntries;
        {
            std::lock_guard lock(m_mutex);
            if (m_stopping || epoch <= m_projectEpoch) return false;
            m_projectEpoch = epoch;
            stopEntries.reserve(m_entries.size());
            for (auto& [key, entry] : m_entries)
            {
                (void)key;
                {
                    std::lock_guard entryLock(entry->mutex);
                    entry->abandoned = true;
                    if (entry->state == ResourceState::Resident)
                        m_stats.cpuResidentBytes -= (std::min)(m_stats.cpuResidentBytes, entry->estimatedBytes);
                    if (!entry->completed)
                    {
                        entry->completed = true;
                        entry->state = ResourceState::Stale;
                        entry->error = ResourceError::StaleProject;
                        entry->message = "Project epoch changed before resource publication.";
                        entry->promise.set_value({entry->state, entry->error, entry->message});
                    }
                    else
                    {
                        entry->state = ResourceState::Stale;
                        entry->payload.reset();
                    }
                }
                stopEntries.push_back(entry);
            }
            m_entries.clear();
            m_stats.queued = 0;
            m_stats.resident = 0;
        }
        for (const auto& entry : stopEntries) entry->consumerStop.request_stop();
        return true;
    }

    void ResourceRuntimeCache::SetCpuBudget(std::uint64_t bytes) noexcept
    {
        std::lock_guard lock(m_mutex);
        m_config.cpuBudgetBytes = bytes;
        m_stats.cpuBudgetBytes = bytes;
        TrimLocked();
    }

    ResourceCacheStats ResourceRuntimeCache::GetStats() const noexcept
    {
        std::lock_guard lock(m_mutex);
        return m_stats;
    }

    std::size_t ResourceRuntimeCache::Trim() noexcept
    {
        std::lock_guard lock(m_mutex);
        const auto before = m_stats.evictions;
        TrimLocked();
        return static_cast<std::size_t>(m_stats.evictions - before);
    }

    void ResourceRuntimeCache::TrimLocked() noexcept
    {
        while (m_stats.cpuResidentBytes > m_config.cpuBudgetBytes)
        {
            auto candidate = m_entries.end();
            for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
            {
                const auto& entry = it->second;
                std::lock_guard entryLock(entry->mutex);
                if (entry->state != ResourceState::Resident || !entry->payload || entry->payload.use_count() != 1)
                    continue;
                if (candidate == m_entries.end() || entry->lastUse < candidate->second->lastUse)
                    candidate = it;
            }
            if (candidate == m_entries.end()) break;
            auto& entry = candidate->second;
            { std::lock_guard entryLock(entry->mutex);
              m_stats.cpuResidentBytes -= (std::min)(m_stats.cpuResidentBytes, entry->estimatedBytes);
              entry->payload.reset(); entry->state = ResourceState::Evicted; }
            if (m_stats.resident) --m_stats.resident;
            ++m_stats.evictions;
            m_entries.erase(candidate);
        }
    }

    void ResourceRuntimeCache::Complete(const std::shared_ptr<ResourceRequest::Entry>& entry,
        ResourceStatus status, std::shared_ptr<const void> payload) noexcept
    {
        std::lock_guard lock(m_mutex);
        const auto found = m_entries.find(entry->key);
        if (found == m_entries.end() || found->second != entry ||
            entry->key.projectEpoch != m_projectEpoch || m_stopping)
        {
            ++m_stats.staleCompletions;
            std::lock_guard entryLock(entry->mutex);
            if (!entry->completed)
            {
                entry->completed = true;
                const bool cancelled = m_stopping || entry->abandoned || entry->consumerStop.stop_requested();
                entry->state = cancelled ? ResourceState::Cancelled : ResourceState::Stale;
                entry->error = cancelled ? ResourceError::Cancelled : ResourceError::StaleProject;
                entry->message = cancelled ? "Resource load cancelled after its final consumer released it."
                    : "Late resource completion discarded.";
                try { entry->promise.set_value({entry->state, entry->error, entry->message}); } catch (...) {}
            }
            return;
        }

        { std::lock_guard entryLock(entry->mutex);
        if ((entry->abandoned || entry->consumerStop.stop_requested()) && status.Succeeded())
            status = {ResourceState::Cancelled, ResourceError::Cancelled,
                "All consumers cancelled before resource publication."};
        entry->completed = true;
        entry->state = status.state;
        entry->error = status.error;
        entry->message = std::move(status.message);
        if (status.Succeeded() && payload)
        {
            entry->payload = std::move(payload);
            entry->lastUse = ++m_sequence;
            m_stats.cpuResidentBytes += entry->estimatedBytes;
            ++m_stats.resident;
        }
        else
        {
            if (status.state == ResourceState::Failed) ++m_stats.failed;
            entry->payload.reset();
        } }
        if (status.Succeeded()) {
            TrimLocked();
            std::lock_guard entryLock(entry->mutex);
            if (entry->state == ResourceState::Resident && m_stats.cpuResidentBytes > m_config.cpuBudgetBytes) {
                m_stats.cpuResidentBytes -= (std::min)(m_stats.cpuResidentBytes, entry->estimatedBytes);
                entry->payload.reset();
                entry->state = ResourceState::Failed;
                entry->error = ResourceError::BudgetExhausted;
                entry->message = "CPU budget is exhausted by resources that are still leased.";
                if (m_stats.resident) --m_stats.resident;
                ++m_stats.failed;
                status = {entry->state, entry->error, entry->message};
            } else if (entry->state == ResourceState::Evicted) {
                status = {ResourceState::Failed, ResourceError::BudgetExhausted, "Resource exceeds the CPU budget and could not be safely retained."};
            }
        }
        try { entry->promise.set_value(status); } catch (...) {}
    }

    void ResourceRuntimeCache::WorkerLoop() noexcept
    {
        for (;;)
        {
            WorkItem item;
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, [this] { return m_stopping || !m_queue.empty(); });
                if (m_stopping && m_queue.empty()) return;
                item = m_queue.top();
                m_queue.pop();
                if (m_stats.queued) --m_stats.queued;
                if (item.entry->key.projectEpoch != m_projectEpoch)
                    continue;
                bool cancelledBeforeStart = false;
                {
                    std::lock_guard entryLock(item.entry->mutex);
                    if (item.entry->completed) continue;
                    if (item.entry->abandoned || item.entry->consumerStop.stop_requested() || item.entry->activeConsumers == 0)
                    {
                        item.entry->completed = true;
                        item.entry->state = ResourceState::Cancelled;
                        item.entry->error = ResourceError::Cancelled;
                        item.entry->message = "Resource request has no active consumers.";
                        try { item.entry->promise.set_value(
                            {item.entry->state, item.entry->error, item.entry->message}); } catch (...) {}
                        cancelledBeforeStart = true;
                    }
                    else
                        item.entry->state = ResourceState::Loading;
                }
                if (cancelledBeforeStart) continue;
                ++m_stats.loading;
            }

            ResourceStatus status{ResourceState::Failed, ResourceError::LoaderFailed, "Resource loader failed."};
            std::shared_ptr<const void> payload;
            try
            {
                if (m_stopSource.stop_requested() || item.entry->consumerStop.stop_requested())
                    status = {ResourceState::Cancelled, ResourceError::Cancelled, "Resource loading was cancelled before execution."};
                else
                {
                    payload = item.loader(item.entry->consumerStop.get_token());
                    if (item.entry->consumerStop.stop_requested())
                        status = {ResourceState::Cancelled, ResourceError::Cancelled, "All consumers cancelled this resource request."};
                    else if (!payload)
                        status = {ResourceState::Failed, ResourceError::EmptyPayload, "Resource loader returned an empty payload."};
                    else
                        status = {ResourceState::Resident, ResourceError::None, {}};
                }
            }
            catch (const std::exception& error)
            { status = {ResourceState::Failed, ResourceError::LoaderFailed, error.what()}; }
            catch (...)
            { status = {ResourceState::Failed, ResourceError::LoaderFailed, "Resource loader raised an unknown exception."}; }

            {
                std::lock_guard lock(m_mutex);
                if (m_stats.loading) --m_stats.loading;
            }
            Complete(item.entry, std::move(status), std::move(payload));
        }
    }

    void ResourceRuntimeCache::Shutdown() noexcept
    {
        std::vector<std::shared_ptr<ResourceRequest::Entry>> stopEntries;
        {
            std::lock_guard lock(m_mutex);
            if (m_stopping) return;
            m_stopping = true;
            m_stopSource.request_stop();
            stopEntries.reserve(m_entries.size());
            for (auto& [key, entry] : m_entries)
            {
                (void)key;
                {
                    std::lock_guard entryLock(entry->mutex);
                    entry->abandoned = true;
                }
                stopEntries.push_back(entry);
            }
            while (!m_queue.empty())
            {
                auto entry = m_queue.top().entry;
                m_queue.pop();
                if (!entry->completed)
                {
                    std::lock_guard entryLock(entry->mutex);
                    entry->completed = true;
                    entry->state = ResourceState::Cancelled;
                    entry->error = ResourceError::Cancelled;
                    entry->message = "Resource request cancelled by cache shutdown.";
                    try { entry->promise.set_value({entry->state, entry->error, entry->message}); } catch (...) {}
                }
            }
            m_stats.queued = 0;
        }
        for (const auto& entry : stopEntries) entry->consumerStop.request_stop();
        m_wake.notify_all();
        for (auto& worker : m_workers)
            if (worker.joinable()) worker.join();
        m_workers.clear();
        std::lock_guard lock(m_mutex);
        m_entries.clear();
        m_stats.resident = 0;
        m_stats.cpuResidentBytes = 0;
    }
}
