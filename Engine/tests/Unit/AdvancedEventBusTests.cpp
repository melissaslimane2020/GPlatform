#include "Engine/Events/AdvancedEventBus.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
#include <string>
#include <vector>
struct UnitEvent{int value;};
int main(){using namespace std::chrono_literals;Engine::AdvancedEventBus bus(8);std::atomic<bool> entered{false},release{false};std::atomic<int> done{0};std::vector<int> order;
 auto id=bus.subscribe<UnitEvent>([&](const UnitEvent& e){if(e.value==0){entered.store(true,std::memory_order_release);while(!release.load(std::memory_order_acquire))std::this_thread::yield();}else order.push_back(e.value);done.fetch_add(1,std::memory_order_release);});
 assert(bus.start());assert(bus.post(UnitEvent{0},Engine::EventPriority::Critical));while(!entered.load(std::memory_order_acquire))std::this_thread::yield();
 assert(bus.post(UnitEvent{1},Engine::EventPriority::Normal));assert(bus.post(UnitEvent{2},Engine::EventPriority::Background));assert(bus.post(UnitEvent{3},Engine::EventPriority::Critical));release.store(true,std::memory_order_release);
 for(int i=0;i<200&&done.load(std::memory_order_acquire)!=4;++i)std::this_thread::sleep_for(1ms);
 assert(done==4&&order.size()==3&&order[0]==3&&order[1]==1&&order[2]==2);
 assert(bus.unsubscribe<UnitEvent>(id));int sync=0;bus.subscribe_sync<UnitEvent>([&](const UnitEvent& e){sync=e.value;});bus.publish_sync(UnitEvent{9});assert(sync==9);
 bus.stop();assert(!bus.post(UnitEvent{1}));auto s=bus.stats();assert(s.accepted==4&&s.delivered==4&&s.queued==0);
 Engine::AdvancedEventBus bounded(1,Engine::BackpressurePolicy::DropOldest);
 std::atomic<bool> blocked{false},unblock{false};
 auto blocked_id=bounded.subscribe<UnitEvent>([&](const UnitEvent& e){
  if(e.value==10){blocked.store(true,std::memory_order_release);while(!unblock.load(std::memory_order_acquire))std::this_thread::yield();}
 });
 assert(bounded.start());
 assert(bounded.post(UnitEvent{10},Engine::EventPriority::Critical));
 while(!blocked.load(std::memory_order_acquire))std::this_thread::yield();
 assert(bounded.post(UnitEvent{11},Engine::EventPriority::Normal));
 assert(bounded.post(UnitEvent{12},Engine::EventPriority::Normal));
 auto overflow=bounded.dead_letters();
 assert(overflow.size()==1&&overflow[0].error.find("DropOldest")!=std::string::npos);
 assert(bounded.stats().dropped==1&&bounded.stats().dead_lettered==1);
 unblock.store(true,std::memory_order_release);
 bounded.stop();
 assert(bounded.unsubscribe<UnitEvent>(blocked_id));

}