#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    enum class WorldLifecycleState : std::uint8_t
    {
        Empty, Created, Initializing, Ready, Running, Paused,
        Stopping, Stopped, Disposing, Disposed, Failed
    };

    struct WorldLifecycleChangedEvent
    {
        WorldLifecycleState previous = WorldLifecycleState::Empty;
        WorldLifecycleState current = WorldLifecycleState::Empty;
        std::uint64_t generation = 0;
        std::string reason;
    };

    // Owns a World and its scheduler as one lifetime boundary. Reset replaces
    // both objects, invalidating every handle and callback target from the old world.
    class WorldLifecycleManager final
    {
    public:
        using InitializeHook = std::function<bool(World&, std::string&)>;
        using CleanupHook = std::function<void(World&)>;

        explicit WorldLifecycleManager(Core::EventBus* events = nullptr) noexcept
            : m_events(events) {}

        WorldLifecycleManager(const WorldLifecycleManager&) = delete;
        WorldLifecycleManager& operator=(const WorldLifecycleManager&) = delete;

        [[nodiscard]] bool Create(std::string* error = nullptr)
        {
            if (m_state != WorldLifecycleState::Empty &&
                m_state != WorldLifecycleState::Disposed)
                return Fail(error, "A world can only be created from Empty or Disposed state.");
            try
            {
                auto world = std::make_unique<World>();
                auto scheduler = std::make_unique<SystemScheduler>();
                world->SetEventBus(m_events);
                m_world = std::move(world);
                m_scheduler = std::move(scheduler);
                ++m_generation;
                Transition(WorldLifecycleState::Created, "world created");
                ClearError();
                return true;
            }
            catch (const std::exception& exception)
            {
                m_scheduler.reset();
                m_world.reset();
                return Fail(error, exception.what());
            }
            catch (...)
            {
                m_scheduler.reset();
                m_world.reset();
                return Fail(error, "Unknown error while creating world.");
            }
        }

        [[nodiscard]] bool AddInitializer(InitializeHook hook)
        {
            if (m_state != WorldLifecycleState::Created || !hook)
                return SetError("Initializers can only be registered in Created state.");
            m_initializers.push_back(std::move(hook));
            return true;
        }

        [[nodiscard]] bool AddCleanup(CleanupHook hook)
        {
            if ((m_state != WorldLifecycleState::Created &&
                 m_state != WorldLifecycleState::Initializing &&
                 m_state != WorldLifecycleState::Ready) || !hook)
                return SetError("Cleanup hooks can only be registered before the world starts running.");
            m_cleanups.push_back(std::move(hook));
            m_cleanupArmed = true;
            return true;
        }

        [[nodiscard]] bool Initialize(std::string* error = nullptr)
        {
            if (!m_world || m_state != WorldLifecycleState::Created)
                return Fail(error, "Initialize requires a newly created world.");
            m_cleanupArmed = true;
            Transition(WorldLifecycleState::Initializing, "initialization started");
            try
            {
                for (auto& initializer : m_initializers)
                {
                    std::string reason;
                    if (!initializer(*m_world, reason))
                    {
                        RunCleanups();
                        Transition(WorldLifecycleState::Failed, reason.empty() ?
                            "initializer rejected world" : reason);
                        return Fail(error, reason.empty() ? "World initializer rejected initialization." : reason);
                    }
                }
                Transition(WorldLifecycleState::Ready, "initialization completed");
                ClearError();
                return true;
            }
            catch (const std::exception& exception)
            {
                RunCleanups();
                Transition(WorldLifecycleState::Failed, exception.what());
                return Fail(error, exception.what());
            }
            catch (...)
            {
                RunCleanups();
                Transition(WorldLifecycleState::Failed, "Unknown initializer exception.");
                return Fail(error, "Unknown initializer exception.");
            }
        }

        [[nodiscard]] SystemToken RegisterSystem(std::string name, int priority,
            SystemScheduler::UpdateFunction update)
        {
            if (m_state != WorldLifecycleState::Ready && m_state != WorldLifecycleState::Created)
                throw std::logic_error("Systems can only be registered before world execution.");
            return Scheduler().RegisterSystem(std::move(name), priority, std::move(update));
        }

        [[nodiscard]] bool Start()
        {
            if (m_state != WorldLifecycleState::Ready)
                return SetError("Start requires Ready state.");
            Transition(WorldLifecycleState::Running, "world started");
            ClearError();
            return true;
        }

        [[nodiscard]] bool Tick(float deltaSeconds)
        {
            if (m_state != WorldLifecycleState::Running || !m_world || !m_scheduler)
                return SetError("Tick requires a running world.");
            try
            {
                m_scheduler->Update(*m_world, deltaSeconds);
                ClearError();
                return true;
            }
            catch (const std::exception& exception)
            {
                m_lastError = exception.what();
                Transition(WorldLifecycleState::Failed, "system execution failed");
                RunCleanups();
                return false;
            }
            catch (...)
            {
                m_lastError = "Unknown ECS system execution exception.";
                Transition(WorldLifecycleState::Failed, "system execution failed");
                RunCleanups();
                return false;
            }
        }

        [[nodiscard]] bool Pause()
        {
            if (m_state != WorldLifecycleState::Running)
                return SetError("Pause requires Running state.");
            Transition(WorldLifecycleState::Paused, "world paused");
            return true;
        }

        [[nodiscard]] bool Resume()
        {
            if (m_state != WorldLifecycleState::Paused)
                return SetError("Resume requires Paused state.");
            Transition(WorldLifecycleState::Running, "world resumed");
            return true;
        }

        [[nodiscard]] bool Stop()
        {
            if (m_state == WorldLifecycleState::Stopped) return true;
            if (m_state != WorldLifecycleState::Running &&
                m_state != WorldLifecycleState::Paused &&
                m_state != WorldLifecycleState::Ready &&
                m_state != WorldLifecycleState::Failed)
                return SetError("Stop is not valid in the current world state.");
            Transition(WorldLifecycleState::Stopping, "world stopping");
            RunCleanups();
            Transition(WorldLifecycleState::Stopped, "world stopped");
            return true;
        }

        [[nodiscard]] bool Reset(std::string* error = nullptr)
        {
            if (m_state != WorldLifecycleState::Stopped &&
                m_state != WorldLifecycleState::Failed)
                return Fail(error, "Reset requires a stopped or failed world.");
            Transition(WorldLifecycleState::Disposing, "reset disposing previous world");
            RunCleanups();
            m_scheduler.reset();
            m_world.reset();
            Transition(WorldLifecycleState::Disposed, "previous world disposed");
            if (!Create(error)) return false;
            return Initialize(error);
        }

        [[nodiscard]] bool Shutdown()
        {
            if (m_state == WorldLifecycleState::Disposed ||
                m_state == WorldLifecycleState::Empty) return true;
            if (m_state == WorldLifecycleState::Running ||
                m_state == WorldLifecycleState::Paused ||
                m_state == WorldLifecycleState::Ready ||
                m_state == WorldLifecycleState::Failed)
            {
                if (!Stop()) return false;
            }
            if (m_state != WorldLifecycleState::Stopped &&
                m_state != WorldLifecycleState::Created)
                return SetError("Shutdown is not valid in the current world state.");
            Transition(WorldLifecycleState::Disposing, "world disposal started");
            RunCleanups();
            m_scheduler.reset();
            m_world.reset();
            Transition(WorldLifecycleState::Disposed, "world disposed");
            return true;
        }

        [[nodiscard]] World* GetWorld() noexcept { return m_world.get(); }
        [[nodiscard]] const World* GetWorld() const noexcept { return m_world.get(); }
        [[nodiscard]] SystemScheduler* GetScheduler() noexcept { return m_scheduler.get(); }
        [[nodiscard]] const SystemScheduler* GetScheduler() const noexcept { return m_scheduler.get(); }
        [[nodiscard]] WorldLifecycleState State() const noexcept { return m_state; }
        [[nodiscard]] std::uint64_t Generation() const noexcept { return m_generation; }
        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }

    private:
        Core::EventBus* m_events = nullptr;
        std::unique_ptr<World> m_world;
        std::unique_ptr<SystemScheduler> m_scheduler;
        std::vector<InitializeHook> m_initializers;
        std::vector<CleanupHook> m_cleanups;
        WorldLifecycleState m_state = WorldLifecycleState::Empty;
        std::uint64_t m_generation = 0;
        std::string m_lastError;
        bool m_cleanupArmed = false;

        SystemScheduler& Scheduler()
        {
            if (!m_scheduler) throw std::logic_error("World scheduler is not available.");
            return *m_scheduler;
        }

        void Transition(WorldLifecycleState next, std::string reason) noexcept
        {
            const auto previous = m_state;
            m_state = next;
            if (m_events)
            {
                try { m_events->Publish(WorldLifecycleChangedEvent{previous, next, m_generation, std::move(reason)}); }
                catch (...) {}
            }
        }

        void RunCleanups() noexcept
        {
            if (!m_world || !m_cleanupArmed) return;
            m_cleanupArmed = false;
            for (auto it = m_cleanups.rbegin(); it != m_cleanups.rend(); ++it)
                try { (*it)(*m_world); } catch (...) {}
        }

        bool SetError(std::string message)
        {
            m_lastError = std::move(message);
            return false;
        }

        bool Fail(std::string* output, std::string message)
        {
            SetError(std::move(message));
            if (output) *output = m_lastError;
            return false;
        }

        void ClearError() noexcept { m_lastError.clear(); }
    };
}
