#pragma once

#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Scene/SceneInstancingSystem.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Scene/TransactionalSceneStore.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    enum class AsyncSceneSaveState : std::uint8_t
    {
        Queued, Saving, Completed, Failed, Cancelled
    };

    struct AsyncSceneSaveStatus
    {
        std::uint64_t requestId = 0;
        AsyncSceneSaveState state = AsyncSceneSaveState::Failed;
        float progress = 0.0f;
        std::filesystem::path path;
        std::string error;
    };

    // Serializes an isolated scene snapshot on JobSystem workers. The caller
    // must create the snapshot on the SceneManager owner thread; workers never
    // inspect or mutate the live World, editor state, EventBus, or renderer.
    class AsyncSceneSaver final
    {
    public:
        explicit AsyncSceneSaver(Core::JobSystem& jobs) noexcept : m_jobs(jobs) {}
        ~AsyncSceneSaver() { CancelQueued(); }

        AsyncSceneSaver(const AsyncSceneSaver&) = delete;
        AsyncSceneSaver& operator=(const AsyncSceneSaver&) = delete;

        // Clone a consistent scene on its owner thread. World is intentionally
        // non-copyable, so cloning uses the engine's component-aware instancing
        // path and rejects non-copyable components rather than silently omitting them.
        [[nodiscard]] static std::unique_ptr<Scene> CreateSnapshot(
            const Scene& source, std::string* error = nullptr)
        {
            SceneInstancingSystem cloner;
            std::string instanceId;
            if (!cloner.Instantiate(source, instanceId, error))
                return nullptr;

            Scene* instance = cloner.GetInstance(instanceId);
            if (!instance)
            {
                if (error) *error = "Scene snapshot instance could not be resolved.";
                return nullptr;
            }

            auto snapshot = std::make_unique<Scene>(std::move(*instance));
            (void)cloner.DestroyInstance(instanceId);
            snapshot->id = source.id;
            snapshot->name = source.name;
            snapshot->dirty = false;
            snapshot->world.SetEventBus(nullptr);
            if (error) error->clear();
            return snapshot;
        }

        // Ownership transfer is deliberate: once submitted, the snapshot is
        // immutable to the caller and exclusively owned by this save request.
        [[nodiscard]] std::uint64_t Request(
            std::unique_ptr<Scene> snapshot, const std::filesystem::path& path)
        {
            if (!snapshot) throw std::invalid_argument("Asynchronous save requires a scene snapshot.");
            if (path.empty()) throw std::invalid_argument("Asynchronous save path is empty.");
            if (snapshot->id.empty()) throw std::invalid_argument("Asynchronous save snapshot has no scene identity.");

            auto request = std::make_shared<RequestRecord>();
            request->id = m_nextRequestId.fetch_add(1, std::memory_order_relaxed);
            request->path = path;
            request->snapshot = std::move(snapshot);
            request->progress.store(0.05f, std::memory_order_release);
            {
                std::scoped_lock lock(m_requestsMutex);
                m_requests.emplace(request->id, request);
            }

            try
            {
                request->work = m_jobs.Submit(Core::JobPriority::Background, [request]
                {
                    {
                        std::scoped_lock gate(request->gate);
                        if (request->cancelRequested.load(std::memory_order_acquire))
                        {
                            request->state.store(AsyncSceneSaveState::Cancelled, std::memory_order_release);
                            request->snapshot.reset();
                            return;
                        }
                        request->state.store(AsyncSceneSaveState::Saving, std::memory_order_release);
                    }

                    request->progress.store(0.15f, std::memory_order_release);
                    // SceneSerializer performs validation and an atomic temporary-
                    // file commit. A failed write leaves the previous target intact.
                    try
                    {
                        TransactionalSceneSaveReport saveReport;
                        const bool saved = TransactionalSceneStore{}.Save(*request->snapshot, request->path, &saveReport);
                        if (!saved)
                        {
                            SetError(*request, saveReport.error.empty() ? "Transactional scene save failed." : saveReport.error);
                            request->state.store(AsyncSceneSaveState::Failed, std::memory_order_release);
                            request->progress.store(0.0f, std::memory_order_release);
                        }
                        else
                        {
                            request->progress.store(1.0f, std::memory_order_release);
                            request->state.store(AsyncSceneSaveState::Completed, std::memory_order_release);
                        }
                    }
                    catch (const std::exception& exception)
                    {
                        SetError(*request, exception.what());
                        request->state.store(AsyncSceneSaveState::Failed, std::memory_order_release);
                        request->progress.store(0.0f, std::memory_order_release);
                    }
                    catch (...)
                    {
                        SetError(*request, "Unknown worker failure while saving scene.");
                        request->state.store(AsyncSceneSaveState::Failed, std::memory_order_release);
                        request->progress.store(0.0f, std::memory_order_release);
                    }
                    request->snapshot.reset();
                });
            }
            catch (...)
            {
                std::scoped_lock lock(m_requestsMutex);
                m_requests.erase(request->id);
                throw;
            }
            return request->id;
        }

        // Cancellation is accepted only before the worker enters the serializer.
        // Once Saving begins, the atomic file commit is allowed to finish.
        [[nodiscard]] bool Cancel(const std::uint64_t requestId) noexcept
        {
            const auto request = Find(requestId);
            if (!request) return false;
            std::scoped_lock gate(request->gate);
            if (request->state.load(std::memory_order_acquire) != AsyncSceneSaveState::Queued)
                return false;
            request->cancelRequested.store(true, std::memory_order_release);
            request->state.store(AsyncSceneSaveState::Cancelled, std::memory_order_release);
            request->snapshot.reset();
            return true;
        }

        void CancelQueued() noexcept
        {
            // No temporary allocation is needed during destruction. The worker
            // never acquires m_requestsMutex, so registry -> request gate is safe.
            std::scoped_lock registryLock(m_requestsMutex);
            for (const auto& [id, request] : m_requests)
            {
                (void)id;
                std::scoped_lock gate(request->gate);
                if (request->state.load(std::memory_order_acquire) == AsyncSceneSaveState::Queued)
                {
                    request->cancelRequested.store(true, std::memory_order_release);
                    request->state.store(AsyncSceneSaveState::Cancelled, std::memory_order_release);
                    request->snapshot.reset();
                }
            }
        }

        [[nodiscard]] bool GetStatus(const std::uint64_t requestId,
            AsyncSceneSaveStatus& status) const
        {
            const auto request = Find(requestId);
            if (!request) return false;
            status.requestId = request->id;
            status.state = request->state.load(std::memory_order_acquire);
            status.progress = request->progress.load(std::memory_order_acquire);
            status.path = request->path;
            {
                std::scoped_lock lock(request->errorMutex);
                status.error = request->error;
            }
            return true;
        }

        [[nodiscard]] std::size_t PendingCount() const noexcept
        {
            std::scoped_lock lock(m_requestsMutex);
            std::size_t count = 0;
            for (const auto& [id, request] : m_requests)
            {
                (void)id;
                const auto state = request->state.load(std::memory_order_acquire);
                if (state == AsyncSceneSaveState::Queued || state == AsyncSceneSaveState::Saving)
                    ++count;
            }
            return count;
        }

        [[nodiscard]] bool Forget(const std::uint64_t requestId)
        {
            std::scoped_lock lock(m_requestsMutex);
            const auto found = m_requests.find(requestId);
            if (found == m_requests.end()) return false;
            const auto state = found->second->state.load(std::memory_order_acquire);
            if (state != AsyncSceneSaveState::Completed &&
                state != AsyncSceneSaveState::Failed &&
                state != AsyncSceneSaveState::Cancelled)
                return false;
            if (found->second->work.valid() &&
                found->second->work.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return false;
            m_requests.erase(found);
            return true;
        }

    private:
        struct RequestRecord
        {
            std::uint64_t id = 0;
            std::filesystem::path path;
            std::unique_ptr<Scene> snapshot;
            std::atomic<AsyncSceneSaveState> state{AsyncSceneSaveState::Queued};
            std::atomic<float> progress{0.0f};
            std::atomic<bool> cancelRequested{false};
            mutable std::mutex errorMutex;
            std::mutex gate;
            std::string error;
            std::future<void> work;
        };

        [[nodiscard]] std::shared_ptr<RequestRecord> Find(
            const std::uint64_t requestId) const noexcept
        {
            std::scoped_lock lock(m_requestsMutex);
            const auto found = m_requests.find(requestId);
            return found == m_requests.end() ? nullptr : found->second;
        }

        static void SetError(RequestRecord& request, std::string error)
        {
            std::scoped_lock lock(request.errorMutex);
            request.error = std::move(error);
        }

        Core::JobSystem& m_jobs;
        mutable std::mutex m_requestsMutex;
        std::map<std::uint64_t, std::shared_ptr<RequestRecord>> m_requests;
        std::atomic<std::uint64_t> m_nextRequestId{1};
    };
}
