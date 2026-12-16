#include "Engine/Tasks/RealTimeTaskScheduler.hpp"
#include <cassert>
#include <chrono>
#include <stdexcept>
int main(){
 using namespace std::chrono_literals;Engine::RealTimeTaskScheduler scheduler(2);Engine::RealTimeTaskOptions options;options.relative_deadline=1s;options.execution_budget=500ms;
 auto failed=scheduler.submit(options,[]{throw std::runtime_error("expected failure");});assert(failed.get().status==Engine::RealTimeTaskStatus::Failed);
 auto recovered=scheduler.submit(options,[]{});assert(recovered.get().status==Engine::RealTimeTaskStatus::Completed);
 scheduler.shutdown();auto stats=scheduler.stats();assert(stats.submitted==2&&stats.completed==2&&stats.failed==1);
}