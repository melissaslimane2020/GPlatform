#include "Engine/Events/AdvancedEventBus.hpp"
#include <cassert>
#include <chrono>
#include <stdexcept>
#include <thread>
struct SecureEvent{int value;};
int main(){using namespace std::chrono_literals;Engine::AdvancedEventBus bus(2,Engine::BackpressurePolicy::Reject);bus.subscribe<SecureEvent>([](const auto&){throw std::runtime_error("poison");});assert(bus.start());assert(bus.post(SecureEvent{1},Engine::EventPriority::Critical,1));for(int i=0;i<200&&bus.stats().dead_lettered==0;++i)std::this_thread::sleep_for(1ms);bus.stop();auto dead=bus.dead_letters();assert(dead.size()==1&&dead[0].attempts==2&&dead[0].error=="poison");auto stats=bus.stats();assert(stats.failed_attempts==2&&stats.dead_lettered==1);}