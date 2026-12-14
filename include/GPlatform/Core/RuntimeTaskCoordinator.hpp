#pragma once

#include "GPlatform/Core/JobSystem.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <functional>
#include <future>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    enum class RuntimeResourceAccessMode
    {
        Read,
        Write
    };

    struct RuntimeResourceAccess
    {
        std::string resource;
        RuntimeResourceAccessMode mode = RuntimeResourceAccessMode::Read;
    };

    struct RuntimeTaskRunReport
    {
        std::size_t completedTasks = 0;
        std::size_t executionBatches = 0;
        std::size_t maximumBatchSize = 0;
    };

    // Coordinates independent runtime work on the engine JobSystem.
    // Every task must declare every shared resource it reads or writes.
    // Read/read access may overlap; any access involving a writer is ordered
    // by registration order unless an explicit dependency already orders it.
    class RuntimeTaskCoordinator final
    {
    public:
        using TaskFunction = std::function<void()>;
        using FaultHandler = std::function<void(const std::string&, const std::string&)>;

        void SetFaultHandler(FaultHandler handler)
        {
            std::scoped_lock lock(m_mutex);
            if (!m_executing.load(std::memory_order_acquire)) m_faultHandler = std::move(handler);
        }

        [[nodiscard]] bool RegisterTask(std::string name,
            std::vector<std::string> dependencies,
            std::vector<RuntimeResourceAccess> accesses,
            TaskFunction execute)
        {
            std::scoped_lock lock(m_mutex);
            if (m_executing.load(std::memory_order_acquire) || name.empty() || !execute)
                return false;
            if (std::any_of(m_tasks.begin(), m_tasks.end(),
                [&](const Task& task) { return task.name == name; }))
                return false;

            for (const auto& dependency : dependencies)
                if (dependency.empty() || dependency == name) return false;

            for (const auto& access : accesses)
                if (access.resource.empty()) return false;

            m_tasks.push_back(Task{std::move(name), std::move(dependencies),
                std::move(accesses), std::move(execute), true});
            return true;
        }

        [[nodiscard]] bool UnregisterTask(const std::string& name)
        {
            std::scoped_lock lock(m_mutex);
            if (m_executing.load(std::memory_order_acquire)) return false;
            const auto found = std::find_if(m_tasks.begin(), m_tasks.end(),
                [&](const Task& task) { return task.name == name; });
            if (found == m_tasks.end()) return false;
            m_tasks.erase(found);
            return true;
        }

        [[nodiscard]] bool SetEnabled(const std::string& name, bool enabled)
        {
            std::scoped_lock lock(m_mutex);
            if (m_executing.load(std::memory_order_acquire)) return false;
            const auto found = std::find_if(m_tasks.begin(), m_tasks.end(),
                [&](const Task& task) { return task.name == name; });
            if (found == m_tasks.end()) return false;
            found->enabled = enabled;
            return true;
        }

        [[nodiscard]] RuntimeTaskRunReport Execute(JobSystem& jobs)
        {
            {
                std::scoped_lock lock(m_mutex);
                if (m_executing.load(std::memory_order_acquire))
                    throw std::logic_error("Runtime task coordination is not reentrant.");
                m_executing.store(true, std::memory_order_release);
            }

            struct ExecutionGuard
            {
                std::atomic_bool& executing;
                ~ExecutionGuard() { executing.store(false, std::memory_order_release); }
            } guard{m_executing};

            std::vector<Task> tasks;
            FaultHandler faultHandler;
            {
                std::scoped_lock lock(m_mutex);
                for (const auto& task : m_tasks)
                    if (task.enabled) tasks.push_back(task);
                faultHandler = m_faultHandler;
            }

            if (!jobs.IsRunning())
                throw std::logic_error("Runtime task coordination requires a running JobSystem.");

            RuntimeTaskRunReport report{};
            const std::size_t count = tasks.size();
            if (count == 0) return report;

            std::unordered_map<std::string, std::size_t> indices;
            indices.reserve(count);
            for (std::size_t i = 0; i < count; ++i)
                indices.emplace(tasks[i].name, i);

            std::vector<std::vector<std::size_t>> outgoing(count);
            std::vector<std::size_t> indegree(count, 0);
            const auto addEdge = [&](std::size_t from, std::size_t to)
            {
                auto& edges = outgoing[from];
                if (std::find(edges.begin(), edges.end(), to) == edges.end())
                {
                    edges.push_back(to);
                    ++indegree[to];
                }
            };

            for (std::size_t i = 0; i < count; ++i)
            {
                for (const auto& dependency : tasks[i].dependencies)
                {
                    const auto found = indices.find(dependency);
                    if (found == indices.end())
                        throw std::invalid_argument("Unknown or disabled runtime task dependency: " + dependency);
                    addEdge(found->second, i);
                }
            }

            // Preserve an explicit dependency direction when one already orders
            // a conflicting pair. Otherwise use registration order as the stable
            // tie-breaker for the generated resource-hazard edge.
            const auto hasPath = [&](std::size_t source, std::size_t target)
            {
                std::vector<bool> visited(count, false);
                std::vector<std::size_t> pending{source};
                while (!pending.empty())
                {
                    const auto current = pending.back();
                    pending.pop_back();
                    if (current == target) return true;
                    if (visited[current]) continue;
                    visited[current] = true;
                    for (const auto next : outgoing[current])
                        if (!visited[next]) pending.push_back(next);
                }
                return false;
            };

            for (std::size_t i = 0; i < count; ++i)
            {
                for (std::size_t j = i + 1; j < count; ++j)
                {
                    bool conflict = false;
                    for (const auto& left : tasks[i].accesses)
                    {
                        for (const auto& right : tasks[j].accesses)
                        {
                            if (left.resource == right.resource &&
                                (left.mode == RuntimeResourceAccessMode::Write ||
                                 right.mode == RuntimeResourceAccessMode::Write))
                            {
                                conflict = true;
                                break;
                            }
                        }
                        if (conflict) break;
                    }
                    if (conflict && !hasPath(i, j) && !hasPath(j, i))
                        addEdge(i, j);
                }
            }

            std::vector<std::size_t> ready;
            for (std::size_t i = 0; i < count; ++i)
                if (indegree[i] == 0) ready.push_back(i);

            std::size_t scheduled = 0;
            while (!ready.empty())
            {
                // All tasks in a ready batch have satisfied every explicit and
                // resource-hazard edge, so they can safely execute concurrently.
                std::vector<std::future<void>> futures;
                futures.reserve(ready.size());
                std::exception_ptr submissionFailure;
                for (const auto index : ready)
                {
                    try
                    {
                        futures.push_back(jobs.Submit([task = tasks[index].execute,
                            taskName = tasks[index].name, faultHandler]
                        {
                            try { task(); }
                            catch (const std::exception& error)
                            {
                                if (faultHandler) faultHandler(taskName, error.what());
                                throw;
                            }
                            catch (...)
                            {
                                if (faultHandler) faultHandler(taskName, "Unknown non-standard task exception.");
                                throw;
                            }
                        }));
                    }
                    catch (...)
                    {
                        submissionFailure = std::current_exception();
                        break;
                    }
                }

                std::exception_ptr taskFailure = submissionFailure;
                for (auto& future : futures)
                {
                    try { future.get(); }
                    catch (...) { if (!taskFailure) taskFailure = std::current_exception(); }
                }
                if (taskFailure) std::rethrow_exception(taskFailure);

                ++report.executionBatches;
                report.maximumBatchSize = (std::max)(report.maximumBatchSize, ready.size());
                report.completedTasks += ready.size();
                scheduled += ready.size();

                std::vector<std::size_t> next;
                for (const auto current : ready)
                {
                    for (const auto dependent : outgoing[current])
                    {
                        if (--indegree[dependent] == 0)
                            next.push_back(dependent);
                    }
                }
                std::sort(next.begin(), next.end());
                ready = std::move(next);
            }

            if (scheduled != count)
                throw std::logic_error("Runtime task dependency graph contains a cycle.");
            return report;
        }

        [[nodiscard]] bool IsExecuting() const noexcept
        {
            return m_executing.load(std::memory_order_acquire);
        }

        [[nodiscard]] std::size_t TaskCount() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_tasks.size();
        }

    private:
        struct Task
        {
            std::string name;
            std::vector<std::string> dependencies;
            std::vector<RuntimeResourceAccess> accesses;
            TaskFunction execute;
            bool enabled;
        };

        mutable std::mutex m_mutex;
        std::vector<Task> m_tasks;
        FaultHandler m_faultHandler;
        std::atomic_bool m_executing{false};
    };
}
