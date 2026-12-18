#pragma once

#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/SceneRuntimeSyncDispatcher.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <chrono>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace GPlatform::Scene
{
    // Stable public facade. Policy, dispatch, recovery and diagnostics live in
    // their own module headers; existing consumer and scheduler entry points
    // remain source-compatible.
    class SceneRuntimeSynchronization final
    {
    public:
        using Consumer = SceneRuntimeSyncDispatcher::Consumer;
        using SnapshotProvider = SceneRuntimeSyncDispatcher::SnapshotProvider;
        using RetentionPolicy = SceneRuntimeSyncRetentionPolicy;
        using DeliveryContext = SceneRuntimeSyncContext;
        using Cancellation = SceneRuntimeSyncCancellation;
        using CancellationSource = SceneRuntimeSyncCancellationSource;
        using Deadline = SceneRuntimeSyncDeadline;
        using ConsumerOptions = SceneRuntimeSyncConsumerOptions;
        using FailureKind = SceneRuntimeSyncFailureKind;
        using ConsumerFailure = SceneRuntimeSyncConsumerFailure;

        SceneRuntimeSynchronization() = default;
        SceneRuntimeSynchronization(const SceneRuntimeSynchronization&) = delete;
        SceneRuntimeSynchronization& operator=(const SceneRuntimeSynchronization&) = delete;

        [[nodiscard]] std::uint64_t RegisterConsumer(std::string name, Consumer callback,
            const ConsumerOptions& options = {})
        {
            return m_dispatcher.RegisterConsumer(std::move(name), std::move(callback), options);
        }

        [[nodiscard]] bool UnregisterConsumer(std::uint64_t id)
        {
            return m_dispatcher.UnregisterConsumer(id);
        }

        // Soft per-callback budget. Overruns are measured and reported through
        // Diagnostics()/Stats(); delivery remains ordered and synchronous.
        // Explicit cancellation and per-consumer deadlines use ConsumerOptions.
        void SetSlowConsumerBudget(std::chrono::nanoseconds budget)
        {
            m_dispatcher.SetSlowConsumerBudget(budget);
        }

        [[nodiscard]] std::chrono::nanoseconds SlowConsumerBudget() const noexcept
        {
            return m_dispatcher.SlowConsumerBudget();
        }

        void SetRetentionPolicy(const RetentionPolicy& policy)
        {
            m_dispatcher.SetRetentionPolicy(policy);
        }

        [[nodiscard]] RetentionPolicy GetRetentionPolicy() const noexcept
        {
            return m_dispatcher.GetRetentionPolicy();
        }

        // Optional immutable snapshot source for consumers that need a coherent
        // full-world payload. The provider must return an owned const payload
        // captured from the supplied World at its current journal cursor.
        void SetSnapshotProvider(SnapshotProvider provider)
        {
            m_dispatcher.SetSnapshotProvider(std::move(provider));
        }

        // Register after simulation/render-preparation systems. INT_MAX is the
        // final priority group; equal-priority systems retain registration order.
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
                    m_dispatcher.Dispatch(active->id, scenes.GetGeneration(), world);
                });
            return m_schedulerToken;
        }

        // Standalone runtime sessions own a Scene directly. Keep it alive until
        // UnregisterFrom removes the scheduler callback.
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
                    m_dispatcher.Dispatch(sceneId, sceneGeneration, world);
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
            return m_dispatcher.Stats();
        }

        [[nodiscard]] SceneRuntimeSyncDiagnostics Diagnostics() const
        {
            return m_dispatcher.Diagnostics();
        }

    private:
        SceneRuntimeSyncDispatcher m_dispatcher;
        SystemToken m_schedulerToken = 0;
    };
}
