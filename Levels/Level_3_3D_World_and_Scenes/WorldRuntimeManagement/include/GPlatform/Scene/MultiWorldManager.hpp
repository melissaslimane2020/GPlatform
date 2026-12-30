#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Scene/WorldLifecycleManager.hpp"
#include "GPlatform/Scene/WorldRuntimeIsolation.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct ManagedWorldCreatedEvent { std::string id; std::string name; std::uint64_t runtimeWorldId = 0; };
    struct ManagedWorldDestroyedEvent { std::string id; std::uint64_t runtimeWorldId = 0; };
    struct ManagedWorldActivatedEvent { std::string previousId; std::string currentId; };
    struct ManagedWorldTickFailedEvent { std::string id; std::string reason; };

    struct ManagedWorldInfo
    {
        std::string id;
        std::string name;
        WorldLifecycleState state = WorldLifecycleState::Empty;
        std::uint64_t generation = 0;
        float timeScale = 1.0f;
        bool tickingEnabled = true;
        std::size_t entityCount = 0;
        std::size_t systemCount = 0;
    };

    struct MultiWorldStats
    {
        std::size_t totalWorlds = 0;
        std::size_t runningWorlds = 0;
        std::size_t pausedWorlds = 0;
        std::size_t readyWorlds = 0;
        std::size_t failedWorlds = 0;
        std::size_t totalEntities = 0;
        std::size_t totalSystems = 0;
    };

    // Owns independent lifecycle/scheduler/ECS instances. A world is addressed by
    // a stable caller-supplied ID; no entity or system state is shared implicitly.
    // All mutation and ticking are single-thread-affine, matching World/Scheduler.
    class MultiWorldManager final
    {
    public:
        explicit MultiWorldManager(Core::EventBus* events = nullptr,
            std::size_t maximumWorlds = 64) noexcept
            : m_events(events), m_maximumWorlds(maximumWorlds) {}

        MultiWorldManager(const MultiWorldManager&) = delete;
        MultiWorldManager& operator=(const MultiWorldManager&) = delete;

        [[nodiscard]] bool CreateWorld(std::string id, std::string name,
            std::string* error = nullptr)
        {
            if (m_isTicking) return Fail(error, "Worlds cannot be created during a multi-world tick.");
            if (id.empty()) return Fail(error, "World ID cannot be empty.");
            if (m_worlds.find(id) != m_worlds.end())
                return Fail(error, "A world with this ID already exists.");
            if (m_maximumWorlds == 0 || m_worlds.size() >= m_maximumWorlds)
                return Fail(error, "The configured maximum number of worlds has been reached.");

            try
            {
                auto worldEvents = std::make_unique<Core::EventBus>();
                auto lifecycle = std::make_unique<WorldLifecycleManager>(worldEvents.get());
                if (!lifecycle->Create(error)) return false;
                if (!m_runtimeIsolation.RegisterWorld(*lifecycle))
                    return Fail(error, "Could not create the world runtime isolation partition.");
                Entry entry;
                entry.name = name.empty() ? id : std::move(name);
                entry.eventBus = std::move(worldEvents);
                entry.lifecycle = std::move(lifecycle);
                const std::string createdId = id;
                const std::string createdName = entry.name;
                const std::uint64_t runtimeWorldId = entry.lifecycle->GetWorld()->GetWorldId();
                m_worlds.emplace(id, std::move(entry));
                const std::string previousActive = m_activeWorld;
                if (m_activeWorld.empty()) m_activeWorld = id;
                PublishManagerEvent(ManagedWorldCreatedEvent{createdId, createdName, runtimeWorldId});
                if (previousActive != m_activeWorld)
                    PublishManagerEvent(ManagedWorldActivatedEvent{previousActive, m_activeWorld});
                ClearError();
                return true;
            }
            catch (const std::exception& exception)
            {
                return Fail(error, exception.what());
            }
        }

        [[nodiscard]] bool InitializeWorld(const std::string& id, std::string* error = nullptr)
        {
            Entry* entry = Find(id);
            if (!entry) return Fail(error, "World ID was not found.");
            try
            {
                if (!m_runtimeIsolation.Initialize(*entry->lifecycle, error)) return false;
            }
            catch (const std::exception& exception)
            {
                return Fail(error, exception.what());
            }
            ClearError();
            return true;
        }

        [[nodiscard]] bool StartWorld(const std::string& id, std::string* error = nullptr)
        {
            Entry* entry = Find(id);
            if (!entry) return Fail(error, "World ID was not found.");
            if (!entry->lifecycle->Start()) return Fail(error, entry->lifecycle->LastError());
            ClearError();
            return true;
        }

        [[nodiscard]] bool PauseWorld(const std::string& id, std::string* error = nullptr)
        {
            Entry* entry = Find(id);
            if (!entry) return Fail(error, "World ID was not found.");
            if (!entry->lifecycle->Pause()) return Fail(error, entry->lifecycle->LastError());
            ClearError();
            return true;
        }

        [[nodiscard]] bool ResumeWorld(const std::string& id, std::string* error = nullptr)
        {
            Entry* entry = Find(id);
            if (!entry) return Fail(error, "World ID was not found.");
            if (!entry->lifecycle->Resume()) return Fail(error, entry->lifecycle->LastError());
            ClearError();
            return true;
        }

        [[nodiscard]] bool StopWorld(const std::string& id, std::string* error = nullptr)
        {
            Entry* entry = Find(id);
            if (!entry) return Fail(error, "World ID was not found.");
            if (!m_runtimeIsolation.Stop(*entry->lifecycle))
                return Fail(error, entry->lifecycle->LastError());
            ClearError();
            return true;
        }

        [[nodiscard]] bool ResetWorld(const std::string& id, std::string* error = nullptr)
        {
            if (m_isTicking) return Fail(error, "Worlds cannot be reset during a multi-world tick.");
            Entry* entry = Find(id);
            if (!entry) return Fail(error, "World ID was not found.");
            const auto previousWorldId = entry->lifecycle->GetWorld()
                ? entry->lifecycle->GetWorld()->GetWorldId() : 0;
            if (!m_runtimeIsolation.Shutdown(*entry->lifecycle))
                return Fail(error, entry->lifecycle->LastError());
            m_runtimeIsolation.UnregisterWorld(previousWorldId);
            if (!entry->lifecycle->Create(error)) return false;
            if (!m_runtimeIsolation.RegisterWorld(*entry->lifecycle))
                return Fail(error, "A new runtime isolation partition could not be registered after reset.");
            try
            {
                if (!m_runtimeIsolation.Initialize(*entry->lifecycle, error)) return false;
            }
            catch (const std::exception& exception)
            {
                return Fail(error, exception.what());
            }
            ClearError();
            return true;
        }

        [[nodiscard]] bool TickWorld(const std::string& id, float deltaSeconds,
            std::string* error = nullptr)
        {
            if (m_isTicking) return Fail(error, "Nested world ticking is not allowed.");
            Entry* entry = Find(id);
            if (!entry) return Fail(error, "World ID was not found.");
            if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0f)
                return Fail(error, "Delta time must be finite and non-negative.");
            if (!entry->tickingEnabled) { ClearError(); return true; }

            const float scaledDelta = deltaSeconds * entry->timeScale;
            if (!std::isfinite(scaledDelta))
                return Fail(error, "Scaled world delta time is outside the supported range.");
            m_isTicking = true;
            bool success = false;
            try
            {
                success = m_runtimeIsolation.Tick(*entry->lifecycle, scaledDelta);
            }
            catch (const std::exception& exception)
            {
                m_isTicking = false;
                return Fail(error, exception.what());
            }
            m_isTicking = false;
            if (!success) return Fail(error, entry->lifecycle->LastError());
            ClearError();
            return true;
        }

        // Ticks every Running world once. One failed world does not prevent the
        // remaining independent worlds from receiving their frame update.
        [[nodiscard]] bool TickAll(float deltaSeconds, std::string* error = nullptr)
        {
            if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0f)
                return Fail(error, "Delta time must be finite and non-negative.");
            if (m_isTicking) return Fail(error, "Nested multi-world ticking is not allowed.");

            std::vector<std::string> ids;
            ids.reserve(m_worlds.size());
            for (const auto& [id, entry] : m_worlds)
            {
                (void)entry;
                ids.push_back(id);
            }

            bool allSucceeded = true;
            std::string failures;
            m_isTicking = true;
            for (const auto& id : ids)
            {
                Entry& entry = m_worlds.at(id);
                if (!entry.tickingEnabled ||
                    entry.lifecycle->State() != WorldLifecycleState::Running) continue;
                const float scaledDelta = deltaSeconds * entry.timeScale;
                bool tickSucceeded = false;
                std::string isolationFailure;
                if (std::isfinite(scaledDelta))
                {
                    try
                    {
                        tickSucceeded = m_runtimeIsolation.Tick(*entry.lifecycle, scaledDelta);
                    }
                    catch (const std::exception& exception)
                    {
                        isolationFailure = exception.what();
                    }
                }
                if (!tickSucceeded)
                {
                    allSucceeded = false;
                    if (!failures.empty()) failures += "; ";
                    const std::string reason = !isolationFailure.empty() ? isolationFailure
                        : (std::isfinite(scaledDelta) ? entry.lifecycle->LastError() : "scaled delta time overflow");
                    failures += id + ": " + reason;
                    PublishManagerEvent(ManagedWorldTickFailedEvent{id, reason});
                }
            }
            m_isTicking = false;
            if (!allSucceeded) return Fail(error, failures);
            ClearError();
            return true;
        }

        [[nodiscard]] bool SetTimeScale(const std::string& id, float scale,
            std::string* error = nullptr)
        {
            Entry* entry = Find(id);
            if (!entry) return Fail(error, "World ID was not found.");
            if (!std::isfinite(scale) || scale < 0.0f)
                return Fail(error, "World time scale must be finite and non-negative.");
            entry->timeScale = scale;
            ClearError();
            return true;
        }

        [[nodiscard]] bool SetTickingEnabled(const std::string& id, bool enabled,
            std::string* error = nullptr)
        {
            Entry* entry = Find(id);
            if (!entry) return Fail(error, "World ID was not found.");
            entry->tickingEnabled = enabled;
            ClearError();
            return true;
        }

        [[nodiscard]] bool SetActiveWorld(const std::string& id, std::string* error = nullptr)
        {
            if (m_worlds.find(id) == m_worlds.end())
                return Fail(error, "Cannot activate an unknown world ID.");
            const std::string previous = m_activeWorld;
            m_activeWorld = id;
            if (previous != id) PublishManagerEvent(ManagedWorldActivatedEvent{previous, id});
            ClearError();
            return true;
        }

        [[nodiscard]] bool DestroyWorld(const std::string& id, std::string* error = nullptr)
        {
            if (m_isTicking) return Fail(error, "Worlds cannot be destroyed during a multi-world tick.");
            auto found = m_worlds.find(id);
            if (found == m_worlds.end()) return Fail(error, "World ID was not found.");
            const auto runtimeWorldId = found->second.lifecycle->GetWorld()
                ? found->second.lifecycle->GetWorld()->GetWorldId() : 0;
            if (!m_runtimeIsolation.Shutdown(*found->second.lifecycle))
                return Fail(error, found->second.lifecycle->LastError());
            m_worlds.erase(found);
            m_runtimeIsolation.UnregisterWorld(runtimeWorldId);
            PublishManagerEvent(ManagedWorldDestroyedEvent{id, runtimeWorldId});
            if (m_activeWorld == id)
            {
                const std::string previous = m_activeWorld;
                m_activeWorld = m_worlds.empty() ? std::string{} : m_worlds.begin()->first;
                PublishManagerEvent(ManagedWorldActivatedEvent{previous, m_activeWorld});
            }
            ClearError();
            return true;
        }

        [[nodiscard]] bool DestroyAll(std::string* error = nullptr)
        {
            if (m_isTicking) return Fail(error, "Worlds cannot be destroyed during a multi-world tick.");
            bool success = true;
            std::string failures;
            std::vector<ManagedWorldDestroyedEvent> removedEvents;
            removedEvents.reserve(m_worlds.size());
            for (auto& [id, entry] : m_worlds)
            {
                const auto runtimeWorldId = entry.lifecycle->GetWorld()
                    ? entry.lifecycle->GetWorld()->GetWorldId() : 0;
                if (!m_runtimeIsolation.Shutdown(*entry.lifecycle))
                {
                    success = false;
                    if (!failures.empty()) failures += "; ";
                    failures += id + ": " + entry.lifecycle->LastError();
                }
                else removedEvents.push_back({id, runtimeWorldId});
            }
            if (!success) return Fail(error, failures);
            for (const auto& event : removedEvents)
            {
                m_runtimeIsolation.UnregisterWorld(event.runtimeWorldId);
                PublishManagerEvent(event);
            }
            const std::string previous = m_activeWorld;
            m_worlds.clear();
            m_activeWorld.clear();
            if (!previous.empty())
                PublishManagerEvent(ManagedWorldActivatedEvent{previous, {}});
            ClearError();
            return true;
        }

        [[nodiscard]] World* GetWorld(const std::string& id) noexcept
        {
            Entry* entry = Find(id);
            return entry ? entry->lifecycle->GetWorld() : nullptr;
        }
        [[nodiscard]] const World* GetWorld(const std::string& id) const noexcept
        {
            const Entry* entry = Find(id);
            return entry ? entry->lifecycle->GetWorld() : nullptr;
        }
        [[nodiscard]] World* GetActiveWorld() noexcept
        {
            return m_activeWorld.empty() ? nullptr : GetWorld(m_activeWorld);
        }
        [[nodiscard]] const World* GetActiveWorld() const noexcept
        {
            return m_activeWorld.empty() ? nullptr : GetWorld(m_activeWorld);
        }
        [[nodiscard]] Core::EventBus* GetEventBus(const std::string& id) noexcept
        {
            Entry* entry = Find(id);
            return entry ? entry->eventBus.get() : nullptr;
        }
        [[nodiscard]] const Core::EventBus* GetEventBus(const std::string& id) const noexcept
        {
            const Entry* entry = Find(id);
            return entry ? entry->eventBus.get() : nullptr;
        }
        [[nodiscard]] WorldLifecycleManager* GetLifecycle(const std::string& id) noexcept
        {
            Entry* entry = Find(id);
            return entry ? entry->lifecycle.get() : nullptr;
        }
        [[nodiscard]] const WorldLifecycleManager* GetLifecycle(const std::string& id) const noexcept
        {
            const Entry* entry = Find(id);
            return entry ? entry->lifecycle.get() : nullptr;
        }
        template<class Resource>
        [[nodiscard]] bool RegisterWorldResource(const std::string& id, std::string key,
            std::shared_ptr<Resource> resource)
        {
            World* world = GetWorld(id);
            if (!world) return false;
            try
            {
                auto scope = m_runtimeIsolation.Enter(world->GetWorldId());
                (void)scope;
                return m_runtimeIsolation.RegisterResource(
                    world->GetWorldId(), *world, std::move(key), std::move(resource));
            }
            catch (...) { return false; }
        }

        template<class Resource>
        [[nodiscard]] WorldResourceOwnership::Lease<Resource> AcquireWorldResource(
            const std::string& id, const std::string& key)
        {
            World* world = GetWorld(id);
            if (!world) return {};
            try
            {
                auto scope = m_runtimeIsolation.Enter(world->GetWorldId());
                (void)scope;
                return m_runtimeIsolation.AcquireResource<Resource>(
                    world->GetWorldId(), *world, key);
            }
            catch (...) { return {}; }
        }
        [[nodiscard]] WorldRuntimeIsolation& RuntimeIsolation() noexcept
        { return m_runtimeIsolation; }
        [[nodiscard]] const WorldRuntimeIsolation& RuntimeIsolation() const noexcept
        { return m_runtimeIsolation; }

        [[nodiscard]] const std::string& ActiveWorldId() const noexcept { return m_activeWorld; }
        [[nodiscard]] std::size_t WorldCount() const noexcept { return m_worlds.size(); }
        [[nodiscard]] bool ContainsWorld(const std::string& id) const noexcept
        {
            return m_worlds.find(id) != m_worlds.end();
        }

        [[nodiscard]] std::vector<ManagedWorldInfo> ListWorlds() const
        {
            std::vector<ManagedWorldInfo> result;
            result.reserve(m_worlds.size());
            for (const auto& [id, entry] : m_worlds)
            {
                const auto* lifecycle = entry.lifecycle.get();
                const auto* world = lifecycle->GetWorld();
                const auto* scheduler = lifecycle->GetScheduler();
                result.push_back({id, entry.name, lifecycle->State(), lifecycle->Generation(),
                    entry.timeScale, entry.tickingEnabled, world ? world->EntityCount() : 0,
                    scheduler ? scheduler->SystemCount() : 0});
            }
            return result;
        }

        [[nodiscard]] MultiWorldStats Stats() const noexcept
        {
            MultiWorldStats result;
            result.totalWorlds = m_worlds.size();
            for (const auto& [id, entry] : m_worlds)
            {
                (void)id;
                const auto state = entry.lifecycle->State();
                result.runningWorlds += state == WorldLifecycleState::Running ? 1u : 0u;
                result.pausedWorlds += state == WorldLifecycleState::Paused ? 1u : 0u;
                result.readyWorlds += state == WorldLifecycleState::Ready ? 1u : 0u;
                result.failedWorlds += state == WorldLifecycleState::Failed ? 1u : 0u;
                const auto* world = entry.lifecycle->GetWorld();
                const auto* scheduler = entry.lifecycle->GetScheduler();
                if (world) result.totalEntities += world->EntityCount();
                if (scheduler) result.totalSystems += scheduler->SystemCount();
            }
            return result;
        }

        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }

    private:
        struct Entry
        {
            std::string name;
            std::unique_ptr<Core::EventBus> eventBus;
            std::unique_ptr<WorldLifecycleManager> lifecycle;
            float timeScale = 1.0f;
            bool tickingEnabled = true;
        };

        Core::EventBus* m_events = nullptr;
        WorldRuntimeIsolation m_runtimeIsolation;
        std::size_t m_maximumWorlds = 64;
        std::map<std::string, Entry> m_worlds;
        std::string m_activeWorld;
        std::string m_lastError;
        bool m_isTicking = false;

        template<class Event> void PublishManagerEvent(const Event& event) noexcept
        {
            if (!m_events) return;
            try { m_events->Publish(event); } catch (...) {}
        }

        [[nodiscard]] Entry* Find(const std::string& id) noexcept
        {
            const auto found = m_worlds.find(id);
            return found == m_worlds.end() ? nullptr : &found->second;
        }
        [[nodiscard]] const Entry* Find(const std::string& id) const noexcept
        {
            const auto found = m_worlds.find(id);
            return found == m_worlds.end() ? nullptr : &found->second;
        }
        bool Fail(std::string* output, std::string message)
        {
            m_lastError = std::move(message);
            if (output) *output = m_lastError;
            return false;
        }
        void ClearError() noexcept { m_lastError.clear(); }
    };
}
