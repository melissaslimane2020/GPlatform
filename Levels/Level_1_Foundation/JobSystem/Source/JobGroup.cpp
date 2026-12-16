#include "GPlatform/Core/JobGroup.hpp"
namespace GPlatform::Core {
JobBatchResult JobGroup::SubmitBatch(std::vector<std::function<void(std::stop_token)>> tasks,JobPriority priority) {
 JobBatchResult result; result.jobs.reserve(tasks.size());
 for(auto& task:tasks) { try { result.jobs.push_back(Submit(std::move(task),priority)); } catch(...) { result.fullySubmitted=false; break; } }
 return result;
}
}