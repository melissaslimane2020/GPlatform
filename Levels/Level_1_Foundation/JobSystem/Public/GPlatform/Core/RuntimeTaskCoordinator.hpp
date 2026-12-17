#pragma once
#include "GPlatform/Core/JobSystem.hpp"
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
namespace GPlatform::Core {
enum class RuntimeResourceAccessMode { Read,Write };
struct RuntimeTaskExecutionReport { std::size_t completedTasks{},executionBatches{},maximumBatchSize{}; };
using RuntimeTaskRunReport = RuntimeTaskExecutionReport;
using RuntimeTaskExecutionWrapper = std::function<std::function<void()>(const std::string&, std::function<void()>)>;
class RuntimeTaskCoordinator {
 struct Task { std::string name;std::vector<std::string> dependencies;std::vector<std::pair<std::string,RuntimeResourceAccessMode>> resources;std::function<void()> execute; };
public:
 bool RegisterTask(std::string name,std::vector<std::string> dependencies,std::vector<std::pair<std::string,RuntimeResourceAccessMode>> resources,std::function<void()> execute);
 RuntimeTaskExecutionReport Execute(JobSystem& jobs, const RuntimeTaskExecutionWrapper& wrapTask = {});
 bool IsExecuting()const noexcept;
private:mutable std::mutex m_mutex;std::vector<Task> m_tasks;bool m_executing{false};
};
}