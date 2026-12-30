#include "Engine/Runtime/RuntimeObservability.hpp"
#include "Engine/Runtime/Engine.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
using namespace Engine;
namespace {
void unit(){RuntimeObservability o(3);o.set_engine_state("running");o.record_initialize("render",12,true);o.record_update("render",20,true);o.record_shutdown("render",5);auto s=o.snapshot();assert(s.engine_state=="running"&&s.subsystems.size()==1);assert(s.subsystems[0].initialize_calls==1&&s.subsystems[0].update_calls==1&&s.subsystems[0].shutdown_calls==1);assert(s.subsystems[0].update_total_ns==20&&s.events.size()==3);}
struct P final:ISubsystem{std::string n;explicit P(std::string x):n(std::move(x)){}std::string_view name()const noexcept override{return n;}Result<void> initialize()override{return Result<void>::success();}void update(double)override{}void shutdown()noexcept override{}};
void integration(){EngineRuntime e;assert(e.add_subsystem(std::make_unique<P>("renderer")));assert(e.initialize(1));assert(e.start());assert(e.tick());auto s=e.observability_snapshot();assert(s.engine_state=="running"&&s.tick_count==1&&s.ticks_observed==1);assert(s.subsystems.size()==1&&s.subsystems[0].initialize_calls==1&&s.subsystems[0].update_calls==1);e.shutdown();s=e.observability_snapshot();assert(s.engine_state=="stopped"&&s.subsystems[0].shutdown_calls==1);}
void runConcurrencyTest(){RuntimeObservability o(4096);std::vector<std::thread> ts;for(int i=0;i<8;++i)ts.emplace_back([&]{for(int n=0;n<10000;++n)o.record_update("shared",1,true);});for(auto& t:ts)t.join();auto s=o.snapshot();assert(s.subsystems.size()==1&&s.subsystems[0].update_calls==80000&&s.subsystems[0].update_total_ns==80000);}
void stress(){RuntimeObservability o;constexpr std::uint64_t n=200000;auto b=std::chrono::steady_clock::now();for(std::uint64_t i=0;i<n;++i){o.record_update("stress",25,true);o.record_tick(50,i+1);}auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-b).count();auto s=o.snapshot();assert(s.ticks_observed==n&&s.subsystems[0].update_calls==n);std::cout<<"observations,elapsed_ns,observations_per_second\n"<<n<<","<<ns<<","<<(ns?2e9*static_cast<double>(n)/static_cast<double>(ns):0.0)<<"\n";}
void recovery(){RuntimeObservability o(2);o.record_event("a","","1");o.record_event("b","","2");o.record_event("c","","3");auto s=o.snapshot();assert(s.events.size()==2&&s.dropped_events==1&&s.events.front().message=="2");o.reset();s=o.snapshot();assert(s.events.empty()&&s.dropped_events==0&&s.ticks_observed==0);}
void security(){RuntimeObservability o(999999);o.record_event(std::string(100,'c'),std::string(300,'s'),std::string(1000,'m'));auto s=o.snapshot();assert(s.events.size()==1&&s.events[0].category.size()==48&&s.events[0].subsystem.size()==128&&s.events[0].message.size()==256);}
}
int main(int argc,char** argv){assert(argc==2);std::string m=argv[1];if(m=="unit")unit();else if(m=="integration")integration();else if(m=="concurrency")runConcurrencyTest();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);}
