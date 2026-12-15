#include "Engine/Events/AdvancedEventBus.hpp"
#include "Engine/Runtime/Engine.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
struct IntegrationEvent{int n;};
struct RuntimeEvent{int n;};
int main(){using namespace std::chrono_literals;
 Engine::AdvancedEventBus bus(32);std::atomic<int> a{0},b{0};bus.subscribe<IntegrationEvent>([&](const auto& e){a+=e.n;});bus.subscribe<IntegrationEvent>([&](const auto& e){b+=e.n;});assert(bus.start(2));assert(bus.post(IntegrationEvent{3}));for(int i=0;i<200&&(a!=3||b!=3);++i)std::this_thread::sleep_for(1ms);assert(a==3&&b==3);bus.stop();assert(bus.stats().delivered==2);
 Engine::EngineRuntime runtime;std::atomic<int> runtime_seen{0};runtime.advanced_events().subscribe<RuntimeEvent>([&](const auto& e){runtime_seen=e.n;});assert(runtime.initialize(2));assert(runtime.start());assert(runtime.advanced_events().post(RuntimeEvent{17},Engine::EventPriority::Critical));for(int i=0;i<200&&runtime_seen.load()!=17;++i)std::this_thread::sleep_for(1ms);assert(runtime_seen==17);runtime.shutdown();
}