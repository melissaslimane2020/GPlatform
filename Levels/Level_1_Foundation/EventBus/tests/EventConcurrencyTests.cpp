#include <GPlatform/Events/Events.hpp>
#include <atomic>
#include <cassert>
#include <thread>
#include <vector>
struct CounterEvent{int value=1;};
int main(){using namespace GPlatform::Events;EventBus bus(EventBusConfig{EventQueuePolicy{20000,QueueOverflow::RejectNewest},4,true});bus.Router().SetAllowUnregisteredLocal(true);std::atomic<std::uint64_t>count{0};auto sub=bus.Subscribe<CounterEvent>([&](const CounterEvent&e){count+=static_cast<std::uint64_t>(e.value);});std::vector<std::thread>producers;for(int t=0;t<8;++t)producers.emplace_back([&]{for(int i=0;i<1000;++i){auto r=bus.Publish(CounterEvent{});assert(r.delivered==1);}});for(auto&t:producers)t.join();assert(count==8000);sub.Reset();assert(bus.Publish(CounterEvent{}).status==EventStatus::NoSubscribers);bus.Shutdown();}
