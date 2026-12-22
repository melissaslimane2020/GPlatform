#include "GPlatform/Renderer/ResidencyManager.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>

namespace GPlatform::Renderer
{
    namespace
    {
        constexpr std::size_t Index(ResourceClass value) noexcept
        {
            return static_cast<std::size_t>(value);
        }

        bool IsValidClass(ResourceClass value) noexcept
        {
            return Index(value) < ResidencyManager::ResourceClassCount;
        }
    }

    struct ResidencyManager::SharedState
    {
        struct Record
        {
            ResidencyResourceDesc description;
            ResidencyState state{ResidencyState::Unloaded};
            std::uint64_t generation{1};
            std::uint64_t lastUseFence{};
            std::uint64_t lastAccess{};
            std::uint32_t activeLeases{};
            std::int32_t requestedPriority{};
            bool reloadRequested{};
            bool bytesReserved{};
            std::string lastError;
        };

        explicit SharedState(IResidencyBackend& value) : backend(&value)
        {
            budgets.fill(std::numeric_limits<std::size_t>::max());
        }

        IResidencyBackend* backend{}; // Must outlive ResidencyManager and its Shutdown().
        mutable std::mutex mutex;
        std::condition_variable wake;
        std::condition_variable operationsDrained;
        std::unordered_map<GpuResourceId, Record> resources;
        std::array<std::size_t, ResidencyManager::ResourceClassCount> budgets{};
        std::array<std::size_t, ResidencyManager::ResourceClassCount> residentBytes{};
        std::uint64_t clock{};
        std::uint64_t completedFence{};
        std::size_t activeOperations{};
        bool stopping{};
    };

    class ResidencyManager::Worker final
    {
    public:
        explicit Worker(std::shared_ptr<SharedState> state)
            : m_state(std::move(state)), m_thread([this] { Run(); }) {}

        ~Worker() { Stop(); }

        void Stop() noexcept
        {
            {
                std::lock_guard lock(m_state->mutex);
                m_state->stopping = true;
            }
            m_state->wake.notify_all();
            if (m_thread.joinable()) m_thread.join();
        }

    private:
        struct Action
        {
            enum class Kind { None, Load, Evict } kind{Kind::None};
            GpuResourceId id{};
            std::uint64_t generation{};
            ResidencyResourceDesc description;
            std::uint64_t fence{};
        };

        static std::size_t Used(const SharedState& state, ResourceClass resourceClass)
        {
            return state.residentBytes[Index(resourceClass)];
        }

        static std::size_t PendingEvictionBytes(const SharedState& state, ResourceClass resourceClass)
        {
            std::size_t pending = 0;
            for (const auto& entry : state.resources)
                if (entry.second.description.resourceClass == resourceClass &&
                    entry.second.state == ResidencyState::Evicting)
                    pending += entry.second.description.gpuBytes;
            return pending;
        }

        static std::size_t ProjectedUsed(const SharedState& state, ResourceClass resourceClass)
        {
            const auto used = Used(state, resourceClass);
            return used - std::min(used, PendingEvictionBytes(state, resourceClass));
        }

        Action ChooseActionLocked()
        {
            auto& state = *m_state;
            // Evict resources above a newly reduced budget before admitting new uploads.
            for (std::size_t classIndex = 0; classIndex < ResidencyManager::ResourceClassCount; ++classIndex)
            {
                const auto resourceClass = static_cast<ResourceClass>(classIndex);
                if (ProjectedUsed(state, resourceClass) > state.budgets[classIndex])
                {
                    auto victim = SelectVictimLocked(resourceClass, 0, true);
                    if (victim != state.resources.end()) return BeginEvictionLocked(victim);
                }
            }

            // Higher priority requests are serviced first; FIFO age breaks ties.
            auto pending = state.resources.end();
            for (auto it = state.resources.begin(); it != state.resources.end(); ++it)
            {
                const auto& record = it->second;
                if (record.state != ResidencyState::Queued) continue;
                if (pending == state.resources.end() ||
                    record.requestedPriority > pending->second.requestedPriority ||
                    (record.requestedPriority == pending->second.requestedPriority &&
                        record.lastAccess < pending->second.lastAccess)) pending = it;
            }

            if (pending == state.resources.end())
            {
                // Reload requests are handled only after active leases and GPU use retire.
                for (auto it = state.resources.begin(); it != state.resources.end(); ++it)
                {
                    const auto& record = it->second;
                    if (record.state == ResidencyState::Resident && record.reloadRequested &&
                        record.activeLeases == 0 && record.lastUseFence <= state.completedFence)
                        return BeginEvictionLocked(it, true);
                }
                return {};
            }

            auto& record = pending->second;
            const auto classIndex = Index(record.description.resourceClass);
            if (record.description.gpuBytes > state.budgets[classIndex])
            {
                record.state = ResidencyState::Failed;
                record.lastError = "Resource exceeds its resource-class GPU budget.";
                return {};
            }
            if (ProjectedUsed(state, record.description.resourceClass) >
                state.budgets[classIndex] - record.description.gpuBytes)
            {
                auto victim = SelectVictimLocked(record.description.resourceClass,
                    record.requestedPriority, false);
                if (victim != state.resources.end()) return BeginEvictionLocked(victim);
                return {};
            }
            // An in-flight eviction already frees enough projected capacity. Wait for its
            // completion before reserving bytes, rather than evicting a second resource.
            if (Used(state, record.description.resourceClass) >
                state.budgets[classIndex] - record.description.gpuBytes) return {};

            record.state = ResidencyState::Loading;
            record.reloadRequested = false;
            ++record.generation;
            record.lastError.clear();
            record.lastAccess = ++state.clock;
            return {Action::Kind::Load, pending->first, record.generation, record.description, 0};
        }

        using Iterator = std::unordered_map<GpuResourceId, SharedState::Record>::iterator;

        Iterator SelectVictimLocked(ResourceClass resourceClass, std::int32_t incomingPriority,
            bool ignoreIncomingPriority)
        {
            auto& state = *m_state;
            auto victim = state.resources.end();
            for (auto it = state.resources.begin(); it != state.resources.end(); ++it)
            {
                const auto& record = it->second;
                if (record.description.resourceClass != resourceClass ||
                    record.state != ResidencyState::Resident || record.description.pinned ||
                    record.activeLeases != 0 || record.lastUseFence > state.completedFence)
                    continue;
                if (!ignoreIncomingPriority && record.description.priority > incomingPriority)
                    continue;
                if (victim == state.resources.end() ||
                    record.description.priority < victim->second.description.priority ||
                    (record.description.priority == victim->second.description.priority &&
                        record.lastAccess < victim->second.lastAccess)) victim = it;
            }
            return victim;
        }

        Action BeginEvictionLocked(Iterator it, bool reload = false)
        {
            auto& record = it->second;
            record.state = ResidencyState::Evicting;
            record.reloadRequested = reload;
            ++m_state->activeOperations;
            return {Action::Kind::Evict, it->first, record.generation, record.description,
                record.lastUseFence};
        }

        void CompleteOperation() noexcept
        {
            std::lock_guard lock(m_state->mutex);
            if (m_state->activeOperations != 0) --m_state->activeOperations;
            if (m_state->activeOperations == 0) m_state->operationsDrained.notify_all();
        }

        void StartEviction(Action action)
        {
            const auto state = m_state;
            const auto completed = std::make_shared<std::atomic_bool>(false);
            const bool accepted = state->backend->EvictAsync(action.id, action.generation,
                action.fence, [state, action, completed](bool success)
                {
                    if (completed->exchange(true)) return;
                    {
                        std::lock_guard lock(state->mutex);
                        const auto it = state->resources.find(action.id);
                        if (it != state->resources.end() && it->second.generation == action.generation &&
                            it->second.state == ResidencyState::Evicting)
                        {
                            auto& record = it->second;
                            if (success)
                            {
                                auto& used = state->residentBytes[Index(record.description.resourceClass)];
                                used -= std::min(used, record.description.gpuBytes);
                                record.bytesReserved = false;
                                record.state = record.reloadRequested ? ResidencyState::Queued : ResidencyState::Unloaded;
                                record.lastError.clear();
                                record.lastAccess = ++state->clock;
                            }
                            else
                            {
                                record.state = ResidencyState::Resident;
                                record.lastError = "GPU backend rejected or failed deferred eviction.";
                                record.reloadRequested = false;
                            }
                        }
                        if (state->activeOperations != 0) --state->activeOperations;
                        if (state->activeOperations == 0) state->operationsDrained.notify_all();
                    }
                    state->wake.notify_all();
                });
            if (!accepted)
            {
                {
                    std::lock_guard lock(state->mutex);
                    const auto it = state->resources.find(action.id);
                    if (it != state->resources.end() && it->second.generation == action.generation &&
                        it->second.state == ResidencyState::Evicting)
                    {
                        it->second.state = ResidencyState::Resident;
                        it->second.reloadRequested = false;
                        it->second.lastError = "GPU backend did not accept deferred eviction.";
                    }
                }
                CompleteOperation();
            }
        }

        void StartLoad(Action action)
        {
            std::vector<std::byte> bytes;
            bool loaded = false;
            try { loaded = action.description.load && action.description.load(bytes); }
            catch (...) { loaded = false; }

            const auto state = m_state;
            if (!loaded || bytes.empty())
            {
                std::lock_guard lock(state->mutex);
                const auto it = state->resources.find(action.id);
                if (it != state->resources.end() && it->second.generation == action.generation &&
                    it->second.state == ResidencyState::Loading)
                {
                    it->second.state = ResidencyState::Failed;
                    it->second.lastError = loaded ? "Resource loader returned an empty payload." :
                        "Resource loader failed.";
                }
                state->wake.notify_all();
                return;
            }

            auto payload = std::make_shared<const std::vector<std::byte>>(std::move(bytes));
            {
                std::lock_guard lock(state->mutex);
                const auto it = state->resources.find(action.id);
                if (it == state->resources.end() || it->second.generation != action.generation ||
                    it->second.state != ResidencyState::Loading || state->stopping) return;
                auto& record = it->second;
                if (record.reloadRequested)
                {
                    record.state = ResidencyState::Queued;
                    record.reloadRequested = false;
                    state->wake.notify_all();
                    return;
                }
                auto& used = state->residentBytes[Index(record.description.resourceClass)];
                // Reserve budget before handing work to the backend, so concurrent requests cannot oversubscribe it.
                if (record.description.gpuBytes > state->budgets[Index(record.description.resourceClass)] ||
                    used > state->budgets[Index(record.description.resourceClass)] - record.description.gpuBytes)
                {
                    record.state = ResidencyState::Queued;
                    return;
                }
                used += record.description.gpuBytes;
                record.bytesReserved = true;
                record.state = ResidencyState::Uploading;
                ++state->activeOperations;
            }

            const auto completed = std::make_shared<std::atomic_bool>(false);
            const bool accepted = state->backend->UploadAsync(
                ResourceUploadRequest{action.id, action.description.resourceClass, action.generation,
                    std::move(payload)}, [state, action, completed](bool success)
                {
                    if (completed->exchange(true)) return;
                    {
                        std::lock_guard lock(state->mutex);
                        const auto it = state->resources.find(action.id);
                        if (it != state->resources.end() && it->second.generation == action.generation &&
                            it->second.state == ResidencyState::Uploading)
                        {
                            auto& record = it->second;
                            if (success)
                            {
                                record.state = ResidencyState::Resident;
                                record.lastAccess = ++state->clock;
                                record.lastError.clear();
                            }
                            else
                            {
                                auto& used = state->residentBytes[Index(record.description.resourceClass)];
                                used -= std::min(used, record.description.gpuBytes);
                                record.bytesReserved = false;
                                record.state = ResidencyState::Failed;
                                record.lastError = "GPU upload failed.";
                            }
                        }
                        if (state->activeOperations != 0) --state->activeOperations;
                        if (state->activeOperations == 0) state->operationsDrained.notify_all();
                    }
                    state->wake.notify_all();
                });
            if (!accepted)
            {
                {
                    std::lock_guard lock(state->mutex);
                    const auto it = state->resources.find(action.id);
                    if (it != state->resources.end() && it->second.generation == action.generation &&
                        it->second.state == ResidencyState::Uploading)
                    {
                        auto& record = it->second;
                        auto& used = state->residentBytes[Index(record.description.resourceClass)];
                        used -= std::min(used, record.description.gpuBytes);
                        record.bytesReserved = false;
                        record.state = ResidencyState::Failed;
                        record.lastError = "GPU backend did not accept upload.";
                    }
                }
                CompleteOperation();
            }
        }

        void Run()
        {
            for (;;)
            {
                Action action;
                {
                    std::unique_lock lock(m_state->mutex);
                    m_state->wake.wait(lock, [&]
                    {
                        if (m_state->stopping) return true;
                        for (std::size_t i = 0; i < ResidencyManager::ResourceClassCount; ++i)
                            if (m_state->residentBytes[i] > m_state->budgets[i]) return true;
                        for (const auto& entry : m_state->resources)
                            if (entry.second.state == ResidencyState::Queued ||
                                (entry.second.state == ResidencyState::Resident && entry.second.reloadRequested &&
                                    entry.second.activeLeases == 0 && entry.second.lastUseFence <= m_state->completedFence))
                                return true;
                        return false;
                    });
                    if (m_state->stopping) return;
                    action = ChooseActionLocked();
                    if (action.kind == Action::Kind::None)
                    {
                        m_state->wake.wait_for(lock, std::chrono::milliseconds(20));
                        continue;
                    }
                }
                if (action.kind == Action::Kind::Evict) StartEviction(std::move(action));
                else if (action.kind == Action::Kind::Load) StartLoad(std::move(action));
            }
        }

        std::shared_ptr<SharedState> m_state;
        std::thread m_thread;
    };

    ResidencyManager::ResidencyManager(IResidencyBackend& backend)
        : m_state(std::make_shared<SharedState>(backend)), m_worker(std::make_unique<Worker>(m_state)) {}

    ResidencyManager::~ResidencyManager() { Shutdown(); }

    bool ResidencyManager::Register(ResidencyResourceDesc description)
    {
        if (!m_state || description.id == 0 || !IsValidClass(description.resourceClass) ||
            description.gpuBytes == 0 || !description.load) return false;
        std::lock_guard lock(m_state->mutex);
        if (m_state->stopping || m_state->resources.contains(description.id)) return false;
        SharedState::Record record;
        record.requestedPriority = description.priority;
        record.description = std::move(description);
        record.lastAccess = ++m_state->clock;
        m_state->resources.emplace(record.description.id, std::move(record));
        return true;
    }

    bool ResidencyManager::RequestResident(GpuResourceId id, std::int32_t priorityBoost)
    {
        {
            if (!m_state) return false;
            std::lock_guard lock(m_state->mutex);
            const auto it = m_state->resources.find(id);
            if (it == m_state->resources.end() || m_state->stopping) return false;
            auto& record = it->second;
            const auto boostedPriority = std::clamp<std::int64_t>(
                static_cast<std::int64_t>(record.description.priority) + priorityBoost,
                std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max());
            record.requestedPriority = std::max(record.requestedPriority,
                static_cast<std::int32_t>(boostedPriority));
            record.lastAccess = ++m_state->clock;
            if (record.state == ResidencyState::Resident || record.state == ResidencyState::Uploading ||
                record.state == ResidencyState::Loading || record.state == ResidencyState::Queued) return true;
            if (record.state == ResidencyState::Evicting) { record.reloadRequested = true; return true; }
            record.state = ResidencyState::Queued;
            record.lastError.clear();
            record.reloadRequested = false;
        }
        m_state->wake.notify_all();
        return true;
    }

    bool ResidencyManager::RequestReload(GpuResourceId id)
    {
        {
            if (!m_state) return false;
            std::lock_guard lock(m_state->mutex);
            const auto it = m_state->resources.find(id);
            if (it == m_state->resources.end() || m_state->stopping) return false;
            auto& record = it->second;
            record.reloadRequested = true;
            if (record.state == ResidencyState::Unloaded || record.state == ResidencyState::Failed)
                record.state = ResidencyState::Queued;
            else if (record.state == ResidencyState::Evicting) return true;
            else if (record.state == ResidencyState::Resident && record.activeLeases == 0 &&
                record.lastUseFence <= m_state->completedFence) { /* worker retires it */ }
        }
        m_state->wake.notify_all();
        return true;
    }

    ResidencyLease ResidencyManager::Acquire(GpuResourceId id)
    {
        if (!m_state) return {};
        {
            std::lock_guard lock(m_state->mutex);
            const auto it = m_state->resources.find(id);
            if (it == m_state->resources.end() || it->second.state != ResidencyState::Resident ||
                it->second.reloadRequested || m_state->stopping) return {};
            ++it->second.activeLeases;
            it->second.lastAccess = ++m_state->clock;
        }
        const std::weak_ptr<SharedState> weak = m_state;
        auto token = std::shared_ptr<void>(new GpuResourceId(id), [weak](void* value)
        {
            const auto resourceId = *static_cast<GpuResourceId*>(value);
            delete static_cast<GpuResourceId*>(value);
            if (const auto state = weak.lock())
            {
                {
                    std::lock_guard lock(state->mutex);
                    const auto it = state->resources.find(resourceId);
                    if (it != state->resources.end() && it->second.activeLeases != 0)
                        --it->second.activeLeases;
                }
                state->wake.notify_all();
            }
        });
        return ResidencyLease(std::move(token));
    }

    bool ResidencyManager::MarkUsed(GpuResourceId id, std::uint64_t submissionFence)
    {
        if (!m_state) return false;
        std::lock_guard lock(m_state->mutex);
        const auto it = m_state->resources.find(id);
        if (it == m_state->resources.end() || it->second.state != ResidencyState::Resident ||
            it->second.reloadRequested) return false;
        it->second.lastUseFence = std::max(it->second.lastUseFence, submissionFence);
        it->second.lastAccess = ++m_state->clock;
        return true;
    }

    void ResidencyManager::UpdateCompletedFence(std::uint64_t completedFence) noexcept
    {
        if (!m_state) return;
        {
            std::lock_guard lock(m_state->mutex);
            m_state->completedFence = std::max(m_state->completedFence, completedFence);
        }
        m_state->wake.notify_all();
    }

    bool ResidencyManager::SetBudget(ResourceClass resourceClass, std::size_t bytes) noexcept
    {
        if (!m_state || !IsValidClass(resourceClass)) return false;
        {
            std::lock_guard lock(m_state->mutex);
            m_state->budgets[Index(resourceClass)] = bytes;
        }
        m_state->wake.notify_all();
        return true;
    }

    std::size_t ResidencyManager::Budget(ResourceClass resourceClass) const noexcept
    {
        if (!m_state || !IsValidClass(resourceClass)) return 0;
        std::lock_guard lock(m_state->mutex);
        return m_state->budgets[Index(resourceClass)];
    }

    std::size_t ResidencyManager::ResidentBytes(ResourceClass resourceClass) const noexcept
    {
        if (!m_state || !IsValidClass(resourceClass)) return 0;
        std::lock_guard lock(m_state->mutex);
        return m_state->residentBytes[Index(resourceClass)];
    }

    ResidencySnapshot ResidencyManager::Snapshot(GpuResourceId id) const
    {
        if (!m_state) return {};
        std::lock_guard lock(m_state->mutex);
        const auto it = m_state->resources.find(id);
        if (it == m_state->resources.end()) return {};
        const auto& record = it->second;
        return {id, record.description.resourceClass, record.state, record.description.gpuBytes,
            record.description.priority, record.generation, record.lastUseFence,
            record.activeLeases, record.lastError};
    }

    std::vector<ResidencySnapshot> ResidencyManager::SnapshotAll() const
    {
        if (!m_state) return {};
        std::lock_guard lock(m_state->mutex);
        std::vector<ResidencySnapshot> result;
        result.reserve(m_state->resources.size());
        for (const auto& entry : m_state->resources)
        {
            const auto& record = entry.second;
            result.push_back({entry.first, record.description.resourceClass, record.state,
                record.description.gpuBytes, record.description.priority, record.generation,
                record.lastUseFence, record.activeLeases, record.lastError});
        }
        std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
        return result;
    }

    void ResidencyManager::Shutdown() noexcept
    {
        if (!m_worker || !m_state) return;
        m_worker->Stop();
        m_worker.reset();

        struct RetireRequest
        {
            GpuResourceId id{};
            std::uint64_t generation{};
            std::uint64_t fence{};
            ResourceClass resourceClass{ResourceClass::Other};
            std::size_t bytes{};
        };

        const auto state = m_state;
        std::vector<RetireRequest> retire;
        {
            std::unique_lock lock(state->mutex);
            state->operationsDrained.wait(lock, [&] { return state->activeOperations == 0; });
            // Leases represent active CPU-side use. Callers must release them before shutdown.
            state->wake.wait(lock, [&]
            {
                return std::all_of(state->resources.begin(), state->resources.end(),
                    [](const auto& entry) { return entry.second.activeLeases == 0; });
            });
            for (auto& entry : state->resources)
            {
                auto& record = entry.second;
                if (record.state != ResidencyState::Resident) continue;
                record.state = ResidencyState::Evicting;
                ++state->activeOperations;
                retire.push_back({entry.first, record.generation, record.lastUseFence,
                    record.description.resourceClass, record.description.gpuBytes});
            }
        }

        for (const auto& request : retire)
        {
            const auto completed = std::make_shared<std::atomic_bool>(false);
            const bool accepted = state->backend->EvictAsync(request.id, request.generation,
                request.fence, [state, request, completed](bool success)
                {
                    if (completed->exchange(true)) return;
                    {
                        std::lock_guard lock(state->mutex);
                        const auto it = state->resources.find(request.id);
                        if (it != state->resources.end() && it->second.generation == request.generation &&
                            it->second.state == ResidencyState::Evicting)
                        {
                            auto& record = it->second;
                            if (success)
                            {
                                auto& used = state->residentBytes[Index(request.resourceClass)];
                                used -= std::min(used, request.bytes);
                                record.bytesReserved = false;
                                record.state = ResidencyState::Unloaded;
                            }
                            else
                            {
                                record.state = ResidencyState::Resident;
                                record.lastError = "GPU backend failed to retire resource during shutdown.";
                            }
                        }
                        if (state->activeOperations != 0) --state->activeOperations;
                        if (state->activeOperations == 0) state->operationsDrained.notify_all();
                    }
                });
            if (!accepted)
            {
                {
                    std::lock_guard lock(state->mutex);
                    const auto it = state->resources.find(request.id);
                    if (it != state->resources.end() && it->second.generation == request.generation)
                    {
                        it->second.state = ResidencyState::Resident;
                        it->second.lastError = "GPU backend rejected resource retirement during shutdown.";
                    }
                    if (state->activeOperations != 0) --state->activeOperations;
                    if (state->activeOperations == 0) state->operationsDrained.notify_all();
                }
            }
        }

        std::unique_lock lock(state->mutex);
        state->operationsDrained.wait(lock, [&] { return state->activeOperations == 0; });
        lock.unlock();
        m_state.reset();
    }
}
