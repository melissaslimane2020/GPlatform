#include "Engine/Engine.hpp"
#include <atomic>
#include <cassert>
struct Ping{int value;};
struct Service final:Engine::ISubsystem{Engine::EventBus* bus;std::atomic_int* seen;Service(Engine::EventBus* b,std::atomic_int* s):bus(b),seen(s){}std::string_view name()const noexcept override{return "integration-service";}Engine::Result<void> initialize()override{bus->subscribe<Ping>([this](const Ping& p){seen->store(p.value);});return Engine::Result<void>::success();}void update(double)override{bus->publish(Ping{7});}void shutdown()noexcept override{}};
int main(){Engine::EngineRuntime engine;std::atomic_int seen{};auto s=std::make_unique<Service>(&engine.events(),&seen);assert(engine.add_subsystem(std::move(s)));assert(engine.initialize(2));assert(engine.start());assert(engine.tick());assert(seen==7);engine.shutdown();}
