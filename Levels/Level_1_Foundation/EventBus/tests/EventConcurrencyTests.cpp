#include <GPlatform/Events/Events.hpp>
#include <atomic>
#include <cassert>
#include <chrono>
#include <future>
#include <thread>
#include <vector>
struct CounterEvent{int value=1;};
int main(){using namespace GPlatform::Events;EventBus bus(EventBusConfig{EventQueuePolicy{20000,QueueOverflow::RejectNewest},4,true});bus.Router().SetAllowUnregisteredLocal(true);std::atomic<std::uint64_t>count{0};auto sub=bus.Subscribe<CounterEvent>([&](const CounterEvent&e){count+=static_cast<std::uint64_t>(e.value);});std::vector<std::thread>producers;for(int t=0;t<8;++t)producers.emplace_back([&]{for(int i=0;i<1000;++i){auto r=bus.Publish(CounterEvent{});assert(r.delivered==1);}});for(auto&t:producers)t.join();assert(count==8000);sub.Reset();assert(bus.Publish(CounterEvent{}).status==EventStatus::NoSubscribers);bus.Shutdown();
 // Concurrent producer/subscription churn regression. Every accepted publication
 // must complete exactly once with a valid terminal status while slots are removed
 // and replaced concurrently with four publisher threads.
 struct ChurnEvent{};
 EventBus asyncBus(EventBusConfig{EventQueuePolicy{4096,QueueOverflow::RejectNewest},4,true});
 asyncBus.Router().SetAllowUnregisteredLocal(true);
 std::atomic<std::uint64_t> completions{0},delivered{0},noSubscribers{0},invalid{0};
 EventSubscriptionOptions churnOptions;churnOptions.maxPendingDeliveries=2048;churnOptions.maxAsyncInFlight=4;
 auto subscription=asyncBus.Subscribe<ChurnEvent>([&](const ChurnEvent&){delivered.fetch_add(1,std::memory_order_relaxed);},churnOptions);
 std::thread churn([&]{
  for(int i=0;i<256;++i){
   subscription.Reset();
   subscription=asyncBus.Subscribe<ChurnEvent>([&](const ChurnEvent&){delivered.fetch_add(1,std::memory_order_relaxed);},churnOptions);
  }
 });
 std::vector<std::thread> asyncProducers;
 for(int producer=0;producer<4;++producer)asyncProducers.emplace_back([&]{
  for(int i=0;i<250;++i){
   const auto accepted=asyncBus.PublishAsync(ChurnEvent{},{},[&](const EventResult&result){
    if(result.status==EventStatus::NoSubscribers)noSubscribers.fetch_add(1,std::memory_order_relaxed);
    else if(result.status!=EventStatus::Delivered)invalid.fetch_add(1,std::memory_order_relaxed);
    completions.fetch_add(1,std::memory_order_release);
   });
   assert(accepted.status==EventStatus::AcceptedQueued);
  }
 });
 for(auto&producer:asyncProducers)producer.join();
 churn.join();
 assert(asyncBus.ShutdownForStatus(std::chrono::seconds(5),true)==EventShutdownStatus::Stopped);
 assert(completions.load(std::memory_order_acquire)==1000);
 assert(invalid.load(std::memory_order_relaxed)==0);
 assert(delivered.load(std::memory_order_relaxed)+noSubscribers.load(std::memory_order_relaxed)==1000);
}
