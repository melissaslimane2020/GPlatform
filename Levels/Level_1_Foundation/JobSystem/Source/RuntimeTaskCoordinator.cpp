#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"
#include <algorithm>
#include <future>
#include <stdexcept>
namespace GPlatform::Core {
bool RuntimeTaskCoordinator::RegisterTask(std::string name,std::vector<std::string> deps,std::vector<std::pair<std::string,RuntimeResourceAccessMode>> resources,std::function<void()> fn){
 if(name.empty()||!fn)return false;std::scoped_lock l(m_mutex);if(m_executing)return false;
 if(std::any_of(m_tasks.begin(),m_tasks.end(),[&](const Task&t){return t.name==name;}))return false;
 m_tasks.push_back({std::move(name),std::move(deps),std::move(resources),std::move(fn)});return true;
}
bool RuntimeTaskCoordinator::IsExecuting()const noexcept{std::scoped_lock l(m_mutex);return m_executing;}
RuntimeTaskExecutionReport RuntimeTaskCoordinator::Execute(JobSystem& jobs,const RuntimeTaskExecutionWrapper& wrapTask){
 std::vector<Task> tasks;{std::scoped_lock l(m_mutex);if(m_executing)throw std::logic_error("coordinator is already executing");m_executing=true;tasks=m_tasks;}
 struct Reset{RuntimeTaskCoordinator& c;~Reset(){std::scoped_lock l(c.m_mutex);c.m_executing=false;}} reset{*this};
 const std::size_t n=tasks.size();std::unordered_map<std::string,std::size_t> ids;for(std::size_t i=0;i<n;++i)ids.emplace(tasks[i].name,i);
 std::vector<std::vector<std::size_t>> edges(n);std::vector<std::size_t> indegree(n);
 auto add=[&](std::size_t a,std::size_t b){if(a==b)throw std::logic_error("runtime task dependency cycle");if(std::find(edges[a].begin(),edges[a].end(),b)==edges[a].end()){edges[a].push_back(b);++indegree[b];}};
 for(std::size_t i=0;i<n;++i)for(const auto& d:tasks[i].dependencies){auto it=ids.find(d);if(it==ids.end())throw std::logic_error("unknown runtime task dependency: "+d);add(it->second,i);}
 for(std::size_t i=0;i<n;++i)for(std::size_t j=i+1;j<n;++j)for(const auto& a:tasks[i].resources)for(const auto& b:tasks[j].resources)if(a.first==b.first&&(a.second==RuntimeResourceAccessMode::Write||b.second==RuntimeResourceAccessMode::Write))add(i,j);
 RuntimeTaskExecutionReport report;std::size_t completed=0;std::vector<bool> done(n,false);
 while(completed<n){std::vector<std::size_t> batch;for(std::size_t i=0;i<n;++i)if(!done[i]&&indegree[i]==0)batch.push_back(i);if(batch.empty())throw std::logic_error("runtime task dependency cycle detected");
 std::vector<std::future<void>> futures;futures.reserve(batch.size());for(auto i:batch){auto callable=tasks[i].execute;if(wrapTask)callable=wrapTask(tasks[i].name,std::move(callable));futures.push_back(jobs.Submit(std::move(callable)));}
 std::exception_ptr failure;for(auto& f:futures)try{f.get();}catch(...){if(!failure)failure=std::current_exception();}
 if(failure)std::rethrow_exception(failure);
 for(auto i:batch){done[i]=true;++completed;for(auto j:edges[i])--indegree[j];}
 ++report.executionBatches;report.maximumBatchSize=std::max(report.maximumBatchSize,batch.size());
 }
 report.completedTasks=completed;return report;
}
}