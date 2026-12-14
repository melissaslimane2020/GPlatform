#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    // Executes registered subsystems in dependency order and tears them down
    // in the exact reverse order. The graph is deliberately independent of
    // platform and renderer code so every runtime host can use the same rules.
    class SubsystemDependencyGraph final
    {
    public:
        using InitializeFunction = std::function<bool()>;
        using ShutdownFunction = std::function<void()>;

        struct Subsystem
        {
            std::string name;
            std::vector<std::string> dependencies;
            InitializeFunction initialize;
            ShutdownFunction shutdown;
        };

        [[nodiscard]] bool Register(std::string name,
            std::vector<std::string> dependencies,
            InitializeFunction initialize,
            ShutdownFunction shutdown = {})
        {
            if (m_running || name.empty() || !initialize || m_indices.contains(name))
                return false;

            std::unordered_set<std::string> unique;
            for (const auto& dependency : dependencies)
            {
                if (dependency.empty() || dependency == name ||
                    !unique.insert(dependency).second)
                    return false;
            }

            m_indices.emplace(name, m_subsystems.size());
            m_subsystems.push_back(Subsystem{
                std::move(name), std::move(dependencies),
                std::move(initialize), std::move(shutdown)});
            m_lastError.clear();
            return true;
        }

        [[nodiscard]] bool Initialize(std::string* error = nullptr)
        {
            if (m_running)
                return SetError("Subsystem dependency graph is already running.", error);

            m_startOrder.clear();
            if (!BuildOrder(error))
                return false;

            for (const auto index : m_startOrder)
            {
                bool initialized = false;
                try
                {
                    initialized = m_subsystems[index].initialize();
                }
                catch (...)
                {
                    m_lastError = "Subsystem initialization threw an exception: " +
                        m_subsystems[index].name;
                }

                if (!initialized)
                {
                    if (m_lastError.empty())
                        m_lastError = "Subsystem initialization failed: " +
                            m_subsystems[index].name;
                    Rollback();
                    if (error) *error = m_lastError;
                    return false;
                }

                m_started.push_back(index);
            }

            m_running = true;
            m_lastError.clear();
            if (error) error->clear();
            return true;
        }

        void Shutdown() noexcept
        {
            Rollback();
            m_running = false;
        }

        // Allows an owning runtime to rebuild its graph for a later Initialize()
        // attempt after either a failed startup or a completed shutdown.
        void Clear() noexcept
        {
            if (m_running || !m_started.empty())
                Shutdown();
            m_subsystems.clear();
            m_indices.clear();
            m_startOrder.clear();
            m_lastError.clear();
        }

        [[nodiscard]] bool IsRunning() const noexcept { return m_running; }
        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }

        [[nodiscard]] std::vector<std::string> InitializationOrder() const
        {
            std::vector<std::string> result;
            result.reserve(m_startOrder.size());
            for (const auto index : m_startOrder)
                result.push_back(m_subsystems[index].name);
            return result;
        }

        [[nodiscard]] std::size_t StartedCount() const noexcept { return m_started.size(); }

    private:
        [[nodiscard]] bool SetError(const std::string& message, std::string* error)
        {
            m_lastError = message;
            if (error) *error = message;
            return false;
        }

        [[nodiscard]] bool BuildOrder(std::string* error)
        {
            const auto count = m_subsystems.size();
            std::vector<std::size_t> indegree(count, 0);
            std::vector<std::vector<std::size_t>> dependents(count);

            for (std::size_t i = 0; i < count; ++i)
            {
                for (const auto& dependency : m_subsystems[i].dependencies)
                {
                    const auto found = m_indices.find(dependency);
                    if (found == m_indices.end())
                        return SetError("Unknown dependency '" + dependency +
                            "' required by subsystem '" + m_subsystems[i].name + "'.", error);
                    ++indegree[i];
                    dependents[found->second].push_back(i);
                }
            }

            // Stable Kahn traversal: among currently-ready nodes, registration
            // order is preserved, making startup deterministic across runs.
            std::vector<std::size_t> ready;
            for (std::size_t i = 0; i < count; ++i)
                if (indegree[i] == 0) ready.push_back(i);

            while (!ready.empty())
            {
                const auto current = ready.front();
                ready.erase(ready.begin());
                m_startOrder.push_back(current);

                for (const auto dependent : dependents[current])
                {
                    if (--indegree[dependent] == 0)
                    {
                        const auto position = std::find_if(ready.begin(), ready.end(),
                            [dependent](std::size_t item) { return item > dependent; });
                        ready.insert(position, dependent);
                    }
                }
            }

            if (m_startOrder.size() != count)
            {
                m_startOrder.clear();
                return SetError("Subsystem dependency graph contains a cycle.", error);
            }

            if (error) error->clear();
            return true;
        }

        void Rollback() noexcept
        {
            for (auto it = m_started.rbegin(); it != m_started.rend(); ++it)
            {
                auto& subsystem = m_subsystems[*it];
                if (!subsystem.shutdown) continue;
                try { subsystem.shutdown(); }
                catch (...)
                {
                    if (m_lastError.empty())
                        m_lastError = "Subsystem shutdown threw an exception: " + subsystem.name;
                }
            }
            m_started.clear();
            m_running = false;
        }

        std::vector<Subsystem> m_subsystems;
        std::unordered_map<std::string, std::size_t> m_indices;
        std::vector<std::size_t> m_startOrder;
        std::vector<std::size_t> m_started;
        std::string m_lastError;
        bool m_running = false;
    };
}
