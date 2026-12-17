#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace GPlatform::Resources
{
    enum class ResourceKind : std::uint8_t { Mesh, Material, Texture, Audio, Shader, Animation, Video, Custom };
    enum class ResourceState : std::uint8_t { Queued, Loading, Resident, Failed, Cancelled, Stale, Evicted };
    enum class ResourceError : std::uint16_t
    {
        None = 0, InvalidKey = 1, QueueFull = 2, ShuttingDown = 3,
        LoaderFailed = 4, EmptyPayload = 5, StaleProject = 6,
        Cancelled = 7, BudgetExhausted = 8
    };
    enum class ResourcePriority : std::uint8_t { Critical = 0, Visible = 1, Background = 2, Prefetch = 3 };

    struct ResourceKey
    {
        std::string assetId;
        std::uint64_t assetRevision = 0;
        std::uint64_t importerVersion = 0;
        std::uint64_t projectEpoch = 0;
        ResourceKind kind = ResourceKind::Custom;
        std::string variant;

        [[nodiscard]] bool IsValid() const noexcept { return !assetId.empty() && projectEpoch != 0; }
        friend bool operator==(const ResourceKey&, const ResourceKey&) = default;
    };

    struct ResourceKeyHash
    {
        [[nodiscard]] std::size_t operator()(const ResourceKey& key) const noexcept;
    };

    struct ResourceStatus
    {
        ResourceState state = ResourceState::Failed;
        ResourceError error = ResourceError::None;
        std::string message;
        [[nodiscard]] bool Succeeded() const noexcept { return state == ResourceState::Resident && error == ResourceError::None; }
    };

    class ResourceRuntimeCache;

    class ResourceLease final
    {
    public:
        ResourceLease() = default;
        [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(m_payload); }
        [[nodiscard]] const void* Data() const noexcept { return m_payload.get(); }
        template<class T> [[nodiscard]] std::shared_ptr<const T> As() const noexcept
        { return std::static_pointer_cast<const T>(m_payload); }
    private:
        friend class ResourceRequest;
        explicit ResourceLease(std::shared_ptr<const void> payload) : m_payload(std::move(payload)) {}
        std::shared_ptr<const void> m_payload;
    };

    class ResourceRequest final
    {
    public:
        ResourceRequest() = default;
        [[nodiscard]] bool Valid() const noexcept { return m_status.valid(); }
        [[nodiscard]] bool IsReady() const noexcept;
        [[nodiscard]] std::optional<ResourceStatus> TryStatus() const;
        [[nodiscard]] ResourceStatus Status() const;
        [[nodiscard]] ResourceLease TryAcquire() const noexcept;
        // Releases only this logical consumer. Copies of this request share one
        // subscription; separate Request() calls create independent subscriptions.
        // Shared work continues while another subscription still needs the entry.
        void CancelConsumer() noexcept { m_consumerToken.reset(); }
        [[nodiscard]] std::uint64_t RequestId() const noexcept { return m_requestId; }
    private:
        friend class ResourceRuntimeCache;
        struct Entry;
        ResourceRequest(std::weak_ptr<Entry> entry, std::shared_future<ResourceStatus> status,
            std::uint64_t requestId, std::shared_ptr<void> consumerToken)
            : m_entry(std::move(entry)), m_status(std::move(status)),
              m_requestId(requestId), m_consumerToken(std::move(consumerToken)) {}
        std::weak_ptr<Entry> m_entry;
        std::shared_future<ResourceStatus> m_status;
        std::uint64_t m_requestId = 0;
        std::shared_ptr<void> m_consumerToken;
    };

    struct ResourceCacheConfig
    {
        std::size_t workerCount = 2;
        std::size_t maxQueuedRequests = 256;
        std::uint64_t cpuBudgetBytes = 512ULL * 1024ULL * 1024ULL;
    };

    struct ResourceCacheStats
    {
        std::size_t queued = 0;
        std::size_t loading = 0;
        std::size_t resident = 0;
        std::size_t failed = 0;
        std::uint64_t cpuResidentBytes = 0;
        std::uint64_t cpuBudgetBytes = 0;
        std::uint64_t cacheHits = 0;
        std::uint64_t deduplicatedRequests = 0;
        std::uint64_t evictions = 0;
        std::uint64_t staleCompletions = 0;
    };

    class ResourceRuntimeCache final
    {
    public:
        using Loader = std::function<std::shared_ptr<const void>(std::stop_token)>;

        explicit ResourceRuntimeCache(ResourceCacheConfig config = {});
        ~ResourceRuntimeCache();
        ResourceRuntimeCache(const ResourceRuntimeCache&) = delete;
        ResourceRuntimeCache& operator=(const ResourceRuntimeCache&) = delete;

        [[nodiscard]] ResourceRequest Request(ResourceKey key, std::uint64_t estimatedCpuBytes,
            Loader loader, ResourcePriority priority = ResourcePriority::Visible);
        [[nodiscard]] bool SetProjectEpoch(std::uint64_t epoch) noexcept;
        void SetCpuBudget(std::uint64_t bytes) noexcept;
        [[nodiscard]] ResourceCacheStats GetStats() const noexcept;
        [[nodiscard]] std::size_t Trim() noexcept;
        void Shutdown() noexcept;

    private:
        struct WorkItem
        {
            ResourcePriority priority = ResourcePriority::Visible;
            std::uint64_t sequence = 0;
            std::shared_ptr<ResourceRequest::Entry> entry;
            Loader loader;
        };
        struct WorkOrder
        {
            bool operator()(const WorkItem& a, const WorkItem& b) const noexcept;
        };
        void WorkerLoop() noexcept;
        void Complete(const std::shared_ptr<ResourceRequest::Entry>& entry,
            ResourceStatus status, std::shared_ptr<const void> payload = {}) noexcept;
        void TrimLocked() noexcept;

        ResourceCacheConfig m_config;
        mutable std::mutex m_mutex;
        std::condition_variable m_wake;
        std::priority_queue<WorkItem, std::vector<WorkItem>, WorkOrder> m_queue;
        std::unordered_map<ResourceKey, std::shared_ptr<ResourceRequest::Entry>, ResourceKeyHash> m_entries;
        std::vector<std::thread> m_workers;
        std::stop_source m_stopSource;
        bool m_stopping = false;
        std::uint64_t m_projectEpoch = 1;
        std::uint64_t m_nextRequestId = 1;
        std::uint64_t m_sequence = 0;
        ResourceCacheStats m_stats;
    };
}
