#include "Engine/Tasks/TaskGraph.hpp"
#include <algorithm>
#include <future>
#include <set>
namespace Engine {
Result<void> TaskGraph::add(std::string id,std::vector<std::string> deps,std::function<Result<void>()> fn,TaskGraphOptions o){if(id.empty()||!fn||o.timeout.count()<0)return Result<void>::failure(ErrorCode::InvalidArgument,"Task id, callable, and non-negative timeout are required");if(nodes_.contains(id))return Result<void>::failure(ErrorCode::AlreadyExists,"Duplicate task",id);if(std::find(deps.begin(),deps.end(),id)!=deps.end())return Result<void>::failure(ErrorCode::InvalidArgument,"Task cannot depend on itself",id);nodes_.emplace(id,Node{id,std::move(deps),std::move(fn),o});return Result<void>::success();}
Result<std::map<std::string,TaskOutcome,std::less<>>> TaskGraph::execute(ThreadPool& pool)const{
 std::map<std::string,TaskOutcome,std::less<>> results;std::set<std::string,std::less<>> pending;for(auto& [id,_]:nodes_)pending.insert(id);
 for(auto& [id,n]:nodes_)for(auto& d:n.dependencies)if(!nodes_.contains(d))return Result<std::map<std::string,TaskOutcome,std::less<>>>::failure(ErrorCode::NotFound,"Unknown dependency "+d,id);
 while(!pending.empty()){
  std::vector<const Node*> ready;for(auto& id:pending){auto& n=nodes_.at(id);bool all=true;for(auto& d:n.dependencies)if(!results.contains(d)){all=false;break;}if(all)ready.push_back(&n);}
  if(ready.empty())return Result<std::map<std::string,TaskOutcome,std::less<>>>::failure(ErrorCode::InvalidArgument,"Task graph contains a cycle");
  std::stable_sort(ready.begin(),ready.end(),[](auto a,auto b){return a->options.priority>b->options.priority;});
  std::vector<std::pair<std::string,std::future<TaskOutcome>>> futures;
  for(auto n:ready){bool failed=false;for(auto& d:n->dependencies)if(results.at(d).status!=TaskStatus::Succeeded){failed=true;break;}if(failed){results[n->id]={TaskStatus::DependencyFailed,0,{ErrorCode::InvalidState,"Dependency did not succeed",n->id}};continue;}
   futures.emplace_back(n->id,pool.submit([n](){TaskOutcome out;auto start=std::chrono::steady_clock::now();for(unsigned attempt=0;attempt<=n->options.max_retries;++attempt){out.attempts=attempt+1;if(n->options.timeout.count()>0&&std::chrono::steady_clock::now()-start>=n->options.timeout){out.status=TaskStatus::DeadlineExceeded;out.error={ErrorCode::Timeout,"Task deadline exceeded",n->id};return out;}try{auto r=n->work();if(n->options.timeout.count()>0&&std::chrono::steady_clock::now()-start>n->options.timeout){out.status=TaskStatus::DeadlineExceeded;out.error={ErrorCode::Timeout,"Task exceeded its deadline (cooperative; work is not forcibly interrupted)",n->id};return out;}if(r){out.status=TaskStatus::Succeeded;return out;}out.error=r.error();}catch(const std::exception& e){out.error={ErrorCode::Internal,e.what(),n->id};}catch(...){out.error={ErrorCode::Internal,"Unknown task exception",n->id};}if(n->options.timeout.count()>0&&std::chrono::steady_clock::now()-start>=n->options.timeout){out.status=TaskStatus::DeadlineExceeded;out.error={ErrorCode::Timeout,"Task deadline exceeded",n->id};return out;}}out.status=TaskStatus::Failed;return out;}));
  }
  for(auto& [id,f]:futures)results[id]=f.get();for(auto n:ready)pending.erase(n->id);
 }
 return Result<std::map<std::string,TaskOutcome,std::less<>>>::success(std::move(results));
}
}
