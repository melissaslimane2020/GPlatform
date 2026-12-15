#include "Engine/Events/AdvancedEventBus.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
struct RecoveryEvent{int value;};
int main(){using namespace std::chrono_literals;Engine::AdvancedEventBus bus(16);std::atomic<int> attempts{0},next{0};bus.subscribe<RecoveryEvent>([&](const auto&){if(++attempts==1)throw 1;});bus.subscribe<RecoveryEvent>([&](const auto&){++next;});assert(bus.start());assert(bus.post(RecoveryEvent{1},Engine::EventPriority::Normal,1));for(int i=0;i<200&&next.load()!=1;++i)std::this_thread::sleep_for(1ms);bus.stop();assert(attempts==2&&next==1);auto s=bus.stats();assert(s.retried==1&&s.dead_lettered==0&&s.delivered==2);}