#include "Engine/Tasks/RealTimeTaskScheduler.hpp"
#include <cassert>
#include <chrono>
#include <stdexcept>
int main(){
 using namespace std::chrono_literals;Engine::RealTimeTaskScheduler scheduler(1);bool zero_deadline=false,zero_budget=false;
 Engine::RealTimeTaskOptions bad;bad.relative_deadline=0ns;
 try{scheduler.submit(bad,[]{});}catch(const std::invalid_argument&){zero_deadline=true;}
 bad.relative_deadline=1s;bad.execution_budget=0ns;
 try{scheduler.submit(bad,[]{});}catch(const std::invalid_argument&){zero_budget=true;}
 assert(zero_deadline&&zero_budget&&scheduler.stats().submitted==0);scheduler.shutdown();
}