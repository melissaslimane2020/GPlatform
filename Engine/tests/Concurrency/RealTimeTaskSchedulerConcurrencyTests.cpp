#include "Engine/Tasks/RealTimeTaskScheduler.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <future>
#include <vector>
int main(){
 using namespace std::chrono_literals;Engine::RealTimeTaskScheduler scheduler(4);std::atomic<int> count{0};
 std::vector<std::future<Engine::RealTimeTaskResult>> futures;Engine::RealTimeTaskOptions options;options.relative_deadline=30s;options.execution_budget=10s;
 for(int i=0;i<4000;++i)futures.push_back(scheduler.submit(options,[&]{count.fetch_add(1,std::memory_order_relaxed);}));
 for(auto& f:futures){auto r=f.get();assert(r.status==Engine::RealTimeTaskStatus::Completed||r.status==Engine::RealTimeTaskStatus::DeadlineMissed);}
 assert(count==4000);auto s=scheduler.stats();assert(s.submitted==4000&&s.completed==4000&&s.queued==0&&s.active==0);
}