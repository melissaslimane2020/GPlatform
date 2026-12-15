#include "Engine/Events/AdvancedEventBus.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
#include <vector>
struct ConcurrentEvent{int value;};
int main(){using namespace std::chrono_literals;Engine::AdvancedEventBus bus(10000,Engine::BackpressurePolicy::Block);std::atomic<int> received{0};bus.subscribe<ConcurrentEvent>([&](const auto&){received.fetch_add(1,std::memory_order_relaxed);});assert(bus.start(4));std::vector<std::thread> producers;for(int p=0;p<8;++p)producers.emplace_back([&,p]{for(int i=0;i<1000;++i)assert(bus.post(ConcurrentEvent{p*1000+i},Engine::EventPriority::Normal,0,5s));});for(auto& t:producers)t.join();for(int i=0;i<5000&&received.load()!=8000;++i)std::this_thread::sleep_for(1ms);bus.stop();assert(received==8000);auto s=bus.stats();assert(s.accepted==8000&&s.delivered==8000&&s.queued==0&&s.active==0);}