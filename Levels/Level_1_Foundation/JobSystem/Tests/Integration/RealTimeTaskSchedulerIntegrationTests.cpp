#include "Engine/Tasks/RealTimeTaskScheduler.hpp"
#include <cassert>
#include <chrono>
#include <atomic>
int main(){
 using namespace std::chrono_literals;Engine::RealTimeTaskScheduler scheduler(2);std::atomic<int> calls{0};
 Engine::RealTimeTaskOptions options;options.relative_deadline=1s;options.execution_budget=500ms;
 auto a=scheduler.submit(options,[&]{calls.fetch_add(1);});auto b=scheduler.submit(options,[&]{calls.fetch_add(1);});
 auto ra=a.get(),rb=b.get();assert(calls==2);
 assert(ra.status==Engine::RealTimeTaskStatus::Completed||ra.status==Engine::RealTimeTaskStatus::DeadlineMissed);
 assert(rb.status==Engine::RealTimeTaskStatus::Completed||rb.status==Engine::RealTimeTaskStatus::DeadlineMissed);
 scheduler.shutdown();
}