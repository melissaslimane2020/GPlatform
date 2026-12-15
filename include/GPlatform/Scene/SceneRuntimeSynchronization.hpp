#pragma once

#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct SceneRuntimeSyncContext
    {
        std::string sceneId;
        std::uint64_t sceneGeneration = 0;
        std::uint64_t frame = 0;
        bool fullResynchronization = false;
        WorldChangeBatch changes;
    };

    struct SceneRuntimeSyncStats
    {
        std::uint64_t frames = 0;
        std::uint64_t deliveredBatches = 0;
        std::uint64_t deliveredChanges = 0;
        std::uint64_t fullResynchronizations = 0;
        std::uint64_t consumerFailures = 0;
        std::size_t consumers = 0;
    };

    // Runs as the final ECS scheduler system. It forwards each active scene's
    // incremental World journal to runtime consumers (renderer/audio/physics/etc.)
    // on the world-owning thread. Each consumer has its own cursor so one slow or
    // failing consumer cannot acknowledge changes on behalf of another.
    class SceneRuntimeSynchronization final
    {
    public:
        using Consumer = std::function<void(const World&, const SceneRuntimeSyncContext&)>;

        SceneRuntimeSynchronization() = default;
        SceneRuntimeSynchronization(const SceneRuntimeSynchronization&) = delete;
        SceneRuntimeSynchronization& operator=(const SceneRuntimeSynchronization&) = delete;

        [[nodiscard]] std::uint64_t RegisterConsumer(std::string name, Consumer callback)
        {
            EnsureRegistrationAllowed();
            if (name.empty() || !callback)
                throw std::invalid_argument("Scene runtime synchronization consumer requires a name and callback.");
            for (const auto& consumer : m_consumers)
                if (consumer.name == name)
                    throw std::invalid_argument("Scene runtime synchronization consumer name is already registered.");
            if (m_nextConsumerId == 0 || m_nextConsumerId == (std::numeric_limits<std::uint64_t>::max)())
                throw std::overflow_error("Scene runtime synchronization consumer ID space exhausted.");
            const auto id = m_nextConsumerId++;
            m_consumers.push_back(ConsumerRecord{id, std::move(name), std::move(callback)});
            return id;
        }

        [[nodiscard]] bool UnregisterConsumer(std::uint64_t id)
        {
            EnsureRegistrationAllowed();
            const auto found = std::find_if(m_consumers.begin(), m_consumers.end(),
                [id](const ConsumerRecord& consumer) { return consumer.id == id; });
            if (found == m_consumers.end()) return false;
            m_consumers.erase(found);
            return true;
        }

        // Register after the scene's simulation/render-preparation systems. INT_MAX
        // makes this the last priority group; equal-priority systems retain scheduler
        // registration order, so register this coordinator last.
        [[nodiscard]] SystemToken RegisterWith(SystemScheduler& scheduler, SceneManager& scenes)
        {
            if (m_schedulerToken != 0)
                throw std::logic_error("Scene runtime synchronization is already registered.");
            m_schedulerToken = scheduler.RegisterSystem(
                "SceneRuntimeSynchronization",
                (std::numeric_limits<int>::max)(),
                [this, &scenes](World& world, float)
                {
                    Scene* active = scenes.GetCurrentScene();
                    if (!active || &active->world != &world) return;
                    Synchronize(active->id, scenes.GetGeneration(), world);
                });
            return m_schedulerToken;
        }

        // Standalone runtime sessions own a Scene directly instead of using
        // SceneManager. The caller must keep that Scene alive until UnregisterFrom.
        [[nodiscard]] SystemToken RegisterWith(SystemScheduler& scheduler,
            Scene& activeScene, std::uint64_t sceneGeneration)
        {
            if (m_schedulerToken != 0)
                throw std::logic_error("Scene runtime synchronization is already registered.");
            if (activeScene.id.empty())
                throw std::invalid_argument("Runtime scene synchronization requires a stable scene ID.");
            const std::string sceneId = activeScene.id;
            m_schedulerToken = scheduler.RegisterSystem(
                "SceneRuntimeSynchronization",
                (std::numeric_limits<int>::max)(),
                [this, &activeScene, sceneId, sceneGeneration](World& world, float)
                {
                    if (&activeScene.world != &world) return;
                    Synchronize(sceneId, sceneGeneration, world);
                });
            return m_schedulerToken;
        }

        [[nodiscard]] bool UnregisterFrom(SystemScheduler& scheduler)
        {
            if (m_schedulerToken == 0) return false;
            const bool removed = scheduler.UnregisterSystem(m_schedulerToken);
            if (removed) m_schedulerToken = 0;
            return removed;
        }

        [[nodiscard]] SceneRuntimeSyncStats Stats() const noexcept
        {
            auto result = m_stats;
            result.consumers = m_consumers.size();
            return result;
        }

    private:
        struct ConsumerRecord
        {
            std::uint64_t id = 0;
            std::string name;
            Consumer callback;
            std::uint64_t cursor = 0;
            std::uint64_t generation = 0;
            bool initialized = false;
        };

        std::vector<ConsumerRecord> m_consumers;
        std::uint64_t m_nextConsumerId = 1;
        std::uint64_t m_schedulerToken = 0;
        std::uint64_t m_frame = 0;
        std::thread::id m_ownerThread{};
        bool m_dispatching = false;
        SceneRuntimeSyncStats m_stats{};

        void EnsureRegistrationAllowed() const
        {
            if (m_dispatching)
                throw std::logic_error("Scene runtime consumers cannot be changed during synchronization.");
            if (m_ownerThread != std::thread::id{} && m_ownerThread != std::this_thread::get_id())
                throw std::logic_error("Scene runtime synchronization must be managed by its owner thread.");
        }

        void Synchronize(const std::string& sceneId, std::uint64_t sceneGeneration,
            World& world)
        {
            const auto currentThread = std::this_thread::get_id();
            if (m_ownerThread == std::thread::id{}) m_ownerThread = currentThread;
            else if (m_ownerThread != currentThread)
                throw std::logic_error("Scene runtime synchronization ran on a non-owner thread.");
            if (m_dispatching)
                throw std::logic_error("Scene runtime synchronization cannot be recursive.");

            if (sceneId.empty()) return;

            ++m_frame;
            ++m_stats.frames;
            m_dispatching = true;
            struct DispatchGuard
            {
                bool& flag;
                ~DispatchGuard() { flag = false; }
            } guard{m_dispatching};

            for (auto& consumer : m_consumers)
            {
                const bool fullResync = !consumer.initialized ||
                    consumer.generation != sceneGeneration;
                SceneRuntimeSyncContext context;
                context.sceneId = sceneId;
                context.sceneGeneration = sceneGeneration;
                context.frame = m_frame;
                context.fullResynchronization = fullResync;

                if (fullResync)
                {
                    // A scene swap invalidates entity handles and every consumer's
                    // previous cursor. The callback must rebuild from the supplied World.
                    context.changes.nextCursor = world.GetChangeCursor();
                }
                else
                {
                    context.changes = world.ReadChangesSince(consumer.cursor);
                    if (!context.changes.complete)
                    {
                        context.fullResynchronization = true;
                        context.changes.changes.clear();
                        context.changes.nextCursor = world.GetChangeCursor();
                    }
                }

                if (!context.fullResynchronization && context.changes.changes.empty())
                    continue;

                try
                {
                    consumer.callback(world, context);
                    consumer.cursor = context.changes.nextCursor;
                    consumer.generation = context.sceneGeneration;
                    consumer.initialized = true;
                    ++m_stats.deliveredBatches;
                    m_stats.deliveredChanges += context.changes.changes.size();
                    if (context.fullResynchronization) ++m_stats.fullResynchronizations;
                }
                catch (...)
                {
                    // Keep this consumer's cursor unchanged. It will receive the same
                    // batch again next frame; consumers should therefore be idempotent.
                    ++m_stats.consumerFailures;
                }
            }

            // The coordinator is the journal's fan-out owner. Release only the
            // prefix that every registered consumer has successfully received.
            // A lagging/failed consumer therefore retains its own retry window.
            if (!m_consumers.empty())
            {
                std::uint64_t minimumAcknowledged = (std::numeric_limits<std::uint64_t>::max)();
                bool allConsumersOnGeneration = true;
                for (const auto& consumer : m_consumers)
                {
                    if (!consumer.initialized || consumer.generation != sceneGeneration)
                    {
                        allConsumersOnGeneration = false;
                        break;
                    }
                    minimumAcknowledged = (std::min)(minimumAcknowledged, consumer.cursor);
                }
                if (allConsumersOnGeneration)
                    (void)world.AcknowledgeChangesThrough(minimumAcknowledged);
            }
        }
    };
}
