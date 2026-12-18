#pragma once

#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/SceneRuntimeSyncDispatcher.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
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
        // Move-only ownership handle. Closing is safe from any thread and waits
        // for an already-running callback to finish. The weak state prevents a
        // handle from extending or dereferencing the dispatcher's lifetime.
        class Subscription final
        {
        public:
            Subscription() = default;
            Subscription(const Subscription&) = delete;
            Subscription& operator=(const Subscription&) = delete;

            Subscription(Subscription&& other) noexcept
                : m_state(std::move(other.m_state)), m_id(std::exchange(other.m_id, 0)) {}

            Subscription& operator=(Subscription&& other) noexcept
            {
                if (this != &other)
                {
                    Close();
                    m_state = std::move(other.m_state);
                    m_id = std::exchange(other.m_id, 0);
                }
                return *this;
            }

            ~Subscription() { Close(); }

            void Close() noexcept
            {
                if (auto state = m_state.lock())
                {
                    try
                    {
                        std::lock_guard<std::recursive_mutex> callbackLock(state->callbackMutex);
                        state->active.store(false, std::memory_order_release);
                        state->callback = nullptr;
                    }
                    catch (...) {}
                }
                m_state.reset();
                m_id = 0;
            }

            [[nodiscard]] bool IsOpen() const noexcept
            {
                const auto state = m_state.lock();
                return state && state->active.load(std::memory_order_acquire);
            }

            [[nodiscard]] std::uint64_t Id() const noexcept { return m_id; }
            explicit operator bool() const noexcept { return IsOpen(); }

        private:
            friend class SceneRuntimeSynchronization;
            Subscription(std::uint64_t id,
                const std::shared_ptr<SceneRuntimeSyncDispatcher::SubscriptionState>& state) noexcept
                : m_state(state), m_id(id) {}

            std::weak_ptr<SceneRuntimeSyncDispatcher::SubscriptionState> m_state;
            std::uint64_t m_id = 0;
        };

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

        // Prefer Subscribe for scoped ownership. The legacy ID-based API
        // remains available for callers that explicitly manage registration.
        [[nodiscard]] Subscription Subscribe(std::string name, Consumer callback,
            const ConsumerOptions& options = {})
        {
            std::shared_ptr<SceneRuntimeSyncDispatcher::SubscriptionState> state;
            const auto id = m_dispatcher.RegisterConsumer(
                std::move(name), std::move(callback), options, &state);
            return Subscription(id, state);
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
