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
 Engine::RealTimeTaskScheduler selfShutdown(2);Engine::RealTimeTaskOptions selfOptions;selfOptions.relative_deadline=5s;selfOptions.execution_budget=2s;
 auto selfRequest=selfShutdown.submit(selfOptions,[&]{selfShutdown.shutdown();});assert(selfRequest.get().status==Engine::RealTimeTaskStatus::Completed);selfShutdown.shutdown();assert(selfShutdown.stats().completed==1);
 Engine::RealTimeTaskScheduler concurrentShutdown(4);std::atomic<int>drained{0};std::vector<std::future<Engine::RealTimeTaskResult>>pending;
 for(int i=0;i<500;++i)pending.push_back(concurrentShutdown.submit(options,[&]{drained.fetch_add(1,std::memory_order_relaxed);}));
 std::vector<std::thread>callers;for(int i=0;i<4;++i)callers.emplace_back([&]{concurrentShutdown.shutdown();});for(auto&caller:callers)caller.join();
 for(auto&future:pending)assert(future.get().status==Engine::RealTimeTaskStatus::Completed);assert(drained==500);auto stopped=concurrentShutdown.stats();assert(stopped.submitted==500&&stopped.completed==500&&stopped.queued==0&&stopped.active==0);
}
