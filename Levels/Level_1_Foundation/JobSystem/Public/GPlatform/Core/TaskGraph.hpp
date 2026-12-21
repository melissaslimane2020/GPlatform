#pragma once

#include "GPlatform/Core/JobSystem.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <chrono>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    class TaskGraph;

    // Typed result handles remain valid independently of the graph's storage.
    template<class T>
    class TaskHandle
    {
    public:
        TaskHandle() = default;
        std::size_t Id() const noexcept { return m_id; }
        bool Valid() const noexcept { return m_future.valid(); }
        const std::shared_future<T>& Result() const noexcept { return m_future; }
        T Get() const requires (!std::is_void_v<T>) { return m_future.get(); }
        void Get() const requires std::is_void_v<T> { m_future.get(); }

    private:
        friend class TaskGraph;
        TaskHandle(const std::uint64_t graphId, std::size_t id, std::shared_future<T> future)
            : m_graphId(graphId), m_id(id), m_future(std::move(future)) {}
        std::uint64_t m_graphId{};
        std::size_t m_id{};
        std::shared_future<T> m_future;
    };

    struct TaskGraphCriticalPath
    {
        std::vector<std::string> taskNames;
        std::chrono::nanoseconds estimatedDuration{};
    };

    struct TaskGraphExecutionReport
    {
        std::size_t completedTasks{};
        std::size_t executionBatches{};
        std::size_t maximumBatchSize{};
        std::chrono::nanoseconds criticalPathEstimate{};
    };

    // A single-use, typed DAG. Callables own their captures; dependencies only
    // gate readiness, while typed results are consumed through TaskHandle<T>.
    class TaskGraph
    {
        struct Node
        {
            std::string name;
            std::chrono::nanoseconds estimate{};
            std::vector<std::size_t> dependencies;
            std::vector<std::size_t> dependents;
            std::function<void()> execute;
        };

    public:
        TaskGraph() : m_graphId(NextGraphId()) {}
        TaskGraph(const TaskGraph&) = delete;
        TaskGraph& operator=(const TaskGraph&) = delete;
        TaskGraph(TaskGraph&&) = delete;
        TaskGraph& operator=(TaskGraph&&) = delete;

        template<class F>
        auto AddTask(std::string name, F&& callable,
            const std::chrono::nanoseconds estimate = std::chrono::nanoseconds::zero())
        {
            EnsureMutable();
            using Result = std::invoke_result_t<std::decay_t<F>>;
            if (name.empty() || estimate < std::chrono::nanoseconds::zero())
                throw std::invalid_argument("TaskGraph task name and estimate must be valid");

            auto task = std::make_shared<std::packaged_task<Result()>>(
                std::forward<F>(callable));
            auto future = task->get_future().share();
            const auto id = m_nodes.size();
            Node node;
            node.name = std::move(name);
            node.estimate = estimate;
            node.execute = [task] { (*task)(); };
            m_nodes.push_back(std::move(node));
            return TaskHandle<Result>(m_graphId, id, std::move(future));
        }

        template<class Before, class After>
        void AddDependency(const TaskHandle<Before>& before, const TaskHandle<After>& after)
        {
            EnsureMutable();
            if (!before.Valid() || !after.Valid() ||
                before.m_graphId != m_graphId || after.m_graphId != m_graphId ||
                before.Id() >= m_nodes.size() || after.Id() >= m_nodes.size() ||
                before.Id() == after.Id())
                throw std::invalid_argument("TaskGraph dependency handle is invalid");
            auto& dependencies = m_nodes[after.Id()].dependencies;
            auto& dependents = m_nodes[before.Id()].dependents;
            if (std::find(dependencies.begin(), dependencies.end(), before.Id()) != dependencies.end())
                return;
            // Reserve both sides before mutating either adjacency list. This
            // keeps the DAG consistent if allocation fails.
            dependencies.reserve(dependencies.size() + 1);
            dependents.reserve(dependents.size() + 1);
            dependencies.push_back(before.Id());
            dependents.push_back(after.Id());
        }

        template<class Before, class After>
        bool RemoveDependency(const TaskHandle<Before>& before, const TaskHandle<After>& after)
        {
            EnsureMutable();
            if (!before.Valid() || !after.Valid() ||
                before.m_graphId != m_graphId || after.m_graphId != m_graphId ||
                before.Id() >= m_nodes.size() || after.Id() >= m_nodes.size())
                throw std::invalid_argument("TaskGraph dependency handle is invalid");

            auto& dependencies = m_nodes[after.Id()].dependencies;
            const auto dependency = std::find(dependencies.begin(), dependencies.end(), before.Id());
            if (dependency == dependencies.end())
                return false;

            auto& dependents = m_nodes[before.Id()].dependents;
            const auto dependent = std::find(dependents.begin(), dependents.end(), after.Id());
            if (dependent == dependents.end())
                throw std::logic_error("TaskGraph adjacency lists are inconsistent");

            dependencies.erase(dependency);
            dependents.erase(dependent);
            return true;
        }

        TaskGraphCriticalPath CriticalPath() const
        {
            const auto order = TopologicalOrder();
            std::vector<std::chrono::nanoseconds> distance(m_nodes.size());
            std::vector<std::size_t> previous(m_nodes.size(), m_nodes.size());
            for (const auto id : order)
            {
                auto best = std::chrono::nanoseconds::zero();
                bool hasPredecessor = false;
                for (const auto dependency : m_nodes[id].dependencies)
                {
                    if (!hasPredecessor || distance[dependency] > best)
                    {
                        best = distance[dependency];
                        previous[id] = dependency;
                        hasPredecessor = true;
                    }
                }
                distance[id] = SaturatingAdd(best, m_nodes[id].estimate);
            }

            TaskGraphCriticalPath result;
            if (order.empty()) return result;
            auto last = order.front();
            for (const auto id : order)
                if (distance[id] > distance[last] ||
                    (distance[id] == distance[last] && previous[id] != m_nodes.size()))
                    last = id;
            result.estimatedDuration = distance[last];
            for (auto id = last; id != m_nodes.size(); id = previous[id])
                result.taskNames.push_back(m_nodes[id].name);
            std::reverse(result.taskNames.begin(), result.taskNames.end());
            return result;
        }

        TaskGraphExecutionReport Execute(JobSystem& jobs)
        {
            EnsureMutable();
            if (jobs.CurrentWorkerIndex() != JobSystem::ExternalThreadIndex)
                throw std::logic_error("TaskGraph::Execute cannot block a JobSystem worker");
            // Validate and prepare before consuming the graph. A rejected
            // cyclic graph or an allocation failure before submission remains
            // repairable by its owner.
            const auto order = TopologicalOrder();
            std::vector<std::size_t> remaining(m_nodes.size());
            for (std::size_t id = 0; id < m_nodes.size(); ++id)
                remaining[id] = m_nodes[id].dependencies.size();

            TaskGraphExecutionReport report;
            report.criticalPathEstimate = CriticalPathEstimateFromOrder(order);
            std::size_t completed = 0;
            bool executionStarted = false;
            while (completed < m_nodes.size())
            {
                std::vector<std::size_t> ready;
                for (const auto id : order)
                    if (remaining[id] == 0 && m_nodes[id].execute)
                        ready.push_back(id);
                if (ready.empty())
                    throw std::logic_error("TaskGraph has no runnable node; dependency cycle detected");

                std::vector<std::pair<std::size_t, std::future<void>>> futures;
                futures.reserve(ready.size());
                std::exception_ptr submissionFailure;
                for (const auto id : ready)
                {
                    try
                    {
                        auto future = jobs.Submit(m_nodes[id].execute);
                        if (!executionStarted)
                        {
                            m_executed = true;
                            executionStarted = true;
                        }
                        m_nodes[id].execute = {};
                        futures.emplace_back(id, std::move(future));
                    }
                    catch (...)
                    {
                        submissionFailure = std::current_exception();
                        break;
                    }
                }

                std::exception_ptr taskFailure;
                for (auto& submitted : futures)
                {
                    try { submitted.second.get(); }
                    catch (...)
                    {
                        if (!taskFailure) taskFailure = std::current_exception();
                    }
                }
                if (submissionFailure) std::rethrow_exception(submissionFailure);
                if (taskFailure) std::rethrow_exception(taskFailure);

                for (const auto id : ready)
                {
                    ++completed;
                    for (const auto dependent : m_nodes[id].dependents)
                        --remaining[dependent];
                }
                ++report.executionBatches;
                report.maximumBatchSize = std::max(report.maximumBatchSize, ready.size());
            }
            m_executed = true;
            report.completedTasks = completed;
            return report;
        }

        std::size_t Size() const noexcept { return m_nodes.size(); }

    private:
        static std::chrono::nanoseconds SaturatingAdd(
            const std::chrono::nanoseconds left,
            const std::chrono::nanoseconds right) noexcept
        {
            const auto maximum = std::chrono::nanoseconds::max();
            return right > maximum - left ? maximum : left + right;
        }

        static std::uint64_t NextGraphId() noexcept
        {
            static std::atomic<std::uint64_t> next{1};
            return next.fetch_add(1, std::memory_order_relaxed);
        }

        void EnsureMutable() const
        {
            if (m_executed)
                throw std::logic_error("TaskGraph is single-use and has already executed");
        }

        std::vector<std::size_t> TopologicalOrder() const
        {
            std::vector<std::size_t> indegree(m_nodes.size());
            std::vector<std::size_t> ready;
            for (std::size_t id = 0; id < m_nodes.size(); ++id)
            {
                indegree[id] = m_nodes[id].dependencies.size();
                if (indegree[id] == 0) ready.push_back(id);
            }
            std::vector<std::size_t> order;
            order.reserve(m_nodes.size());
            for (std::size_t cursor = 0; cursor < ready.size(); ++cursor)
            {
                const auto id = ready[cursor];
                order.push_back(id);
                for (const auto dependent : m_nodes[id].dependents)
                    if (--indegree[dependent] == 0) ready.push_back(dependent);
            }
            if (order.size() != m_nodes.size())
                throw std::logic_error("TaskGraph dependency cycle detected");
            return order;
        }

        std::chrono::nanoseconds CriticalPathEstimateFromOrder(
            const std::vector<std::size_t>& order) const
        {
            std::vector<std::chrono::nanoseconds> distance(m_nodes.size());
            for (const auto id : order)
            {
                auto best = std::chrono::nanoseconds::zero();
                for (const auto dependency : m_nodes[id].dependencies)
                    best = std::max(best, distance[dependency]);
                distance[id] = SaturatingAdd(best, m_nodes[id].estimate);
            }
            return distance.empty() ? std::chrono::nanoseconds::zero()
                : *std::max_element(distance.begin(), distance.end());
        }

        const std::uint64_t m_graphId;
        std::vector<Node> m_nodes;
        bool m_executed{false};
    };
}
