#pragma once

#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    enum class AdditiveLoadState : std::uint8_t
    {
        Queued, Loading, ReadyToCommit, Loaded, Failed, Cancelled
    };

    struct AdditiveLoadStatus
    {
        std::uint64_t requestId = 0;
        AdditiveLoadState state = AdditiveLoadState::Queued;
        float progress = 0.0f;
        std::filesystem::path path;
        std::string error;
    };

    struct AdditiveSceneLoadedEvent
    {
        std::string sceneId;
        std::filesystem::path path;
        std::size_t entityCount = 0;
    };

    struct AdditiveSceneUnloadedEvent
    {
        std::string sceneId;
        std::size_t removedEntityCount = 0;
    };

    struct AdditiveSceneInfo
    {
        std::string id;
        std::wstring name;
        std::filesystem::path path;
        std::size_t entityCount = 0;
        std::size_t rootEntityCount = 0;
    };

    // Composes independently parsed scene files into the active scene's ECS world.
    // Source entity IDs are remapped, component data is copied, and hierarchy is
    // reconstructed. Removing a layer only removes entities owned by that layer.
    class AdditiveSceneManager final
    {
    public:
        explicit AdditiveSceneManager(SceneManager& scenes,
            std::size_t maximumLayers = 128) noexcept
            : m_scenes(scenes), m_maximumLayers(maximumLayers) {}

        AdditiveSceneManager(const AdditiveSceneManager&) = delete;
        AdditiveSceneManager& operator=(const AdditiveSceneManager&) = delete;

        [[nodiscard]] bool AddScene(Scene&& source,
            const std::filesystem::path& path = {}, std::string* error = nullptr)
        {
            if (!SynchronizeBase(error)) return false;
            Scene* base = m_scenes.GetCurrentScene();
            if (!base) return Fail(error, "Additive loading requires an active base scene.");
            if (source.id.empty()) return Fail(error, "The additive scene has no stable scene ID.");
            if (source.id == base->id || m_layers.find(source.id) != m_layers.end())
                return Fail(error, "The scene is already present in the active composition.");
            if (m_layers.size() >= m_maximumLayers)
                return Fail(error, "The configured maximum number of additive scenes was reached.");

            Layer layer;
            layer.info = {source.id, source.name, path, source.world.EntityCount(), 0};
            layer.sourceToTarget.reserve(source.world.EntityCount());
            layer.ownedEntities.reserve(source.world.EntityCount());

            World& destination = base->world;
            try
            {
                destination.ReserveEntities(destination.EntityCount() + source.world.EntityCount());

                // Create all destination identities first so forward parent references
                // can be resolved in a second pass.
                for (const Entity& entity : source.world.GetEntities())
                {
                    const EntityId targetId = destination.CreateEntity(
                        entity.name, 0);
                    Entity* target = destination.FindEntity(targetId);
                    if (!target) throw std::runtime_error("Could not create an additive entity.");
                    target->enabled = entity.enabled;
                    layer.sourceToTarget.emplace(entity.id, targetId);
                    layer.ownedEntities.push_back(targetId);
                }

                // Copy every registered component. World performs a complete
                // copyability preflight for each entity before copying its pools.
                for (const Entity& entity : source.world.GetEntities())
                {
                    const EntityId targetId = layer.sourceToTarget.at(entity.id);
                    if (!source.world.CopyEntityComponentsTo(entity.id, destination, targetId))
                        throw std::runtime_error("An additive entity contains a component that cannot be copied.");
                    Entity* target = destination.FindEntity(targetId);
                    if (target) target->enabled = entity.enabled;
                }

                for (const Entity& entity : source.world.GetEntities())
                {
                    const EntityId sourceParent = source.world.GetParent(entity.id);
                    if (sourceParent == 0)
                    {
                        layer.rootEntities.push_back(layer.sourceToTarget.at(entity.id));
                        continue;
                    }
                    const auto parent = layer.sourceToTarget.find(sourceParent);
                    if (parent == layer.sourceToTarget.end() ||
                        !destination.SetParent(layer.sourceToTarget.at(entity.id), parent->second))
                        throw std::runtime_error("Could not reconstruct the additive scene hierarchy.");
                }

                layer.info.rootEntityCount = layer.rootEntities.size();
                const std::string sceneId = layer.info.id;
                const auto entityCount = layer.info.entityCount;
                m_layers.emplace(sceneId, std::move(layer));
                Publish(AdditiveSceneLoadedEvent{sceneId, path, entityCount});
                ClearError(error);
                return true;
            }
            catch (const std::exception& exception)
            {
                RollbackLayer(destination, layer);
                return Fail(error, exception.what());
            }
            catch (...)
            {
                RollbackLayer(destination, layer);
                return Fail(error, "Unknown failure while composing an additive scene.");
            }
        }

        [[nodiscard]] bool RemoveScene(const std::string& sceneId,
            std::string* error = nullptr)
        {
            if (!SynchronizeBase(error)) return false;
            const auto found = m_layers.find(sceneId);
            if (found == m_layers.end())
                return Fail(error, "The requested additive scene is not loaded.");
            Scene* base = m_scenes.GetCurrentScene();
            if (!base) return Fail(error, "The base scene is no longer active.");

            const std::size_t removed = found->second.ownedEntities.size();
            // Destroying each root recursively removes its descendants. The
            // fallback loop handles any malformed/orphaned entity defensively.
            for (const EntityId root : found->second.rootEntities)
                (void)base->world.DestroyEntity(root);
            for (const EntityId id : found->second.ownedEntities)
                if (base->world.FindEntity(id)) (void)base->world.DestroyEntity(id);

            m_layers.erase(found);
            Publish(AdditiveSceneUnloadedEvent{sceneId, removed});
            ClearError(error);
            return true;
        }

        [[nodiscard]] bool ResolveEntityId(const std::string& sceneId,
            EntityId sourceEntityId, EntityId& mergedEntityId)
        {
            if (!SynchronizeBase(nullptr)) return false;
            const auto layer = m_layers.find(sceneId);
            if (layer == m_layers.end()) return false;
            const auto entity = layer->second.sourceToTarget.find(sourceEntityId);
            if (entity == layer->second.sourceToTarget.end()) return false;
            mergedEntityId = entity->second;
            return true;
        }

        [[nodiscard]] bool Contains(const std::string& sceneId)
        {
            (void)SynchronizeBase(nullptr);
            return m_layers.find(sceneId) != m_layers.end();
        }

        [[nodiscard]] std::size_t LayerCount()
        {
            (void)SynchronizeBase(nullptr);
            return m_layers.size();
        }

        [[nodiscard]] std::vector<AdditiveSceneInfo> ListScenes()
        {
            (void)SynchronizeBase(nullptr);
            std::vector<AdditiveSceneInfo> result;
            result.reserve(m_layers.size());
            for (const auto& [id, layer] : m_layers)
            {
                (void)id;
                result.push_back(layer.info);
            }
            return result;
        }

        [[nodiscard]] std::size_t EntityCount()
        {
            (void)SynchronizeBase(nullptr);
            std::size_t count = 0;
            for (const auto& [id, layer] : m_layers)
            {
                (void)id;
                count += layer.ownedEntities.size();
            }
            return count;
        }

        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }

    private:
        struct Layer
        {
            AdditiveSceneInfo info;
            std::unordered_map<EntityId, EntityId> sourceToTarget;
            std::vector<EntityId> ownedEntities;
            std::vector<EntityId> rootEntities;
        };

        [[nodiscard]] bool SynchronizeBase(std::string* error)
        {
            const auto currentThread = std::this_thread::get_id();
            if (m_ownerThread == std::thread::id{}) m_ownerThread = currentThread;
            else if (m_ownerThread != currentThread)
                return Fail(error, "AdditiveSceneManager mutations and queries must run on its owning thread.");

            Scene* current = m_scenes.GetCurrentScene();
            const std::string currentId = current ? current->id : std::string{};
            const auto generation = m_scenes.GetGeneration();
            if (m_baseGeneration == 0)
            {
                m_baseGeneration = generation;
                m_baseSceneId = currentId;
                return true;
            }
            if (generation != m_baseGeneration || currentId != m_baseSceneId)
            {
                // SceneManager replaced/closed the base scene. Its World has already
                // been destroyed, so layer entity handles are no longer valid.
                m_layers.clear();
                m_baseGeneration = generation;
                m_baseSceneId = currentId;
            }
            if (!current) return Fail(error, "No active base scene is available.");
            return true;
        }

        static void RollbackLayer(World& destination, const Layer& layer) noexcept
        {
            for (const EntityId id : layer.rootEntities)
                (void)destination.DestroyEntity(id);
            for (const EntityId id : layer.ownedEntities)
                if (destination.FindEntity(id)) (void)destination.DestroyEntity(id);
        }

        template<class Event> void Publish(const Event& event) const noexcept
        {
            try
            {
                if (const Scene* scene = m_scenes.GetCurrentScene())
                    scene->world.PublishEvent(event);
            }
            catch (...) {}
        }

        bool Fail(std::string* error, std::string message) noexcept
        {
            m_lastError = std::move(message);
            if (error) *error = m_lastError;
            return false;
        }

        void ClearError(std::string* error) noexcept
        {
            m_lastError.clear();
            if (error) error->clear();
        }

        SceneManager& m_scenes;
        std::size_t m_maximumLayers;
        std::uint64_t m_baseGeneration = 0;
        std::thread::id m_ownerThread{};
        std::string m_baseSceneId;
        std::map<std::string, Layer> m_layers;
        std::string m_lastError;
    };

    // Loads many independent scene files on JobSystem workers and merges ready
    // candidates into AdditiveSceneManager only from the owner thread's Pump().
    class AsyncAdditiveSceneLoader final
    {
    public:
        explicit AsyncAdditiveSceneLoader(Core::JobSystem& jobs) noexcept : m_jobs(jobs) {}
        ~AsyncAdditiveSceneLoader() { CancelAll(); }

        AsyncAdditiveSceneLoader(const AsyncAdditiveSceneLoader&) = delete;
        AsyncAdditiveSceneLoader& operator=(const AsyncAdditiveSceneLoader&) = delete;

        [[nodiscard]] std::uint64_t Request(const std::filesystem::path& path)
        {
            if (path.empty()) throw std::invalid_argument("Additive scene path is empty.");
            auto request = std::make_shared<RequestRecord>();
            request->id = m_nextId.fetch_add(1, std::memory_order_relaxed);
            request->path = path;
            {
                std::scoped_lock lock(m_mutex);
                m_requests.emplace(request->id, request);
            }
            try
            {
                request->work = m_jobs.Submit(Core::JobPriority::High,
                    [request, path]() -> LoadResult
                    {
                        {
                            std::scoped_lock commitLock(request->commitMutex);
                            if (request->cancelled.load(std::memory_order_acquire))
                                return {nullptr, "Cancelled"};
                            request->state.store(AdditiveLoadState::Loading, std::memory_order_release);
                        }
                        request->progress.store(0.1f, std::memory_order_release);
                        auto candidate = std::make_unique<Scene>();
                        if (!SceneSerializer::Load(*candidate, path))
                            return {nullptr, "Scene file could not be loaded or failed validation."};
                        candidate->dirty = false;
                        request->progress.store(0.95f, std::memory_order_release);
                        {
                            std::scoped_lock commitLock(request->commitMutex);
                            if (request->cancelled.load(std::memory_order_acquire))
                                return {nullptr, "Cancelled"};
                            request->state.store(AdditiveLoadState::ReadyToCommit, std::memory_order_release);
                        }
                        return {std::move(candidate), {}};
                    });
            }
            catch (...)
            {
                std::scoped_lock lock(m_mutex);
                m_requests.erase(request->id);
                throw;
            }
            return request->id;
        }

        [[nodiscard]] bool Cancel(std::uint64_t requestId) noexcept
        {
            const auto request = Find(requestId);
            if (!request) return false;
            std::scoped_lock lock(request->commitMutex);
            const auto state = request->state.load(std::memory_order_acquire);
            if (state == AdditiveLoadState::Loaded || state == AdditiveLoadState::Failed ||
                state == AdditiveLoadState::Cancelled) return false;
            request->cancelled.store(true, std::memory_order_release);
            request->state.store(AdditiveLoadState::Cancelled, std::memory_order_release);
            return true;
        }

        void CancelAll() noexcept
        {
            std::scoped_lock lock(m_mutex);
            for (const auto& [id, request] : m_requests)
            {
                (void)id;
                std::scoped_lock commitLock(request->commitMutex);
                const auto state = request->state.load(std::memory_order_acquire);
                if (state != AdditiveLoadState::Loaded && state != AdditiveLoadState::Failed)
                {
                    request->cancelled.store(true, std::memory_order_release);
                    request->state.store(AdditiveLoadState::Cancelled, std::memory_order_release);
                }
            }
        }

        [[nodiscard]] std::size_t Pump(AdditiveSceneManager& manager,
            std::size_t maxCommits = 4)
        {
            if (maxCommits == 0) return 0;
            std::scoped_lock pumpLock(m_pumpMutex);
            const auto thread = std::this_thread::get_id();
            if (m_ownerThread == std::thread::id{}) m_ownerThread = thread;
            else if (m_ownerThread != thread)
                throw std::logic_error("AsyncAdditiveSceneLoader::Pump must run on its owning thread.");

            std::vector<std::shared_ptr<RequestRecord>> requests;
            {
                std::scoped_lock lock(m_mutex);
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
                if (request->state.load(std::memory_order_acquire) == AdditiveLoadState::Cancelled ||
                    !request->work.valid() ||
                    request->work.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                    continue;

                LoadResult result;
                try { result = request->work.get(); }
                catch (const std::exception& exception)
                {
                    SetError(*request, exception.what());
                    request->state.store(AdditiveLoadState::Failed, std::memory_order_release);
                    continue;
                }
                catch (...)
                {
                    SetError(*request, "Unknown worker failure while loading additive scene.");
                    request->state.store(AdditiveLoadState::Failed, std::memory_order_release);
                    continue;
                }

                std::scoped_lock commitLock(request->commitMutex);
                if (request->cancelled.load(std::memory_order_acquire) || !result.scene)
                {
                    if (!request->cancelled.load(std::memory_order_acquire))
                    {
                        SetError(*request, result.error.empty() ? "No scene candidate was produced." : result.error);
                        request->state.store(AdditiveLoadState::Failed, std::memory_order_release);
                    }
                    else request->state.store(AdditiveLoadState::Cancelled, std::memory_order_release);
                    continue;
                }

                std::string error;
                if (!manager.AddScene(std::move(*result.scene), request->path, &error))
                {
                    SetError(*request, error);
                    request->state.store(AdditiveLoadState::Failed, std::memory_order_release);
                    continue;
                }
                request->progress.store(1.0f, std::memory_order_release);
                request->state.store(AdditiveLoadState::Loaded, std::memory_order_release);
                ++committed;
            }
            return committed;
        }

        [[nodiscard]] bool GetStatus(std::uint64_t requestId, AdditiveLoadStatus& status) const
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
            std::scoped_lock lock(m_mutex);
            std::size_t count = 0;
            for (const auto& [id, request] : m_requests)
            {
                (void)id;
                const auto state = request->state.load(std::memory_order_acquire);
                if (state == AdditiveLoadState::Queued || state == AdditiveLoadState::Loading ||
                    state == AdditiveLoadState::ReadyToCommit) ++count;
            }
            return count;
        }

        [[nodiscard]] bool Forget(std::uint64_t requestId)
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_requests.find(requestId);
            if (found == m_requests.end()) return false;
            const auto state = found->second->state.load(std::memory_order_acquire);
            if (state != AdditiveLoadState::Loaded && state != AdditiveLoadState::Failed &&
                state != AdditiveLoadState::Cancelled) return false;
            m_requests.erase(found);
            return true;
        }

    private:
        struct LoadResult
        {
            std::unique_ptr<Scene> scene;
            std::string error;
        };
        struct RequestRecord
        {
            std::uint64_t id = 0;
            std::filesystem::path path;
            std::atomic<AdditiveLoadState> state{AdditiveLoadState::Queued};
            std::atomic<float> progress{0.0f};
            std::atomic<bool> cancelled{false};
            mutable std::mutex errorMutex;
            std::mutex commitMutex;
            std::string error;
            std::future<LoadResult> work;
        };

        [[nodiscard]] std::shared_ptr<RequestRecord> Find(std::uint64_t id) const noexcept
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_requests.find(id);
            return found == m_requests.end() ? nullptr : found->second;
        }
        static void SetError(RequestRecord& request, std::string error)
        {
            std::scoped_lock lock(request.errorMutex);
            request.error = std::move(error);
        }

        Core::JobSystem& m_jobs;
        mutable std::mutex m_mutex;
        std::mutex m_pumpMutex;
        std::map<std::uint64_t, std::shared_ptr<RequestRecord>> m_requests;
        std::atomic<std::uint64_t> m_nextId{1};
        std::thread::id m_ownerThread{};
    };
}
