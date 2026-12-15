#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <future>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    // Dependency-aware frame scheduler. Independent systems with explicit,
    // conflict-free resource declarations may execute concurrently. A failed
    // system blocks its dependents while independent systems continue.
    class SystemScheduler final
    {
    public:
        using UpdateFunction = std::function<bool(double)>;

        struct TickReport
        {
            std::vector<std::string> executed;
            std::vector<std::string> skipped;
            std::vector<std::string> failed;
            std::vector<std::string> parallelExecuted;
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
                std::move(update), {}, {}, false, true});
            m_dirty = true;
            m_lastError.clear();
            return true;
        }

        [[nodiscard]] bool Register(std::string name, UpdateFunction update)
        {
            return Register(std::move(name), {}, std::move(update));
        }

        // Parallel execution is opt-in: every system must declare its resource
        // reads and writes. Undeclared systems remain serial and are never raced.
        // Resource keys describe caller-owned synchronization domains; callbacks
        // must honor these declarations and must not mutate the scheduler itself.
        [[nodiscard]] bool RegisterParallel(std::string name,
            std::vector<std::string> dependencies,
            std::vector<std::string> reads,
            std::vector<std::string> writes,
            UpdateFunction update)
        {
            if (m_executing || name.empty() || !update || m_indices.contains(name))
                return SetError("Invalid or duplicate parallel system registration: " + name);
            std::unordered_set<std::string> unique;
            for (const auto& resource : reads)
                if (resource.empty() || !unique.insert("R:" + resource).second)
                    return SetError("Invalid read resource declaration for system: " + name);
            unique.clear();
            for (const auto& resource : writes)
                if (resource.empty() || !unique.insert(resource).second)
                    return SetError("Invalid write resource declaration for system: " + name);
            for (const auto& resource : writes)
                if (std::find(reads.begin(), reads.end(), resource) != reads.end())
                    return SetError("A resource cannot be declared as both read and write: " + resource);
            if (!Register(std::move(name), std::move(dependencies), std::move(update))) return false;
            auto& system = m_systems.back();
            system.reads = std::move(reads);
            system.writes = std::move(writes);
            system.parallelSafe = true;
            return true;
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
            std::vector<bool> processed(m_systems.size(), false);
            std::size_t remaining = m_order.size();
            while (remaining != 0)
            {
                std::vector<std::size_t> ready;
                for (const auto index : m_order)
                {
                    if (processed[index]) continue;
                    auto& system = m_systems[index];
                    bool dependencyFailed = false;
                    bool dependencyPending = false;
                    for (const auto& dependency : system.dependencies)
                    {
                        if (blocked.contains(dependency)) { dependencyFailed = true; break; }
                        if (!completed.contains(dependency)) dependencyPending = true;
                    }
                    if (!system.enabled || dependencyFailed)
                    {
                        processed[index] = true;
                        --remaining;
                        blocked.insert(system.name);
                        m_lastReport.skipped.push_back(system.name);
                    }
                    else if (!dependencyPending) ready.push_back(index);
                }
                if (ready.empty())
                {
                    if (remaining != 0)
                    {
                        m_lastError = "Scheduler could not make progress through the dependency graph.";
                        m_executing = false;
                        return false;
                    }
                    break;
                }

                // Greedily form a conflict-free batch. Systems without explicit
                // access declarations are deliberately isolated into serial batches.
                std::vector<std::size_t> batch{ready.front()};
                const auto& first = m_systems[ready.front()];
                if (first.parallelSafe)
                {
                    for (std::size_t candidateIndex = 1; candidateIndex < ready.size(); ++candidateIndex)
                    {
                        const auto candidate = ready[candidateIndex];
                        const auto& proposed = m_systems[candidate];
                        if (!proposed.parallelSafe) continue;
                        bool conflict = false;
                        for (const auto selected : batch)
                            if (Conflicts(m_systems[selected], proposed)) { conflict = true; break; }
                        if (!conflict) batch.push_back(candidate);
                    }
                }

                std::vector<bool> succeeded(batch.size(), false);
                if (batch.size() == 1)
                {
                    try { succeeded[0] = m_systems[batch[0]].update(deltaSeconds); }
                    catch (...) { succeeded[0] = false; }
                }
                else
                {
                    std::vector<std::future<bool>> jobs;
                    try
                    {
                        jobs.reserve(batch.size());
                        for (const auto index : batch)
                            jobs.emplace_back(std::async(std::launch::async, [this, index, deltaSeconds]
                            {
                                try { return m_systems[index].update(deltaSeconds); }
                                catch (...) { return false; }
                            }));
                    }
                    catch (...)
                    {
                        jobs.clear();
                        m_executing = false;
                        return SetError("Unable to launch the parallel system batch.");
                    }
                    for (std::size_t i = 0; i < jobs.size(); ++i)
                        try { succeeded[i] = jobs[i].get(); } catch (...) { succeeded[i] = false; }
                }

                for (std::size_t i = 0; i < batch.size(); ++i)
                {
                    const auto index = batch[i];
                    auto& system = m_systems[index];
                    processed[index] = true;
                    --remaining;
                    if (succeeded[i])
                    {
                        completed.insert(system.name);
                        m_lastReport.executed.push_back(system.name);
                        if (batch.size() > 1) m_lastReport.parallelExecuted.push_back(system.name);
                    }
                    else
                    {
                        blocked.insert(system.name);
                        m_lastReport.failed.push_back(system.name);
                    }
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
            std::vector<std::string> reads;
            std::vector<std::string> writes;
            bool parallelSafe = false;
            bool enabled = true;
        };

        std::vector<System> m_systems;
        std::unordered_map<std::string, std::size_t> m_indices;
        std::vector<std::size_t> m_order;
        TickReport m_lastReport;
        std::string m_lastError;
        bool m_dirty = true;
        bool m_executing = false;

        [[nodiscard]] static bool Conflicts(const System& a, const System& b)
        {
            for (const auto& resource : a.writes)
                if (std::find(b.writes.begin(), b.writes.end(), resource) != b.writes.end() ||
                    std::find(b.reads.begin(), b.reads.end(), resource) != b.reads.end()) return true;
            for (const auto& resource : b.writes)
                if (std::find(a.reads.begin(), a.reads.end(), resource) != a.reads.end()) return true;
            return false;
        }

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
