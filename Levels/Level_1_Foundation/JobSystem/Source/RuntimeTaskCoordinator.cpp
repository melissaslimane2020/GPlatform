#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"

#include <algorithm>
#include <exception>
#include <future>
#include <memory>
#include <stdexcept>
#include <unordered_map>

namespace GPlatform::Core
{
    bool RuntimeTaskCoordinator::RegisterTask(
        std::string name,
        std::vector<std::string> dependencies,
        std::vector<std::pair<std::string, RuntimeResourceAccessMode>> resources,
        std::function<void()> execute)
    {
        if (name.empty() || !execute)
            return false;

        std::scoped_lock lock(m_mutex);
        if (m_executing)
            return false;

        if (std::any_of(m_tasks.begin(), m_tasks.end(),
            [&name](const Task& task) { return task.name == name; }))
            return false;

        m_tasks.push_back({std::move(name), std::move(dependencies),
            std::move(resources), std::move(execute)});
        return true;
    }

    bool RuntimeTaskCoordinator::IsExecuting() const noexcept
    {
        std::scoped_lock lock(m_mutex);
        return m_executing;
    }

    RuntimeTaskExecutionReport RuntimeTaskCoordinator::Execute(
        JobSystem& jobs,
        const RuntimeTaskExecutionWrapper& wrapTask)
    {
        if (jobs.CurrentWorkerIndex() != JobSystem::ExternalThreadIndex)
            throw std::logic_error(
                "RuntimeTaskCoordinator::Execute cannot block a JobSystem worker");

        std::vector<Task> tasks;
        bool executionStateAcquired = false;
        auto resetFunction = [this, &executionStateAcquired](RuntimeTaskCoordinator*)
        {
            if (!executionStateAcquired)
                return;
            std::scoped_lock lock(m_mutex);
            m_executing = false;
        };
        // A custom deleter provides scope-exit behavior without a helper type
        // that would need independent access to the coordinator's internals.
        std::unique_ptr<RuntimeTaskCoordinator, decltype(resetFunction)> reset(
            this, std::move(resetFunction));

        {
            std::scoped_lock lock(m_mutex);
            if (m_executing)
                throw std::logic_error("coordinator is already executing");

            m_executing = true;
            executionStateAcquired = true;
            // The reset guard already exists. If copying tasks throws (for
            // example, allocation failure), m_executing is still restored.
            tasks = m_tasks;
        }

        const std::size_t count = tasks.size();
        std::unordered_map<std::string, std::size_t> ids;
        ids.reserve(count);
        for (std::size_t index = 0; index < count; ++index)
            ids.emplace(tasks[index].name, index);

        std::vector<std::vector<std::size_t>> edges(count);
        std::vector<std::size_t> indegree(count);
        const auto addEdge = [&edges, &indegree](const std::size_t before,
            const std::size_t after)
        {
            if (before == after)
                throw std::logic_error("runtime task dependency cycle");
            auto& outgoing = edges[before];
            if (std::find(outgoing.begin(), outgoing.end(), after) == outgoing.end())
            {
                outgoing.push_back(after);
                ++indegree[after];
            }
        };

        for (std::size_t index = 0; index < count; ++index)
        {
            for (const auto& dependency : tasks[index].dependencies)
            {
                const auto found = ids.find(dependency);
                if (found == ids.end())
                    throw std::logic_error("unknown runtime task dependency: " + dependency);
                addEdge(found->second, index);
            }
        }

        // Resource hazards are serialized in registration order. This is an
        // explicit deterministic policy, not a claim of priority scheduling.
        for (std::size_t left = 0; left < count; ++left)
        {
            for (std::size_t right = left + 1; right < count; ++right)
            {
                for (const auto& leftAccess : tasks[left].resources)
                {
                    for (const auto& rightAccess : tasks[right].resources)
                    {
                        if (leftAccess.first == rightAccess.first &&
                            (leftAccess.second == RuntimeResourceAccessMode::Write ||
                                rightAccess.second == RuntimeResourceAccessMode::Write))
                            addEdge(left, right);
                    }
                }
            }
        }

        RuntimeTaskExecutionReport report;
        std::size_t completed = 0;
        std::vector<bool> done(count, false);
        while (completed < count)
        {
            std::vector<std::size_t> batch;
            for (std::size_t index = 0; index < count; ++index)
                if (!done[index] && indegree[index] == 0)
                    batch.push_back(index);

            if (batch.empty())
                throw std::logic_error("runtime task dependency cycle detected");

            std::vector<std::future<void>> futures;
            futures.reserve(batch.size());
            std::exception_ptr submissionFailure;
            for (const auto index : batch)
            {
                try
                {
                    auto callable = tasks[index].execute;
                    if (wrapTask)
                        callable = wrapTask(tasks[index].name, std::move(callable));
                    futures.push_back(jobs.Submit(std::move(callable)));
                }
                catch (...)
                {
                    submissionFailure = std::current_exception();
                    break;
                }
            }

            std::exception_ptr taskFailure;
            for (auto& future : futures)
            {
                try
                {
                    future.get();
                }
                catch (...)
                {
                    if (!taskFailure)
                        taskFailure = std::current_exception();
                }
            }

            if (submissionFailure)
                std::rethrow_exception(submissionFailure);
            if (taskFailure)
                std::rethrow_exception(taskFailure);

            for (const auto index : batch)
            {
                done[index] = true;
                ++completed;
                for (const auto dependent : edges[index])
                    --indegree[dependent];
            }

            ++report.executionBatches;
            report.maximumBatchSize = std::max(report.maximumBatchSize, batch.size());
        }

        report.completedTasks = completed;
        return report;
    }
}
