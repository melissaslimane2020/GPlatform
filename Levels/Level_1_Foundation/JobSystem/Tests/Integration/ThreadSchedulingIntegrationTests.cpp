#include "Engine/Tasks/TaskScheduler.hpp"
#include <atomic>
#include <cassert>
int main(){
 Engine::TaskScheduler scheduler(3);std::atomic<int> count{0};
 auto [future,cancel]=scheduler.schedule([&](Engine::CancellationToken token){if(!token.stop_requested())count.fetch_add(1);});
 future.get();assert(count==1);scheduler.shutdown();
}