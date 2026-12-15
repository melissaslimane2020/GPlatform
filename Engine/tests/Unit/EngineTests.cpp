#include "Engine/Engine.hpp"
#include <cassert>
#include <iostream>
struct Notice{int value;};
struct Counter final:Engine::ISubsystem{int calls{};std::string_view name()const noexcept override{return "counter";}Engine::Result<void> initialize()override{return Engine::Result<void>::success();}void update(double)override{++calls;}void shutdown()noexcept override{}};
int main(){
 Engine::LinearArena arena(128);auto* p=arena.create<int>(123);assert(p&&*p==123);assert(arena.allocate(4096)==nullptr);
 Engine::EventBus bus;int seen=0;auto id=bus.subscribe<Notice>([&](const Notice& n){seen=n.value;});bus.publish(Notice{42});assert(seen==42);assert(bus.unsubscribe<Notice>(id));
 auto cfg=Engine::ConfigStore::parse("width=1920\nfullscreen=false\n");assert(cfg&&cfg.value().get_integer("width").value()==1920);assert(!cfg.value().get_boolean("width"));
 Engine::BinaryWriter w;w.write<std::uint32_t>(77);w.write_string("runtime");Engine::BinaryReader r(w.bytes());assert(r.read<std::uint32_t>().value()==77);assert(r.read_string().value()=="runtime");assert(r.remaining()==0);
 Engine::TaskScheduler scheduler(2);auto task=scheduler.schedule([](Engine::CancellationToken token){assert(!token.cancelled());});task.first.get();scheduler.shutdown();
 Engine::PluginRegistry plugins;
 Engine::EngineRuntime runtime;auto counter=std::make_unique<Counter>();auto* raw=counter.get();assert(runtime.add_subsystem(std::move(counter)));assert(runtime.initialize(2));assert(runtime.start());assert(runtime.tick());assert(raw->calls==1);runtime.shutdown();assert(runtime.state()==Engine::EngineState::Stopped);
 Engine::FixedStepper stepper(60.0);assert(stepper.advance(1.0/30.0)==2);
 std::cout<<"Engine tests passed\n";
}
