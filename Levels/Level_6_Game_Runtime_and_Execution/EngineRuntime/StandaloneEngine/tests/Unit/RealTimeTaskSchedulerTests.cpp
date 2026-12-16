#include "Engine/Tasks/RealTimeTaskScheduler.hpp"
#include <cassert>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>
int main(){
 using namespace std::chrono_literals;Engine::RealTimeTaskScheduler scheduler(1);
 std::promise<void> entered,release;auto gate=release.get_future().share();
 auto blocker=scheduler.submit({},[&]{entered.set_value();gate.wait();});entered.get_future().wait();
 Engine::RealTimeTaskOptions later;later.relative_deadline=500ms;later.execution_budget=200ms;
 Engine::RealTimeTaskOptions urgent=later;urgent.relative_deadline=100ms;
 std::vector<int> order;auto a=scheduler.submit(later,[&]{order.push_back(2);});auto b=scheduler.submit(urgent,[&]{order.push_back(1);});
 release.set_value();blocker.get();auto rb=b.get();auto ra=a.get();
 assert(order.size()==2&&order[0]==1&&order[1]==2);
 assert(rb.status==Engine::RealTimeTaskStatus::DeadlineMissed||rb.status==Engine::RealTimeTaskStatus::Completed);
 assert(ra.status==Engine::RealTimeTaskStatus::DeadlineMissed||ra.status==Engine::RealTimeTaskStatus::Completed);
 Engine::RealTimeTaskOptions budget;budget.relative_deadline=2s;budget.execution_budget=1ms;
 auto over=scheduler.submit(budget,[]{std::this_thread::sleep_for(5ms);});
 assert(over.get().status==Engine::RealTimeTaskStatus::BudgetExceeded);
 bool rejected=false;try{Engine::RealTimeTaskOptions bad;bad.execution_budget=0ns;scheduler.submit(bad,[]{});}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
 scheduler.shutdown();auto stats=scheduler.stats();assert(stats.submitted==4&&stats.completed==4&&stats.budget_overruns==1);
}