#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    // Deterministic, dependency-aware frame scheduler. Systems are executed
    // sequentially in topological order; a failed system blocks its dependents
    // for the current tick while independent systems continue.
    class SystemScheduler final
    {
    public:
        using UpdateFunction = std::function<bool(double)>;

        struct TickReport
        {
            std::vector<std::string> executed;
            std::vector<std::string> skipped;
            std::vector<std::string> failed;
            bool structuralChangesApplied = true;
            [[nodiscard]] bool Succeeded() const noexcept { return failed.empty() && structuralChangesApplied; }
        };

        [[nodiscard]] bool Register(std::string name,
            std::vector<std::string> dependencies, UpdateFunction update)
        {
            if (m_executing || name.empty() || !update || m_indices.contains(name))
                return SetError("Invalid or duplicate system registration: " + name);
            std::unordered_set<std::string> unique;
            for (const auto& dependency : dependencies)
                if (dependency.empty() || dependency == name || !unique.insert(dependency).second)
                    return SetError("Invalid dependency list for system: " + name);

            const auto index = m_systems.size();
            m_indices.emplace(name, index);
            m_systems.push_back(System{std::move(name), std::move(dependencies),
                std::move(update), true});
            m_dirty = true;
            m_lastError.clear();
            return true;
        }

        [[nodiscard]] bool Register(std::string name, UpdateFunction update)
        {
            return Register(std::move(name), {}, std::move(update));
        }

        [[nodiscard]] bool AddDependency(const std::string& system, const std::string& prerequisite)
        {
            if (m_executing) return SetError("Cannot change dependencies during a scheduler tick.");
            const auto found = m_indices.find(system);
            if (found == m_indices.end() || prerequisite.empty() || system == prerequisite)
                return SetError("Unknown system or invalid prerequisite.");
            auto& dependencies = m_systems[found->second].dependencies;
            if (std::find(dependencies.begin(), dependencies.end(), prerequisite) != dependencies.end())
                return true;
            dependencies.push_back(prerequisite);
            m_dirty = true;
            return true;
        }

        [[nodiscard]] bool Remove(const std::string& name)
        {
            if (m_executing) return SetError("Cannot remove systems during a scheduler tick.");
            const auto found = m_indices.find(name);
            if (found == m_indices.end()) return SetError("Unknown system: " + name);
            for (const auto& system : m_systems)
                if (std::find(system.dependencies.begin(), system.dependencies.end(), name) != system.dependencies.end())
                    return SetError("Cannot remove a system that is still required: " + name);

            m_systems.erase(m_systems.begin() + static_cast<std::ptrdiff_t>(found->second));
            RebuildIndices();
            m_dirty = true;
            m_lastError.clear();
            return true;
        }

        [[nodiscard]] bool SetEnabled(const std::string& name, bool enabled)
        {
            if (m_executing) return SetError("Cannot change system state during a scheduler tick.");
            const auto found = m_indices.find(name);
            if (found == m_indices.end()) return SetError("Unknown system: " + name);
            m_systems[found->second].enabled = enabled;
            return true;
        }

        [[nodiscard]] bool IsEnabled(const std::string& name) const noexcept
        {
            const auto found = m_indices.find(name);
            return found != m_indices.end() && m_systems[found->second].enabled;
        }

        [[nodiscard]] bool BuildSchedule()
        {
            if (!m_dirty) return true;
            const auto count = m_systems.size();
            std::vector<std::size_t> indegree(count, 0);
            std::vector<std::vector<std::size_t>> dependents(count);
            for (std::size_t i = 0; i < count; ++i)
            {
                for (const auto& dependency : m_systems[i].dependencies)
                {
                    const auto found = m_indices.find(dependency);
                    if (found == m_indices.end())
                        return SetError("Unknown dependency '" + dependency +
                            "' required by system '" + m_systems[i].name + "'.");
                    ++indegree[i];
                    dependents[found->second].push_back(i);
                }
            }

            std::vector<std::size_t> ready;
            for (std::size_t i = 0; i < count; ++i)
                if (indegree[i] == 0) ready.push_back(i);
            m_order.clear();
            while (!ready.empty())
            {
                const auto current = ready.front();
                ready.erase(ready.begin());
                m_order.push_back(current);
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
            if (m_order.size() != count)
            {
                m_order.clear();
                return SetError("System dependency graph contains a cycle.");
            }
            m_dirty = false;
            m_lastError.clear();
            return true;
        }

        [[nodiscard]] bool Tick(double deltaSeconds)
        {
            return Tick(deltaSeconds, [] { return true; });
        }

        // Structural commands are committed only after all system callbacks finish.
        template<class PostUpdateFunction>
        [[nodiscard]] bool Tick(double deltaSeconds, PostUpdateFunction&& postUpdate)
        {
            if (m_executing) return SetError("Scheduler ticks are not reentrant.");
            m_lastReport = {};
            if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0)
                return SetError("Tick delta must be finite and non-negative.");
            if (!BuildSchedule()) return false;

            m_executing = true;
            std::unordered_set<std::string> completed;
            std::unordered_set<std::string> blocked;
            for (const auto index : m_order)
            {
                auto& system = m_systems[index];
                bool dependencyBlocked = false;
                for (const auto& dependency : system.dependencies)
                    if (blocked.contains(dependency) || !completed.contains(dependency))
                    { dependencyBlocked = true; break; }

                if (!system.enabled || dependencyBlocked)
                {
                    m_lastReport.skipped.push_back(system.name);
                    blocked.insert(system.name);
                    continue;
                }

                bool succeeded = false;
                try { succeeded = system.update(deltaSeconds); }
                catch (...) { succeeded = false; }

                if (succeeded)
                {
                    completed.insert(system.name);
                    m_lastReport.executed.push_back(system.name);
                }
                else
                {
                    blocked.insert(system.name);
                    m_lastReport.failed.push_back(system.name);
                }
            }
            try { m_lastReport.structuralChangesApplied = std::invoke(std::forward<PostUpdateFunction>(postUpdate)); }
            catch (...) { m_lastReport.structuralChangesApplied = false; }
            m_executing = false;
            m_lastError = m_lastReport.failed.empty() && m_lastReport.structuralChangesApplied ? std::string{} :
                "One or more systems or the post-update structural phase failed during the tick.";
            return m_lastReport.Succeeded();
        }

        [[nodiscard]] const TickReport& LastReport() const noexcept { return m_lastReport; }
        [[nodiscard]] const std::string& Error() const noexcept { return m_lastError; }
        [[nodiscard]] std::vector<std::string> Schedule()
        {
            if (!BuildSchedule()) return {};
            std::vector<std::string> result;
            result.reserve(m_order.size());
            for (const auto index : m_order) result.push_back(m_systems[index].name);
            return result;
        }
        [[nodiscard]] std::size_t Size() const noexcept { return m_systems.size(); }

    private:
        struct System
        {
            std::string name;
            std::vector<std::string> dependencies;
            UpdateFunction update;
            bool enabled = true;
        };

        std::vector<System> m_systems;
        std::unordered_map<std::string, std::size_t> m_indices;
        std::vector<std::size_t> m_order;
        TickReport m_lastReport;
        std::string m_lastError;
        bool m_dirty = true;
        bool m_executing = false;

        [[nodiscard]] bool SetError(std::string error)
        {
            m_lastError = std::move(error);
            return false;
        }
        void RebuildIndices()
        {
            m_indices.clear();
            for (std::size_t i = 0; i < m_systems.size(); ++i)
                m_indices.emplace(m_systems[i].name, i);
        }
    };
}
