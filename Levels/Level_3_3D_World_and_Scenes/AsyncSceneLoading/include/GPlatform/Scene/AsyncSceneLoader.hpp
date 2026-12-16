#pragma once

#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace GPlatform::Scene
{
    enum class AsyncSceneLoadState : std::uint8_t
    {
        Queued,
        Loading,
        ReadyToCommit,
        Committing,
        Active,
        Failed,
        Cancelled
    };

    struct AsyncSceneLoadStatus
    {
        std::uint64_t requestId = 0;
        AsyncSceneLoadState state = AsyncSceneLoadState::Failed;
        float progress = 0.0f;
        std::filesystem::path path;
        std::string error;
    };

    // Scene files are parsed and validated by the existing JobSystem workers.
    // Only Pump() may publish a candidate into SceneManager, and it must run on
    // the editor/runtime owner thread. Worker tasks never access the live scene.
    class AsyncSceneLoader final
    {
    public:
        explicit AsyncSceneLoader(Core::JobSystem& jobs) noexcept : m_jobs(jobs) {}
        ~AsyncSceneLoader() { CancelAll(); }

        AsyncSceneLoader(const AsyncSceneLoader&) = delete;
        AsyncSceneLoader& operator=(const AsyncSceneLoader&) = delete;

        [[nodiscard]] std::uint64_t Request(const std::filesystem::path& path)
        {
            if (path.empty())
                throw std::invalid_argument("Asynchronous scene load path is empty.");

            auto request = std::make_shared<RequestRecord>();
            request->id = m_nextRequestId.fetch_add(1, std::memory_order_relaxed);
            request->path = path;
            request->progress.store(0.02f, std::memory_order_release);

            {
                std::scoped_lock lock(m_requestsMutex);
                m_requests.emplace(request->id, request);
            }

            try
            {
                request->work = m_jobs.Submit(Core::JobPriority::High,
                    [request, path]() -> LoadResult
                    {
                        {
                            std::scoped_lock commitLock(request->commitMutex);
                            if (request->cancelRequested.load(std::memory_order_acquire))
                            {
                                request->state.store(AsyncSceneLoadState::Cancelled, std::memory_order_release);
                                return LoadResult{nullptr, {}, true};
                            }
                            request->state.store(AsyncSceneLoadState::Loading, std::memory_order_release);
                        }
                        request->progress.store(0.10f, std::memory_order_release);

                        auto candidate = std::make_unique<Scene>();
                        const bool loaded = SceneSerializer::Load(*candidate, path);
                        if (!loaded)
                            return LoadResult{nullptr,
                                "Scene file could not be loaded or failed validation.", false};

                        request->progress.store(0.90f, std::memory_order_release);
                        candidate->dirty = false;
                        {
                            std::scoped_lock commitLock(request->commitMutex);
                            if (request->cancelRequested.load(std::memory_order_acquire))
                            {
                                request->state.store(AsyncSceneLoadState::Cancelled, std::memory_order_release);
                                return LoadResult{nullptr, {}, true};
                            }
                            request->state.store(AsyncSceneLoadState::ReadyToCommit,
                                std::memory_order_release);
                        }
                        request->progress.store(0.95f, std::memory_order_release);
                        return LoadResult{std::move(candidate), {}, false};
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

        [[nodiscard]] bool Cancel(const std::uint64_t requestId) noexcept
        {
            const auto request = Find(requestId);
            if (!request) return false;
            std::scoped_lock commitLock(request->commitMutex);
            const auto state = request->state.load(std::memory_order_acquire);
            if (state == AsyncSceneLoadState::Committing ||
                state == AsyncSceneLoadState::Active ||
                state == AsyncSceneLoadState::Failed ||
                state == AsyncSceneLoadState::Cancelled)
                return false;
            request->cancelRequested.store(true, std::memory_order_release);
            request->state.store(AsyncSceneLoadState::Cancelled, std::memory_order_release);
            return true;
        }

        void CancelAll() noexcept
        {
            // Shutdown cancellation is cooperative and must not acquire a request's
            // commit lock while holding the registry lock (callbacks may query status).
            std::scoped_lock lock(m_requestsMutex);
            for (const auto& [id, request] : m_requests)
            {
                (void)id;
                request->cancelRequested.store(true, std::memory_order_release);
            }
        }

        [[nodiscard]] std::size_t Pump(SceneManager& manager,
            const std::size_t maxCommits = 1)
        {
            if (maxCommits == 0) return 0;
            std::scoped_lock pumpLock(m_pumpMutex);
            const auto currentThread = std::this_thread::get_id();
            if (m_ownerThread == std::thread::id{})
                m_ownerThread = currentThread;
            else if (m_ownerThread != currentThread)
                throw std::logic_error("AsyncSceneLoader::Pump must run on its owning thread.");

            std::vector<std::shared_ptr<RequestRecord>> requests;
            {
                std::scoped_lock lock(m_requestsMutex);
                requests.reserve(m_requests.size());
                for (const auto& [id, request] : m_requests)
                {
                    (void)id;
                    requests.push_back(request);
                }
            }

            std::size_t committed = 0;
            for (const auto& request : requests)
            {
                if (committed >= maxCommits) break;
                if (request->state.load(std::memory_order_acquire) ==
                    AsyncSceneLoadState::Cancelled)
                    continue;
                if (!request->work.valid() ||
                    request->work.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                    continue;

                LoadResult result;
                try
                {
                    result = request->work.get();
                }
                catch (const std::exception& exception)
                {
                    std::scoped_lock commitLock(request->commitMutex);
                    if (request->cancelRequested.load(std::memory_order_acquire))
                        request->state.store(AsyncSceneLoadState::Cancelled, std::memory_order_release);
                    else
                    {
                        SetError(*request, exception.what());
                        request->state.store(AsyncSceneLoadState::Failed, std::memory_order_release);
                    }
                    continue;
                }
                catch (...)
                {
                    std::scoped_lock commitLock(request->commitMutex);
                    if (request->cancelRequested.load(std::memory_order_acquire))
                        request->state.store(AsyncSceneLoadState::Cancelled, std::memory_order_release);
                    else
                    {
                        SetError(*request, "Unknown worker failure while loading scene.");
                        request->state.store(AsyncSceneLoadState::Failed, std::memory_order_release);
                    }
                    continue;
                }

                {
                    std::scoped_lock commitLock(request->commitMutex);
                    if (result.cancelled || request->cancelRequested.load(std::memory_order_acquire))
                    {
                        request->state.store(AsyncSceneLoadState::Cancelled, std::memory_order_release);
                        continue;
                    }
                    if (!result.candidate)
                    {
                        SetError(*request, result.error.empty()
                            ? "Scene loading produced no candidate." : result.error);
                        request->state.store(AsyncSceneLoadState::Failed, std::memory_order_release);
                        continue;
                    }
                    // Reserve the commit before releasing the lock. Cancel() now
                    // rejects this request, while EventBus callbacks remain free
                    // to query loader state during SceneManager activation.
                    request->state.store(AsyncSceneLoadState::Committing, std::memory_order_release);
                }

                const bool activated = manager.ActivateLoadedScene(
                    std::move(*result.candidate), request->path);
                {
                    std::scoped_lock commitLock(request->commitMutex);
                    if (!activated)
                    {
                        SetError(*request, manager.LastError().empty()
                            ? "SceneManager rejected the loaded scene." : manager.LastError());
                        request->state.store(AsyncSceneLoadState::Failed, std::memory_order_release);
                        continue;
                    }
                    request->progress.store(1.0f, std::memory_order_release);
                    request->state.store(AsyncSceneLoadState::Active, std::memory_order_release);
                }
                ++committed;
            }
            return committed;
        }

        [[nodiscard]] bool GetStatus(const std::uint64_t requestId,
            AsyncSceneLoadStatus& status) const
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
                if (state == AsyncSceneLoadState::Queued ||
                    state == AsyncSceneLoadState::Loading ||
                    state == AsyncSceneLoadState::ReadyToCommit)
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
            if (state != AsyncSceneLoadState::Active &&
                state != AsyncSceneLoadState::Failed &&
                state != AsyncSceneLoadState::Cancelled)
                return false;
            m_requests.erase(found);
            return true;
        }

    private:
        struct LoadResult
        {
            std::unique_ptr<Scene> candidate;
            std::string error;
            bool cancelled = false;
        };

        struct RequestRecord
        {
            std::uint64_t id = 0;
            std::filesystem::path path;
            std::atomic<AsyncSceneLoadState> state{AsyncSceneLoadState::Queued};
            std::atomic<float> progress{0.0f};
            std::atomic<bool> cancelRequested{false};
            mutable std::mutex errorMutex;
            std::mutex commitMutex;
            std::string error;
            std::future<LoadResult> work;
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
        std::mutex m_pumpMutex;
        std::thread::id m_ownerThread{};
    };
}
