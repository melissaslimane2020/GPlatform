#pragma once

#include "GPlatform/Scene/World.hpp"
#include <algorithm>
#include <cstddef>
#include <limits>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <chrono>
#include <vector>

namespace GPlatform::Input { class InputSystem; }

namespace GPlatform::Scene
{
    using SystemToken = std::uint64_t;

    // Deterministic, single-threaded ECS scheduler. Lower priorities execute first;
    // systems with equal priority retain registration order.
    class SystemScheduler final
    {
    public:
        using UpdateFunction = std::function<void(World&, float)>;
        using ExecutionObserver = std::function<void(const std::string&, double, bool, const std::string&)>;

        void SetExecutionObserver(ExecutionObserver observer)
        {
            EnsureMutable();
            m_executionObserver = std::move(observer);
        }

        [[nodiscard]] SystemToken RegisterSystem(std::string name, int priority, UpdateFunction update)
        {
            EnsureMutable();
            if (name.empty() || !update)
                throw std::invalid_argument("A system requires a name and update function");
            if (std::any_of(m_systems.begin(), m_systems.end(),
                [&](const System& system) { return system.name == name; }))
                throw std::invalid_argument("A system with this name is already registered");

            if (m_nextToken == 0 || m_nextToken == std::numeric_limits<SystemToken>::max())
                throw std::overflow_error("System token space exhausted");
            const SystemToken token = m_nextToken++;
            m_systems.push_back(System{token, std::move(name), priority, true, std::move(update)});
            std::stable_sort(m_systems.begin(), m_systems.end(),
                [](const System& left, const System& right) { return left.priority < right.priority; });
            return token;
        }

        [[nodiscard]] bool UnregisterSystem(SystemToken token)
        {
            EnsureMutable();
            const auto found = std::find_if(m_systems.begin(), m_systems.end(),
                [&](const System& system) { return system.token == token; });
            if (found == m_systems.end()) return false;
            m_systems.erase(found);
            return true;
        }

        [[nodiscard]] bool SetEnabled(SystemToken token, bool enabled)
        {
            EnsureMutable();
            const auto found = std::find_if(m_systems.begin(), m_systems.end(),
                [&](const System& system) { return system.token == token; });
            if (found == m_systems.end()) return false;
            found->enabled = enabled;
            return true;
        }

        void Update(World& world, float deltaSeconds, const Input::InputSystem& input)
        {
            if (m_inputSystem) throw std::logic_error("Input context cannot be replaced during a system update");
            m_inputSystem = &input;
            struct InputGuard
            {
                const Input::InputSystem*& input;
                ~InputGuard() { input = nullptr; }
            } inputGuard{m_inputSystem};
            Update(world, deltaSeconds);
        }

        [[nodiscard]] const Input::InputSystem* GetInputSystem() const noexcept { return m_inputSystem; }

        void Update(World& world, float deltaSeconds)
        {
            if (m_isUpdating) throw std::logic_error("System scheduler cannot be updated recursively");
            if (!(deltaSeconds >= 0.0f)) throw std::invalid_argument("Delta time must be non-negative");
            m_isUpdating = true;
            struct UpdateGuard
            {
                bool& flag;
                ~UpdateGuard() { flag = false; }
            } guard{m_isUpdating};

            for (auto& system : m_systems)
            {
                if (!system.enabled) continue;
                const auto started = std::chrono::steady_clock::now();
                try
                {
                    system.update(world, deltaSeconds);
                    if (m_executionObserver)
                    {
                        const double elapsed = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - started).count();
                        try { m_executionObserver(system.name, elapsed, true, {}); } catch (...) {}
                    }
                }
                catch (const std::exception& error)
                {
                    if (m_executionObserver)
                    {
                        const double elapsed = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - started).count();
                        try { m_executionObserver(system.name, elapsed, false, error.what()); } catch (...) {}
                    }
                    throw;
                }
                catch (...)
                {
                    if (m_executionObserver)
                    {
                        const double elapsed = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - started).count();
                        try { m_executionObserver(system.name, elapsed, false, "Unknown system exception."); } catch (...) {}
                    }
                    throw;
                }
            }
        }

        [[nodiscard]] std::size_t SystemCount() const noexcept { return m_systems.size(); }
        [[nodiscard]] bool IsUpdating() const noexcept { return m_isUpdating; }

    private:
        struct System
        {
            SystemToken token;
            std::string name;
            int priority;
            bool enabled;
            UpdateFunction update;
        };

        std::vector<System> m_systems;
        SystemToken m_nextToken = 1;
        bool m_isUpdating = false;
        const Input::InputSystem* m_inputSystem = nullptr;
        ExecutionObserver m_executionObserver;

        void EnsureMutable() const
        {
            if (m_isUpdating)
                throw std::logic_error("Systems cannot be registered or changed during an update");
        }
    };
}
